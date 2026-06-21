#include "task.h"
#include "kheap.h"
#include "gdt.h"
#include "paging.h"
#include "pmm.h"
#include "elf.h"

pcb_t tasks[MAX_TASKS];
pcb_t* current_task = NULL;
static int next_pid = 1;
static int last_task = 0;
static int scheduler_active = 0;
volatile int need_reschedule = 0;

extern void switch_to(pcb_t* prev, pcb_t* next);
extern void switch_to_user_mode(uint32_t user_stack, uint32_t entry_point);

void task_exit(void);

void task_entry_wrapper(void) {
    asm volatile("sti"); 

    if (current_task->privilege == 3) {
        uint32_t user_stack_top = current_task->ustack_alloc + 8192;
        switch_to_user_mode(user_stack_top, (uint32_t)current_task->entry);
    } else {
        current_task->entry();
    }
    task_exit();
}

void task_exit(void) {
    asm volatile("cli");
    current_task->state = TASK_STATE_ZOMBIE;
    schedule();
    while (1) {
        asm volatile("hlt");
    }
}

void idle_task_entry(void) {
    while (1) {
        asm volatile("hlt");
    }
}

void task_init(void) {
    for (int i = 0; i < MAX_TASKS; i++) {
        tasks[i].id = 0;
        tasks[i].state = TASK_STATE_UNUSED;
        tasks[i].esp = 0;
        tasks[i].kstack_alloc = 0;
        tasks[i].kstack_top = 0;
        tasks[i].ustack_alloc = 0;
        tasks[i].name[0] = '\0';
        tasks[i].cwd[0] = '\0';
        tasks[i].entry = NULL;
        tasks[i].privilege = 0;
        tasks[i].sleep_ticks = 0;
        tasks[i].page_directory = NULL;
        tasks[i].cr3 = 0;
    }

    tasks[0].id = 0;
    tasks[0].state = TASK_STATE_RUNNING;
    tasks[0].kstack_alloc = 0;
    tasks[0].kstack_top = 0x80000;
    tasks[0].ustack_alloc = 0;
    tasks[0].heap_start = 0;
    tasks[0].heap_end = 0;
    strcpy(tasks[0].name, "boot");
    strcpy(tasks[0].cwd, "/");
    tasks[0].entry = NULL;
    tasks[0].privilege = 0;
    tasks[0].sleep_ticks = 0;
    tasks[0].priority = 1;
    tasks[0].dynamic_priority = 1;
    tasks[0].page_directory = master_page_directory;
    tasks[0].cr3 = (uint32_t)master_page_directory;
    current_task = &tasks[0];
    scheduler_active = 1;

    // Create the idle task
    task_create("idle", idle_task_entry, 0, PRIORITY_IDLE);
}

