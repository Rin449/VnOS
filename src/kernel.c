#pragma GCC diagnostic ignored "-Wimplicit-function-declaration"
#include "vga_driver.h"
#include "ata.h"
#include "vfs.h"
#include "kheap.h"
#include "syscall.h"
#include "gdt.h"
#include "task.h"
#include "paging.h"
#include "pmm.h"
#include "elf.h"

#define NULL ((void*)0)
#define MAX_ARGV 8
#define MAX_CMD_NAME 16

__attribute__((aligned(16))) uint8_t kernel_stack_for_tss[16384];
__attribute__((aligned(16))) uint8_t user_stack_pool[4096];

void init_interrupts(void);
char keyboard_buffer_pop(void);
int keyboard_buffer_is_empty(void);
void init_vnos_fs(void);

extern volatile char last_pressed_char;
extern unsigned int timer_ticks;
extern void init_vnos_fs(void);



char input_buffer[128];

const char scancode_to_ascii[] = {
    0,  27, '1', '2', '3', '4', '5', '6', '7', '8', '9', '0', '-', '=', 8, 
    '\t', 'q', 'w', 'e', 'r', 't', 'y', 'u', 'i', 'o', 'p', '[', ']', 13, 
    0, 'a', 's', 'd', 'f', 'g', 'h', 'j', 'k', 'l', ';', '\'', '`', 0, 
    '\\', 'z', 'x', 'c', 'v', 'b', 'n', 'm', ',', '.', '/', 0, '*', 0, ' '
};

const char* exception_messages[] = {
    "Divide-by-Zero Error", "Reserved", "Reserved", "Reserved", "Reserved", 
    "Reserved", "Invalid Opcode", "Reserved", "Reserved", "Reserved", 
    "Reserved", "Reserved", "Reserved", "General Protection Fault", "Page Fault"
};

typedef struct {
    int argc;
    char* argv[MAX_ARGV];
} cmd_args_t;

typedef void (*cmd_handler_t)(cmd_args_t* args);

typedef struct {
    const char name[MAX_CMD_NAME];
    cmd_handler_t handler;
} cmd_entry_t;

void disable_pic(void) {
    outb(0x21, 0xFF);
    outb(0xA1, 0xFF);
}

void hang_cpu(void) {
    asm volatile("cli");
    while (1) { asm volatile("hlt"); }
}

void user_mode_entry(void) {
    user_clear_screen();
    user_print("\r\n=== VnOS User Mode Shell (Ring 3) v0.6 ===\r\n");
    user_print("Welcome! Type 'help' for available commands.\r\n\r\n");

    char cmd_buffer[128];

    while (1) {
        user_print("$ ");
        user_readline(cmd_buffer, 128);

        if (cmd_buffer[0] == '\0') continue;

        if (strcmp(cmd_buffer, "help") == 0) {
            user_print("Available commands:\n");
            user_print("  help, clear, ver, time, echo <text>, dir\n");
            user_print("  create <file>, write <file> <text>, read <file>, delete <file>\n");
            user_print("  exec <filename>\n");
        }
        else if (strcmp(cmd_buffer, "clear") == 0) {
            user_clear_screen();
        }
        else if (strcmp(cmd_buffer, "ver") == 0) {
            user_print("VnOS v0.6\r\n");
        }
        else if (strcmp(cmd_buffer, "time") == 0) {
            unsigned int t = user_get_ticks();
            user_print("Timer ticks: ");
            char num[16] = {0};
            int i = 14;
            if (t == 0) { user_print("0"); }
            else {
                while (t > 0 && i > 0) { num[--i] = '0' + (t % 10); t /= 10; }
                user_print(num + i);
            }
            user_print("\r\n");
        }
        else if (strncmp(cmd_buffer, "echo ", 5) == 0) {
            user_print(cmd_buffer + 5);
            user_print("\r\n");
        }
        else if (strcmp(cmd_buffer, "dir") == 0) {
            user_dir();
        }
        else if (strncmp(cmd_buffer, "create ", 7) == 0) {
            const char* fname = cmd_buffer + 7;
            int res = user_create(fname);
            if      (res ==  0) user_print("Thanh cong: Da tao file.\r\n");
            else if (res == -2) user_print("Loi: File da ton tai.\r\n");
            else                user_print("Loi: Khong the tao file.\r\n");
        }
        else if (strncmp(cmd_buffer, "write ", 6) == 0) {
            char* p = cmd_buffer + 6;
            char* fname = p;
            while (*p && *p != ' ') p++;
            if (*p == ' ') { *p = '\0'; p++; }
            int res = user_write(fname, p, strlen(p));
            if (res == 0) user_print("Thanh cong: Da ghi file.\r\n");
            else          user_print("Loi: Khong ghi duoc file.\r\n");
        }
        else if (strncmp(cmd_buffer, "read ", 5) == 0) {
            const char* fname = cmd_buffer + 5;
            char buf[512] = {0};
            int bytes = user_read(fname, buf, 512);
            if (bytes < 0) {
                user_print("Loi: File khong ton tai.\r\n");
            } else {
                user_print("--- NOI DUNG ---\r\n");
                if (bytes == 0) user_print("[FILE TRONG]");
                else            user_print(buf);
                user_print("\r\n----------------\r\n");
            }
        }
        else if (strncmp(cmd_buffer, "delete ", 7) == 0) {
            const char* fname = cmd_buffer + 7;
            int res = user_delete(fname);
            if (res == 0) user_print("Thanh cong: Da xoa file.\r\n");
            else          user_print("Loi: Khong xoa duoc file.\r\n");
        }
        else if (strncmp(cmd_buffer, "exec ", 5) == 0) {
            const char* fname = cmd_buffer + 5;
            user_print("Loading: ");
            user_print(fname);
            user_print("...\r\n");
            int pid = user_exec(fname);
            if (pid > 0) {
                user_print("OK, PID started.\r\n");
            } else {
                user_print("ELF load failed!\r\n");
            }
        }
        else {
            user_print("Command not found: ");
            user_print(cmd_buffer);
            user_print("\r\n");
        }
    }
}
char get_key(void) {
    while (1) {
        char c = keyboard_buffer_pop();
        if (c != 0) return c;
        task_wait_key();
    }
}

