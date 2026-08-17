#ifndef TASK_H
#define TASK_H

#include "klib.h"

typedef struct registers {
    uint32_t edi, esi, ebp, esp, ebx, edx, ecx, eax; 
    uint32_t int_no, err_code;                       
    uint32_t eip, cs, eflags, useresp, ss;           
} registers_t;

#define SIGINT   2
#define SIGKILL  9
#define SIGTERM  15
#define SIGCHLD  17

#define WNOHANG  1

int sys_fork(registers_t* regs);
int sys_exec(const char* filename, registers_t* regs);
void sys_exit(void);
void sys_exit_code(int code);
int sys_waitpid(int pid, int* status, int options);
int sys_kill(int pid, int sig);
int sys_getpid(void);
int sys_getppid(void);
int sys_ps(char* buf, unsigned int max_len);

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
    uint32_t id;             // 0
    uint32_t esp;            // 4: Saved kernel stack pointer
    uint32_t kstack_alloc;   // 8: Base of allocated kernel stack
    uint32_t kstack_top;     // 12: Top of kernel stack
    uint32_t ustack_alloc;   // 16: Base of allocated user stack (if Ring 3)
    uint32_t heap_start;     // 20: Start of user heap
    uint32_t heap_end;       // 24: End of user heap (brk)
    task_state_t state;      // 28: Task state
    uint32_t* page_directory;// 32: Page directory pointer
    uint32_t cr3;            // 36: CR3 control register value
    uint32_t parent_id;      // 40: Parent PID
    int exit_code;           // 44: Exit status code
    uint32_t pending_signals;// 48: Pending signals bitmask
    int wait_target_pid;     // 52: PID waiting for (-1 for any child)
    int priority;            // 56: Priority
    int dynamic_priority;    // 60: Dynamic priority
    int runtime_credit;      // 64: Runtime credit
    void (*entry)();         // 68: Entry point
    uint32_t privilege;      // 72: Privilege level (0 or 3)
    uint32_t sleep_ticks;    // 76: Sleep ticks
    char name[32];           // 80: Process name
    char cwd[256];           // 112: Current working directory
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