int task_create(const char* name, void (*entry)(), uint32_t privilege, int priority) {
    int slot = -1;
    for (int i = 1; i < MAX_TASKS; i++) {
        if (tasks[i].state == TASK_STATE_UNUSED) {
            slot = i;
            break;
        }
    }
    if (slot == -1) return -1;

    uint32_t kstack = (uint32_t)kmalloc(8192);
    if (!kstack) return -1;
    uint32_t kstack_top = kstack + 8192;

    int is_shell = (strcmp(name, "shell") == 0);
    uint32_t* pd = paging_create_directory(is_shell);
    if (!pd) {
        kfree((void*)kstack);
        return -1;
    }

    uint32_t ustack_alloc = 0;
    if (privilege == 3) {
        // Allocate 8KB user stack (2 frames)
        uint32_t ustack_phys1 = pmm_alloc_frame();
        uint32_t ustack_phys2 = pmm_alloc_frame();
        if (!ustack_phys1 || !ustack_phys2) {
            if (ustack_phys1) pmm_free_frame(ustack_phys1);
            if (ustack_phys2) pmm_free_frame(ustack_phys2);
            paging_destroy_directory(pd);
            kfree((void*)kstack);
            return -1;
        }
        // Map user stack at 0xBFFF0000 (8KB)
        paging_map_page(pd, 0xBFFF0000, ustack_phys1, PTE_PRESENT | PTE_WRITABLE | PTE_USER);
        paging_map_page(pd, 0xBFFF1000, ustack_phys2, PTE_PRESENT | PTE_WRITABLE | PTE_USER);
        ustack_alloc = 0xBFFF0000;
    }

    uint32_t* ksp = (uint32_t*)kstack_top;
    
    *(--ksp) = (uint32_t)task_entry_wrapper; // Return address for switch_to
    *(--ksp) = 0; // ebp
    *(--ksp) = 0; // ebx
    *(--ksp) = 0; // esi
    *(--ksp) = 0; // edi

    pcb_t* new_task = &tasks[slot];
    new_task->id = next_pid++;
    new_task->esp = (uint32_t)ksp;
    new_task->kstack_alloc = kstack;
    new_task->kstack_top = kstack_top;
    new_task->ustack_alloc = ustack_alloc;
    if (privilege == 3) {
        new_task->heap_start = 0x40000000;
        new_task->heap_end = 0x40000000;
    } else {
        new_task->heap_start = 0;
        new_task->heap_end = 0;
    }
    new_task->state = TASK_STATE_READY;
    new_task->entry = entry;
    new_task->privilege = privilege;
    new_task->sleep_ticks = 0;
    new_task->priority = priority;
    new_task->dynamic_priority = priority;
    new_task->page_directory = pd;
    new_task->cr3 = (uint32_t)pd;
    strncpy(new_task->name, name, sizeof(new_task->name) - 1);
    strcpy(new_task->cwd, "/");

    return new_task->id;
}

void schedule(void) {
    if (!scheduler_active) return;
    asm volatile("cli");
    pcb_t* prev = current_task;
    pcb_t* next = NULL;
    int highest_priority = -1;
    int next_slot = -1;
    int current_slot = 0;
    for (int i = 0; i < MAX_TASKS; i++) {
        if (&tasks[i] == prev) {
            current_slot = i;
            break;
        }
    }

    for (int i = 0; i < MAX_TASKS; i++) {
        if (tasks[i].state == TASK_STATE_READY && &tasks[i] != prev) {

            if (tasks[i].dynamic_priority < tasks[i].priority + 10) {
                tasks[i].dynamic_priority++;
            }
        }
    }
    for (int i = 1; i <= MAX_TASKS; i++) {
        int idx = (current_slot + i) % MAX_TASKS;
        
        if (tasks[idx].state == TASK_STATE_READY || tasks[idx].state == TASK_STATE_RUNNING) {
            if (tasks[idx].dynamic_priority >= highest_priority) {
                highest_priority = tasks[idx].dynamic_priority;
                next_slot = idx;
            }
        }
    }

    if (next_slot != -1) {
        next = &tasks[next_slot];
        next->dynamic_priority = next->priority;
        if (next != prev) {
            current_task = next;
            current_task->state = TASK_STATE_RUNNING;
            if (prev->state == TASK_STATE_RUNNING) {
                prev->state = TASK_STATE_READY;
            }
            switch_to(prev, next);
            asm volatile("sti");
            return;
        }
    }

    asm volatile("sti");
}

void task_yield(void) {
    asm volatile("int $0x20");
}

void task_update_sleep_ticks(void) {
    for (int i = 1; i < MAX_TASKS; i++) {
        if (tasks[i].state == TASK_STATE_SLEEP) {
            if (tasks[i].sleep_ticks > 0) {
                tasks[i].sleep_ticks--;
            }
            if (tasks[i].sleep_ticks == 0) {
                tasks[i].state = TASK_STATE_READY;
            }
        }
    }
}

void task_wait_key(void) {
    if (current_task) {
        current_task->state = TASK_STATE_WAIT_KEY;
        schedule();
    }
}