void read_line(void) {
    char* di = input_buffer;
    char c;
    int count = 0;

    while (1) {
        c = get_key();
        if (c == 13) break;
        if (c == 8) {
            if (di > input_buffer) {
                di--; count--; print_char(8);
            }
            continue;
        }
        if (count < 120) {
            print_char(c);
            *di++ = c;
            count++;
        }
    }
    *di = 0;
    print_string("\r\n");
}

void parse_command(char* cmd_line, cmd_args_t* args) {
    args->argc = 0;
    char* p = cmd_line;
    while (*p == ' ') p++;
    while (*p != '\0' && args->argc < MAX_ARGV) {
        args->argv[args->argc] = p;
        args->argc++;
        while (*p != '\0' && *p != ' ') p++;
        if (*p == ' ') {
            *p = '\0'; p++;
            while (*p == ' ') p++;
        }
    }
}

void cmd_clear(cmd_args_t* args) { clear_screen(); }
void cmd_ver(cmd_args_t* args) { print_string("\r\nVnOS v0.6\r\n"); }
void cmd_mem(cmd_args_t* agrs) {
    kheap_dump();
    print_string("\r\nThuc hien thu nghiem cap phat dong...\r\n");
    char* ptr1 = (char*)kmalloc(64);
    char* ptr2 = (char*)kmalloc(128);

    if (ptr1 && ptr2) {
        print_string("-> Cap phat thanh cong ptr1 (64 bytes) tai: 0x");
        print_uint((unsigned int)ptr1);
        print_string("\r\n-> Cap phat thanh cong ptr2 (128 bytes) tai: 0x");
        print_uint((unsigned int)ptr2);
        print_string("\r\n");

        strcpy(ptr1, "Hello VnOS Memory Management!");
        print_string("Du lieu ptr1: ");
        print_string(ptr1);
        print_string("\r\n");

        kheap_dump();
        print_string("Giai phong ptr1...\r\n");
        kfree(ptr1);

        kheap_dump();
        
        print_string("Giai phong ptr2...\r\n");
        kfree(ptr2);
    }
}
void cmd_time(cmd_args_t* args) {
    print_string("\r\nTimer ticks: ");
    print_char((timer_ticks / 100 % 10) + '0');
    print_char((timer_ticks / 10 % 10) + '0');
    print_char((timer_ticks % 10) + '0');
    print_string(" ticks.\r\n");
}

void cmd_dir(cmd_args_t* args) {
    vfs_list();
}

