#ifndef TASK_H
#define TASK_H

#include "klib.h"

typedef struct registers {
    uint32_t edi, esi, ebp, esp, ebx, edx, ecx, eax; 
    uint32_t int_no, err_code;                       
    uint32_t eip, cs, eflags, useresp, ss;           
} registers_t;

int sys_fork(registers_t* regs);
int sys_exec(const char* filename, registers_t* regs);
void sys_exit(void);

#define MUTEX_QUEUE_SIZE MAX_TASKS
#define MAX_TASKS 16
#define PRIORITY_IDLE      0
#define PRIORITY_LOW       1
#define PRIORITY_NORMAL    5
#define PRIORITY_HIGH      10
#define PRIORITY_REALTIME  20

typedef enum {
    TASK_STATE_UNUSED = 0,
    TASK_STATE_READY,
    TASK_STATE_RUNNING,
    TASK_STATE_BLOCKED,
    TASK_STATE_SLEEP,
    TASK_STATE_ZOMBIE,
    TASK_STATE_WAIT_KEY
} task_state_t;

typedef struct {
    uint32_t id;
    uint32_t esp;            // Saved kernel stack pointer
    uint32_t kstack_alloc;   // Base of allocated kernel stack
    uint32_t kstack_top;     // Top of kernel stack
    uint32_t ustack_alloc;   // Base of allocated user stack (if Ring 3)
    uint32_t heap_start;     // Start of user heap
    uint32_t heap_end;       // End of user heap (brk)
    task_state_t state;
    char name[32];
    char cwd[256];

    uint32_t* page_directory;
    uint32_t cr3;
    int priority;
    int dynamic_priority;
    int runtime_credit;
    void (*entry)();
    uint32_t privilege;
    uint32_t sleep_ticks;
} pcb_t;

extern pcb_t tasks[MAX_TASKS];
extern pcb_t* current_task;
extern volatile int need_reschedule;

void task_init(void);
int task_create(const char* name, void (*entry)(), uint32_t privilege, int priority);
void schedule(void);
void task_yield(void);

void task_sleep(uint32_t ticks);
void task_update_sleep_ticks(void);

void task_wait_key(void);

// Mutex API
typedef struct {
    volatile int locked;
    pcb_t* owner;
    pcb_t* wait_queue[MUTEX_QUEUE_SIZE];
    int head;
    int tail;
} mutex_t;

void mutex_init(mutex_t* m);
void mutex_lock(mutex_t* m);
void mutex_unlock(mutex_t* m);

typedef struct {
    volatile int lock;
} spinlock_t;

void spinlock_init(spinlock_t* s);
void spinlock_lock(spinlock_t* s);
void spinlock_unlock(spinlock_t* s);

#endif