void task_sleep(uint32_t ticks) {
    if (current_task) {
        current_task->state  = TASK_STATE_SLEEP;
        current_task->sleep_ticks = ticks;
        schedule();
    }
}

void mutex_init(mutex_t* m) {
    m->locked = 0;
    m->owner = NULL;
    m->head = 0;
    m->tail = 0;
}

void mutex_lock(mutex_t* m)
{
    asm volatile("cli");
    if (m->owner == current_task)
    {
        asm volatile("sti");
        return;
    }
    if (!m->locked)
    {
        m->locked = 1;
        m->owner = current_task;
        asm volatile("sti");
        return;
    }
    int next_tail = (m->tail + 1) % MUTEX_QUEUE_SIZE;
    if (next_tail == m->head)
    {
        asm volatile("sti");
        return;
    }
    m->wait_queue[m->tail] = current_task;
    m->tail = next_tail;
    current_task->state = TASK_STATE_BLOCKED;
    asm volatile("sti");
    schedule();
}

void mutex_unlock(mutex_t* m)
{
    asm volatile("cli");
    if (m->owner != current_task)
    {
        asm volatile("sti");
        return;
    }
    if (m->head != m->tail)
    {
        pcb_t* next_task = m->wait_queue[m->head];
        m->head = (m->head + 1) % MUTEX_QUEUE_SIZE;
        m->owner = next_task;
        next_task->state = TASK_STATE_READY;
    }
    else
    {
        m->locked = 0;
        m->owner = NULL;
    }
    asm volatile("sti");
}

void spinlock_init(spinlock_t* s) {
    s->lock = 0;
}

void spinlock_lock(spinlock_t* s) {
    while (__sync_lock_test_and_set(&s->lock, 1)) {
        asm volatile("pause");
    }
}

void spinlock_unlock(spinlock_t* s) {
    __sync_lock_release(&s->lock);
}

extern void fork_child_restore(void);

int sys_fork(registers_t* regs) {
    asm volatile("cli");
    int slot = -1;
    for (int i = 1; i < MAX_TASKS; i++) {
        if (tasks[i].state == TASK_STATE_UNUSED) {
            slot = i;
            break;
        }
    }
    if (slot == -1) {
        asm volatile("sti");
        return -1;
    }

    pcb_t* parent = current_task;
    pcb_t* child = &tasks[slot];

    uint32_t kstack = (uint32_t)kmalloc(8192);
    if (!kstack) {
        asm volatile("sti");
        return -1;
    }
    uint32_t kstack_top = kstack + 8192;

    int is_shell = (strcmp(parent->name, "shell") == 0);
    uint32_t* child_pd = paging_clone_directory(parent->page_directory, is_shell);
    if (!child_pd) {
        kfree((void*)kstack);
        asm volatile("sti");
        return -1;
    }

    registers_t* child_regs = (registers_t*)(kstack_top - sizeof(registers_t));
    memcpy(child_regs, regs, sizeof(registers_t));
    child_regs->eax = 0; // Child returns 0

    // Setup child switch context
    uint32_t* ksp = (uint32_t*)child_regs;
    *(--ksp) = (uint32_t)fork_child_restore;
    *(--ksp) = 0; // ebp
    *(--ksp) = 0; // ebx
    *(--ksp) = 0; // esi
    *(--ksp) = 0; // edi

    child->id = next_pid++;
    child->esp = (uint32_t)ksp;
    child->kstack_alloc = kstack;
    child->kstack_top = kstack_top;
    child->ustack_alloc = parent->ustack_alloc;
    child->heap_start = parent->heap_start;
    child->heap_end = parent->heap_end;
    child->state = TASK_STATE_READY;
    child->entry = parent->entry;
    child->privilege = parent->privilege;
    child->sleep_ticks = 0;
    child->priority = parent->priority;
    child->dynamic_priority = parent->priority;
    child->page_directory = child_pd;
    child->cr3 = (uint32_t)child_pd;
    strcpy(child->name, parent->name);
    strcpy(child->cwd, parent->cwd);

    asm volatile("sti");
    return child->id; // Parent returns child PID
}