void cmd_create(cmd_args_t* args) {
    if (args->argc < 2) {
        print_string("\r\nCu phap: create <ten_file>\r\n");
        return;
    }
    int res = vfs_create(args->argv[1]);
    if (res == 0)      print_string("\r\nThanh cong: Da tao file.\r\n");
    else if (res == -2) print_string("\r\nLoi: File da ton tai tren dia.\r\n");
    else               print_string("\r\nLoi: Khong the tao file.\r\n");
}

void cmd_write(cmd_args_t* args) {
    if (args->argc < 3) {
        print_string("\r\nCu phap: write <ten_file> <noi_dung>\r\n");
        return;
    }
    char text_buffer[512] = {0};
    int offset = 0;

    for (int i = 2; i < args->argc; i++) {
        char* word = args->argv[i];
        int len = strlen(word);
        if (offset + len + 1 >= 512) break;
        if (i > 2) text_buffer[offset++] = ' ';
        for (int j = 0; j < len; j++) text_buffer[offset++] = word[j];
    }
    text_buffer[offset] = '\0';

    int res = vfs_write(args->argv[1], text_buffer, offset);
    if (res == 0) print_string("\r\nThanh cong: Du lieu da ghi.\r\n");
    else          print_string("\r\nLoi: Khong tim thay file hoac ghi that bai.\r\n");
}

void cmd_read(cmd_args_t* args) {
    if (args->argc < 2) {
        print_string("\r\nCu phap: read <ten_file>\r\n");
        return;
    }
    char read_output[512] = {0};
    int bytes_read = vfs_read(args->argv[1], read_output, 512);

    if (bytes_read >= 0) {
        print_string("\r\n--- NOI DUNG TU VFS ---\r\n");
        if (bytes_read == 0) print_string("[FILE TRONG]");
        else print_string(read_output);
        print_string("\r\n-----------------------\r\n");
    } else {
        print_string("\r\nLoi: Tap tin khong ton tai.\r\n");
    }
}

void cmd_delete(cmd_args_t* args) {
    if (args->argc < 2) {
        print_string("\r\nCu phap: delete <ten_file>\r\n");
        return;
    }
    int res = vfs_remove(args->argv[1]); 
    if (res == 0) print_string("\r\nThanh cong: Da xoa file.\r\n");
    else          print_string("\r\nLoi: Thao tac that bai.\r\n");
}

void cmd_echo(cmd_args_t* args) {
    print_string("\r\n");
    for (int i = 1; i < args->argc; i++) {
        print_string(args->argv[i]);
        if (i < args->argc - 1) print_string(" ");
    }
    print_string("\r\n");
}

void cmd_exec(cmd_args_t* args) {
    if (args->argc < 2) {
        print_string("\r\nCu phap: exec <ten_file.elf>\r\n");
        return;
    }

    const char* filename = args->argv[1];

    print_string("\r\nDang load ELF: ");
    print_string(filename);
    print_string("...\r\n");

    // Create the task first (with privilege 3 and normal priority)
    int pid = task_create(filename, (void(*)())0, 3, PRIORITY_NORMAL);
    if (pid <= 0) {
        print_string("Loi: Khong the tao task!\r\n");
        return;
    }

    // Find the newly created task PCB
    pcb_t* target_task = NULL;
    for (int i = 0; i < MAX_TASKS; i++) {
        if (tasks[i].state != TASK_STATE_UNUSED && tasks[i].id == pid) {
            target_task = &tasks[i];
            break;
        }
    }

    if (!target_task) {
        print_string("Loi: Khong tim thay task moi tao!\r\n");
        return;
    }

    uint32_t entry_point = 0;
    // Load the ELF segments into the target task's page directory
    int ret = elf_load(filename, &entry_point, target_task->page_directory);

    if (ret == 0 && entry_point != 0) {
        target_task->entry = (void(*)())entry_point;
        print_string("Da khoi chay chuong trinh (PID = ");
        print_uint(pid);
        print_string(")\r\n");
    } else {
        print_string("Loi: Load ELF that bai!\r\n");
        // Revert task creation
        target_task->state = TASK_STATE_UNUSED;
    }
}

void cmd_help_handler(cmd_args_t* args);

