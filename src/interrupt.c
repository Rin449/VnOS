#include "vga_driver.h"
#include "klib.h"
#include "syscall.h"
#include "vfs.h"
#include "task.h"
#include "elf.h"

#define MAX_TASKS 16

extern volatile int need_reschedule;

#define KEYBOARD_BUFFER_SIZE 64

struct idt_entry_struct {
    unsigned short base_low;
    unsigned short sel;
    unsigned char always0;
    unsigned char flags;
    unsigned short base_high;
} __attribute__((packed));

struct idt_ptr_struct {
    unsigned short limit;
    unsigned int base;
} __attribute__((packed));

typedef struct idt_entry_struct idt_entry_t;
typedef struct idt_ptr_struct idt_ptr_t;



volatile char keyboard_ring_buffer[KEYBOARD_BUFFER_SIZE];
volatile int keyboard_buffer_head = 0;
volatile int keyboard_buffer_tail = 0;

idt_entry_t idt[256];
idt_ptr_t idt_ptr;

extern void irq0_handler_asm();
extern void irq1_handler_asm();
extern void isr0_handler_asm();
extern void isr6_handler_asm();
extern void isr13_handler_asm();
extern void isr14_handler_asm();
extern char get_key(void);
extern void read_line_user(char* buffer, unsigned int max_len);
extern void syscall_handler_asm(); 
extern void idt_load(unsigned int pointer);

char keyboard_buffer_pop(void);
int  keyboard_buffer_is_empty(void);

unsigned int timer_ticks = 0;

void idt_set_gate(unsigned char num, unsigned int base, unsigned short sel, unsigned char flags) {
    idt[num].base_low = base & 0xFFFF;
    idt[num].sel = sel;
    idt[num].always0 = 0;
    idt[num].flags = flags;
    idt[num].base_high = (base >> 16) & 0xFFFF;
}

void exception_handler_c(registers_t* regs) {
    clear_screen();
    print_string("!!! KERNEL PANIC: CPU EXCEPTION !!!\r\n");
    print_string("Exception No: ");
    print_uint(regs->int_no);
    print_string("\r\nError Code: ");
    print_uint(regs->err_code);
    print_string("\r\nLoi tai EIP: 0x");
    print_uint(regs->eip);
    
    if (regs->int_no == 14) {
        uint32_t cr2;
        asm volatile("mov %%cr2, %0" : "=r"(cr2));
        print_string("\r\nFault Address (CR2): 0x");
        print_uint(cr2);
    }
    
    print_string("\r\nHe thong dung de bao ve phan cung.\r\n");
    while(1);
}

void irq0_handler_c(void) {
    outb(0x20, 0x20);
    timer_ticks++;
    task_update_sleep_ticks();

    need_reschedule = 0;
    schedule();
}
void irq1_handler_c(void)
{
    unsigned char scancode = inb(0x60);
    static int shift_pressed = 0;
    static int ctrl_pressed = 0;

    static const unsigned char scancode_to_ascii[] = {
        0,   27,  '1', '2', '3', '4', '5', '6', '7', '8',
        '9', '0', '-', '=', '\b',

        '\t', 'q', 'w', 'e', 'r', 't', 'y', 'u',
        'i', 'o', 'p', '[', ']', '\r',

        0, 'a', 's', 'd', 'f', 'g', 'h', 'j',
        'k', 'l', ';', '\'', '`',

        0, '\\', 'z', 'x', 'c', 'v', 'b', 'n',
        'm', ',', '.', '/',

        0, '*', 0, ' '
    };

    static const unsigned char scancode_to_ascii_shift[] = {
        0,   27,  '!', '@', '#', '$', '%', '^', '&', '*',
        '(', ')', '_', '+', '\b',

        '\t', 'Q', 'W', 'E', 'R', 'T', 'Y', 'U',
        'I', 'O', 'P', '{', '}', '\r',

        0, 'A', 'S', 'D', 'F', 'G', 'H', 'J',
        'K', 'L', ':', '"', '~',

        0, '|', 'Z', 'X', 'C', 'V', 'B', 'N',
        'M', '<', '>', '?',

        0, '*', 0, ' '
    };

    if (scancode & 0x80)
    {
        unsigned char released_scancode = scancode & 0x7F;
        if (released_scancode == 0x2A || released_scancode == 0x36) {
            shift_pressed = 0;
        } else if (released_scancode == 0x1D) {
            ctrl_pressed = 0;
        }
    }
    else
    {
        if (scancode == 0x2A || scancode == 0x36) {
            shift_pressed = 1;
        } else if (scancode == 0x1D) {
            ctrl_pressed = 1;
        } else {
            if (scancode < (sizeof(scancode_to_ascii) / sizeof(scancode_to_ascii[0]))) {
                char c = shift_pressed ? scancode_to_ascii_shift[scancode] : scancode_to_ascii[scancode];
                if (c != 0) {
                    if (ctrl_pressed) {
                        if (c >= 'a' && c <= 'z') {
                            c = c - 'a' + 1;
                        } else if (c >= 'A' && c <= 'Z') {
                            c = c - 'A' + 1;
                        }
                    }

                    int next_head = (keyboard_buffer_head + 1) % KEYBOARD_BUFFER_SIZE;
                    if (next_head != keyboard_buffer_tail) {
                        keyboard_ring_buffer[keyboard_buffer_head] = c;
                        keyboard_buffer_head = next_head;
                        extern pcb_t tasks[MAX_TASKS];
                        for (int i = 0; i < MAX_TASKS; i++) {
                            if (tasks[i].state == TASK_STATE_WAIT_KEY) {
                                tasks[i].state = TASK_STATE_READY;
                            }
                        }
                    }
                }
            }
        }
    }

    outb(0x20, 0x20);
}