int sys_exec(const char* filename, registers_t* regs) {
    uint32_t entry_point = 0;

    paging_clear_user_space(current_task->page_directory);

    uint32_t ustack_phys1 = pmm_alloc_frame();
    uint32_t ustack_phys2 = pmm_alloc_frame();
    if (!ustack_phys1 || !ustack_phys2) {
        if (ustack_phys1) pmm_free_frame(ustack_phys1);
        if (ustack_phys2) pmm_free_frame(ustack_phys2);
        sys_exit();
        return -1;
    }
    paging_map_page(current_task->page_directory, 0xBFFF0000, ustack_phys1, PTE_PRESENT | PTE_WRITABLE | PTE_USER);
    paging_map_page(current_task->page_directory, 0xBFFF1000, ustack_phys2, PTE_PRESENT | PTE_WRITABLE | PTE_USER);
    current_task->ustack_alloc = 0xBFFF0000;
    current_task->heap_start = 0x40000000;
    current_task->heap_end = 0x40000000;

    int r = elf_load(filename, &entry_point, current_task->page_directory);
    if (r != 0 || entry_point == 0) {
        sys_exit();
        return -1;
    }

    regs->eip = entry_point;
    regs->useresp = 0xBFFF2000;
    regs->esp = 0xBFFF2000;
    regs->eax = 0;
    regs->ebx = 0;
    regs->ecx = 0;
    regs->edx = 0;
    regs->esi = 0;
    regs->edi = 0;
    regs->ebp = 0;

    current_task->entry = (void(*)())entry_point;
    strncpy(current_task->name, filename, sizeof(current_task->name) - 1);

    return 0;
}

void sys_exit(void) {
    task_exit();
}

int sys_sbrk(int increment) {
    pcb_t* task = current_task;
    uint32_t old_heap_end = task->heap_end;
    if (increment == 0) {
        return (int)old_heap_end;
    }

    uint32_t new_heap_end = task->heap_end + increment;
    
    // Safety checks
    if (new_heap_end < task->heap_start || new_heap_end >= 0xC0000000) {
        return -1;
    }

    if (increment > 0) {
        // Allocate physical frames for newly requested virtual address range
        uint32_t current_page_limit = (task->heap_end + 4095) & ~4095;
        uint32_t new_page_limit = (new_heap_end + 4095) & ~4095;
        
        for (uint32_t page = current_page_limit; page < new_page_limit; page += PAGE_SIZE) {
            uint32_t phys = pmm_alloc_frame();
            if (!phys) {
                // Out of physical memory, return failure
                return -1;
            }
            paging_map_page(task->page_directory, page, phys, PTE_PRESENT | PTE_WRITABLE | PTE_USER);
        }
    } else {
        // Deallocate pages if heap shrunk significantly
        uint32_t current_page_limit = (task->heap_end + 4095) & ~4095;
        uint32_t new_page_limit = (new_heap_end + 4095) & ~4095;
        
        for (uint32_t page = new_page_limit; page < current_page_limit; page += PAGE_SIZE) {
            uint32_t dir_idx = page >> 22;
            uint32_t tbl_idx = (page >> 12) & 0x3FF;
            if (task->page_directory[dir_idx] & PDE_PRESENT) {
                uint32_t* pt = (uint32_t*)(task->page_directory[dir_idx] & ~0xFFF);
                if (pt[tbl_idx] & PTE_PRESENT) {
                    uint32_t phys = pt[tbl_idx] & ~0xFFF;
                    pmm_free_frame(phys);
                    paging_unmap_page(task->page_directory, page);
                }
            }
        }
    }

    task->heap_end = new_heap_end;
    return (int)old_heap_end;
}