cmd_entry_t command_table[] = {
    {"help",   cmd_help_handler}, {"clear",  cmd_clear}, {"ver",    cmd_ver},
    {"mem",    cmd_mem},   {"dir",    cmd_dir},   {"create", cmd_create},
    {"write",  cmd_write}, {"read",   cmd_read},  {"delete", cmd_delete},
    {"echo",   cmd_echo},  {"time",   cmd_time}, {"exec",    cmd_exec}
};

#define NUM_COMMANDS (sizeof(command_table) / sizeof(cmd_entry_t))

void cmd_help_handler(cmd_args_t* args) {
    print_string("\r\nLenh ho tro:\r\n  ");
    for (unsigned int i = 0; i < NUM_COMMANDS; i++) {
        print_string(command_table[i].name);
        print_string(" ");
    }
    print_string("\r\n");
}

void process_command(void) {
    if (input_buffer[0] == 0) return;
    cmd_args_t args;
    parse_command(input_buffer, &args);
    if (args.argc == 0) return;

    for (unsigned int i = 0; i < NUM_COMMANDS; i++) {
        if (strcmp(args.argv[0], command_table[i].name) == 0) {
            command_table[i].handler(&args);
            return;
        }
    }
    print_string("\r\nLenh khong ton tai!\r\n");
}

mutex_t test_mutex;

void task2_entry(void) {
    char* vga = (char*)0xB8000;
    const char spinner[] = {'|', '/', '-', '\\'};
    int i = 0;
    while(1) {
        mutex_lock(&test_mutex);
        
        vga[78 * 2] = 'L';
        vga[78 * 2 + 1] = 0x0E; 
        
        for (int step = 0; step < 10; step++) {
            vga[79 * 2] = spinner[i];
            vga[79 * 2 + 1] = 0x0E;
            i = (i + 1) % 4;
            task_sleep(5); // Sleep 50ms
        }
        
        vga[78 * 2] = ' ';
        vga[78 * 2 + 1] = 0x07;
        
        mutex_unlock(&test_mutex);
        task_sleep(2); // Sleep 20ms outside lock
    }
}

void task3_entry(void) {
    char* vga = (char*)0xB8000;
    unsigned int count = 0;
    while(1) {
        mutex_lock(&test_mutex);
        
        vga[78 * 2] = 'L';
        vga[78 * 2 + 1] = 0x0A;
        
        for (int step = 0; step < 10; step++) {
            unsigned int temp = count;
            for (int col = 75; col >= 70; col--) {
                vga[col * 2] = '0' + (temp % 10);
                vga[col * 2 + 1] = 0x0A;
                temp /= 10;
            }
            count++;
            task_sleep(5); // Sleep 50ms
        }
        
        // Clear indicator
        vga[78 * 2] = ' ';
        vga[78 * 2 + 1] = 0x07;
        
        mutex_unlock(&test_mutex);
        task_sleep(2); // Sleep 20ms outside lock
    }
}

void kernel_main(void) {
    clear_screen();
    print_string("Dang khoi tao VnOS Core Layer (Ring 0)...\r\n");

    init_gdt();
    set_tss_stack((uint32_t)&kernel_stack_for_tss[16384]); 
    print_string(" -> Cap nhat GDT & kich hoat he thong TSS cho luong switch.\r\n");

    init_interrupts();
    print_string(" -> Nap IDT Gate dang ky xu ly ngat mem System Call.\r\n");

    pmm_init();
    paging_init();

    print_string(" -> PMM Test: Allocating page frame...\r\n");
    uint32_t f1 = pmm_alloc_frame();
    print_string("    -> Allocated frame 1 at: 0x");
    print_uint(f1);
    print_string(" (Dec)\r\n");
    
    print_string("    -> Freeing page frame 1...\r\n");
    pmm_free_frame(f1);
    
    uint32_t f2 = pmm_alloc_frame();
    print_string("    -> Re-allocated frame at: 0x");
    print_uint(f2);
    print_string(" (Dec)\r\n");
    pmm_free_frame(f2);

    kheap_init(0x100000, 0x100000); 

    vfs_init();
    init_vnos_fs();

    print_string(" -> Khoi tao bo lap lich Round-Robin (multitasking)...\r\n");
    task_init();
    
    mutex_init(&test_mutex);

    task_create("shell", user_mode_entry, 3, PRIORITY_NORMAL);
    task_create("spinner", task2_entry, 0, PRIORITY_LOW);
    task_create("counter", task3_entry, 0, PRIORITY_LOW);
    clear_screen();

    asm volatile("sti");

    task_exit();
}