typedef void (*syscall_handler_t)(registers_t* regs);

static void sys_print(registers_t* regs) {
    print_string((const char*)regs->ebx);
}

static void sys_getticks(registers_t* regs) {
    regs->eax = timer_ticks;
}

static void sys_getchar(registers_t* regs) {
    regs->eax = (uint32_t)get_key();
}

static void sys_putchar(registers_t* regs) {
    print_char((char)regs->ebx);
}

static void sys_readline_handler(registers_t* regs) {
    read_line_user((char*)regs->ebx, regs->ecx);
}

static void sys_clear(registers_t* regs) {
    clear_screen();
}

static void sys_create(registers_t* regs) {
    print_string((const char*)regs->ebx);
    print_string(")\r\n");
    regs->eax = (uint32_t)vfs_create((const char*)regs->ebx);
}

static void sys_write(registers_t* regs) {
    regs->eax = (uint32_t)vfs_write((const char*)regs->ebx, (const char*)regs->ecx, regs->edx);
}

static void sys_read(registers_t* regs) {
    regs->eax = (uint32_t)vfs_read((const char*)regs->ebx, (char*)regs->ecx, regs->edx);
}

static void sys_delete(registers_t* regs) {
    regs->eax = (uint32_t)vfs_remove((const char*)regs->ebx);
}

static void sys_dir(registers_t* regs) {
    vfs_list();
}

static void sys_sleep(registers_t* regs) {
    task_sleep(regs->ebx);
}

extern int sys_exec(const char* filename, registers_t* regs);
extern int sys_fork(registers_t* regs);
extern void sys_exit(void);
extern int sys_sbrk(int increment);

static void sys_exec_handler(registers_t* regs) {
    regs->eax = (uint32_t)sys_exec((const char*)regs->ebx, regs);
}

static void sys_fork_handler(registers_t* regs) {
    regs->eax = (uint32_t)sys_fork(regs);
}

static void sys_exit_handler(registers_t* regs) {
    sys_exit();
}

static void sys_sbrk_handler(registers_t* regs) {
    regs->eax = (uint32_t)sys_sbrk((int)regs->ebx);
}

extern void normalize_path(const char* cwd, const char* path, char* out);

static void sys_chdir(registers_t* regs) {
    const char* path = (const char*)regs->ebx;
    char abs_path[256];
    normalize_path(current_task ? current_task->cwd : "/", path, abs_path);

    int res = vfs_chdir(abs_path);
    if (res == 0) {
        strcpy(current_task->cwd, abs_path);
        regs->eax = 0;
    } else {
        regs->eax = -1;
    }
}

static void sys_getcwd(registers_t* regs) {
    char* buf = (char*)regs->ebx;
    unsigned int max_len = regs->ecx;
    if (buf && current_task) {
        strncpy(buf, current_task->cwd, max_len - 1);
        buf[max_len - 1] = '\0';
        regs->eax = 0; // Success
    } else {
        regs->eax = -1; // Failure
    }
}

static void sys_mkdir(registers_t* regs) {
    const char* path = (const char*)regs->ebx;
    regs->eax = (uint32_t)vfs_mkdir(path);
}

static syscall_handler_t syscall_table[256];

void init_syscalls(void) {
    for (int i = 0; i < 256; i++) {
        syscall_table[i] = NULL;
    }
    syscall_table[1]  = sys_print;
    syscall_table[2]  = sys_getticks;
    syscall_table[3]  = sys_getchar;
    syscall_table[4]  = sys_putchar;
    syscall_table[5]  = sys_readline_handler;
    syscall_table[6]  = sys_clear;
    syscall_table[7]  = sys_create;
    syscall_table[8]  = sys_write;
    syscall_table[9]  = sys_read;
    syscall_table[10] = sys_delete;
    syscall_table[11] = sys_dir;
    syscall_table[12] = sys_sleep;
    syscall_table[14] = sys_exec_handler;
    syscall_table[15] = sys_fork_handler;
    syscall_table[16] = sys_exit_handler;
    syscall_table[17] = sys_sbrk_handler;
    syscall_table[18] = sys_chdir;
    syscall_table[19] = sys_getcwd;
    syscall_table[20] = sys_mkdir;
}

void syscall_handler_c(registers_t* regs) {
    unsigned int syscall_id = regs->eax;
    if (syscall_id < 256 && syscall_table[syscall_id] != NULL) {
        syscall_table[syscall_id](regs);
    } else {
        print_string("[VnOS] Syscall unknown: ");
        print_uint(syscall_id);
        print_string("\r\n");
        regs->eax = -1;
    }
}

char keyboard_buffer_pop() {
    if (keyboard_buffer_head == keyboard_buffer_tail) return 0;
    char c = keyboard_ring_buffer[keyboard_buffer_tail];
    keyboard_buffer_tail = (keyboard_buffer_tail + 1) % KEYBOARD_BUFFER_SIZE;
    return c;
}

int keyboard_buffer_is_empty(void) {
    return (keyboard_buffer_head == keyboard_buffer_tail);
}

static void pic_remap(void) {
    outb(0x20, 0x11);
    outb(0xA0, 0x11);

    outb(0x21, 0x20);
    outb(0xA1, 0x28);

    outb(0x21, 0x04);
    outb(0xA1, 0x02);

    outb(0x21, 0x01);
    outb(0xA1, 0x01);

    outb(0x21, 0xFC); // 11111100b
    outb(0xA1, 0xFF);
}

void init_timer(uint32_t frequency) {
    uint32_t divisor = 1193182 / frequency;
    outb(0x43, 0x36);
    outb(0x40, divisor & 0xFF);
    outb(0x40, (divisor >> 8) & 0xFF);
}

void init_interrupts() {
    pic_remap();
    init_syscalls();
    init_timer(100); // 10ms frequency (100 Hz)

    idt_ptr.limit = (sizeof(idt_entry_t) * 256) - 1;
    idt_ptr.base  = (unsigned int)&idt;

    idt_set_gate(0,  (unsigned int)isr0_handler_asm,  0x08, 0x8E);
    idt_set_gate(6,  (unsigned int)isr6_handler_asm,  0x08, 0x8E);
    idt_set_gate(13, (unsigned int)isr13_handler_asm, 0x08, 0x8E);
    idt_set_gate(14, (unsigned int)isr14_handler_asm, 0x08, 0x8E);
    
    idt_set_gate(32, (unsigned int)irq0_handler_asm, 0x08, 0x8E); /* Interrupt Gate */
    idt_set_gate(33, (unsigned int)irq1_handler_asm, 0x08, 0x8E); /* Interrupt Gate */

    idt_set_gate(128, (unsigned int)syscall_handler_asm, 0x08, 0xEE);

    idt_load((unsigned int)&idt_ptr);
}

void read_line_user(char* buffer, unsigned int max_len) {
    if (!buffer || max_len == 0)
        return;
    unsigned int i = 0;
    while (1)
    {
        char c = get_key();
        if (c == '\r' || c == '\n')
            break;
        if (c == 8)
        {
            if (i > 0)
            {
                i--;
                print_char('\b');
                print_char(' ');
                print_char('\b');
            }
            continue;
        }
        if (c >= 32 && c <= 126)
        {
            if (i < max_len - 1)
            {
                buffer[i++] = c;
                print_char(c);
            }
        }
    }
    buffer[i] = '\0';
    print_char('\r');
    print_char('\n');
}