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
#include "pci.h"
#include "rtl8139.h"
#include "net.h"
#include "arp.h"
#include "ip.h"
#include "icmp.h"
#include "udp.h"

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

/* ============================================================
 * Advanced User-Mode Shell v1.0
 * Features: History, Tab Completion, Env Vars, Redirection,
 *           Pipes, Background Jobs, POSIX-like commands
 * ============================================================ */

#define SHELL_HISTORY_SIZE  16
#define SHELL_ENV_MAX       32
#define SHELL_ENV_KEY_MAX   32
#define SHELL_ENV_VAL_MAX   128

/* --- Inline string helpers (kernel-only, no libc) --- */
static int scmp(const char* a, const char* b) {
    while (*a && *b && *a == *b) { a++; b++; }
    return (unsigned char)*a - (unsigned char)*b;
}
static int slen(const char* s) { int n = 0; while (*s++) n++; return n; }
static void strcopy(char* d, const char* s) { while ((*d++ = *s++)); }
static void strncopy(char* d, const char* s, int n) {
    while (n-- > 0 && (*d++ = *s++));
    if (n >= 0) *d = '\0';
}
static void uint_to_str(unsigned int v, char* buf) {
    if (v == 0) { buf[0] = '0'; buf[1] = '\0'; return; }
    char tmp[12]; int i = 0;
    while (v > 0) { tmp[i++] = '0' + (v % 10); v /= 10; }
    int j = 0;
    while (i > 0) buf[j++] = tmp[--i];
    buf[j] = '\0';
}

/* --- Environment variable table --- */
static char shell_env_keys[SHELL_ENV_MAX][SHELL_ENV_KEY_MAX];
static char shell_env_vals[SHELL_ENV_MAX][SHELL_ENV_VAL_MAX];
static int  shell_env_count = 0;

static void shell_env_init(void) {
    shell_env_count = 0;
    strcopy(shell_env_keys[0], "PATH");  strcopy(shell_env_vals[0], "/bin:/home"); shell_env_count++;
    strcopy(shell_env_keys[1], "USER");  strcopy(shell_env_vals[1], "root");        shell_env_count++;
    strcopy(shell_env_keys[2], "HOME");  strcopy(shell_env_vals[2], "/home");       shell_env_count++;
    strcopy(shell_env_keys[3], "SHELL"); strcopy(shell_env_vals[3], "/bin/shell");  shell_env_count++;
}

static const char* shell_env_get(const char* key) {
    for (int i = 0; i < shell_env_count; i++) {
        if (scmp(shell_env_keys[i], key) == 0) return shell_env_vals[i];
    }
    return "";
}

static void shell_env_set(const char* key, const char* val) {
    for (int i = 0; i < shell_env_count; i++) {
        if (scmp(shell_env_keys[i], key) == 0) {
            strncopy(shell_env_vals[i], val, SHELL_ENV_VAL_MAX - 1);
            return;
        }
    }
    if (shell_env_count < SHELL_ENV_MAX) {
        strncopy(shell_env_keys[shell_env_count], key, SHELL_ENV_KEY_MAX - 1);
        strncopy(shell_env_vals[shell_env_count], val, SHELL_ENV_VAL_MAX - 1);
        shell_env_count++;
    }
}

/* --- Variable expansion: replace $VAR in input --- */
static void shell_expand_vars(const char* src, char* dst, int max_len) {
    int di = 0;
    for (int si = 0; src[si] && di < max_len - 1; si++) {
        if (src[si] == '$' && src[si + 1] != '\0') {
            si++;
            char key[SHELL_ENV_KEY_MAX] = {0};
            int ki = 0;
            while (src[si] && src[si] != ' ' && src[si] != '/' && ki < SHELL_ENV_KEY_MAX - 1) {
                key[ki++] = src[si++];
            }
            si--; /* compensate for outer loop si++ */
            key[ki] = '\0';
            const char* val = shell_env_get(key);
            int vl = slen(val);
            for (int v = 0; v < vl && di < max_len - 1; v++) dst[di++] = val[v];
        } else {
            dst[di++] = src[si];
        }
    }
    dst[di] = '\0';
}

/* --- Command history --- */
static char shell_history[SHELL_HISTORY_SIZE][128];
static int  shell_history_count = 0;
static int  shell_history_idx   = 0;  /* for browsing */

static void history_push(const char* cmd) {
    if (cmd[0] == '\0') return;
    /* Don't push duplicates */
    if (shell_history_count > 0) {
        int last = (shell_history_count - 1) % SHELL_HISTORY_SIZE;
        if (scmp(shell_history[last], cmd) == 0) return;
    }
    int slot = shell_history_count % SHELL_HISTORY_SIZE;
    strncopy(shell_history[slot], cmd, 127);
    shell_history_count++;
    shell_history_idx = shell_history_count; /* reset browse position */
}

static const char* history_prev(void) {
    if (shell_history_count == 0) return NULL;
    if (shell_history_idx > 0) shell_history_idx--;
    int slot = shell_history_idx % SHELL_HISTORY_SIZE;
    return shell_history[slot];
}

static const char* history_next(void) {
    if (shell_history_idx < shell_history_count) shell_history_idx++;
    if (shell_history_idx == shell_history_count) return "";
    int slot = shell_history_idx % SHELL_HISTORY_SIZE;
    return shell_history[slot];
}

/* --- Tab completion candidates --- */
static const char* builtin_cmds[] = {
    "help","clear","ver","time","echo","dir","ls","cat","create","write","read",
    "delete","exec","cd","pwd","mkdir","ps","kill","chmod","link","ln","env",
    "export","history","net","nic","arp","arpwho","ping","udpsend",NULL
};

/* Returns the N-th completion that starts with prefix, or NULL */
static const char* shell_complete_nth(const char* prefix, int n) {
    int plen = slen(prefix);
    int found = 0;
    for (int i = 0; builtin_cmds[i]; i++) {
        int match = 1;
        for (int j = 0; j < plen; j++) {
            if (builtin_cmds[i][j] != prefix[j]) { match = 0; break; }
        }
        if (match) { if (found == n) return builtin_cmds[i]; found++; }
    }
    return NULL;
}

/* --- Interactive line reader with history & tab completion --- */
static int shell_readline(char* buf, int max_len) {
    int pos = 0;
    buf[0] = '\0';
    shell_history_idx = shell_history_count;

    while (1) {
        char c = user_getchar();

        if (c == '\r' || c == '\n') {
            user_putchar('\r'); user_putchar('\n');
            buf[pos] = '\0';
            return pos;
        }

        if (c == '\b' || c == 127) { /* Backspace */
            if (pos > 0) {
                pos--;
                user_putchar('\b'); user_putchar(' '); user_putchar('\b');
            }
            continue;
        }

        if (c == 0x11) { /* Up arrow */
            const char* prev = history_prev();
            if (prev) {
                /* Clear current line */
                while (pos > 0) { user_putchar('\b'); user_putchar(' '); user_putchar('\b'); pos--; }
                int pl = slen(prev);
                strncopy(buf, prev, max_len - 1);
                pos = (pl < max_len - 1) ? pl : max_len - 1;
                buf[pos] = '\0';
                user_print(buf);
            }
            continue;
        }

        if (c == 0x12) { /* Down arrow */
            const char* nx = history_next();
            while (pos > 0) { user_putchar('\b'); user_putchar(' '); user_putchar('\b'); pos--; }
            if (nx && nx[0]) {
                int nl = slen(nx);
                strncopy(buf, nx, max_len - 1);
                pos = (nl < max_len - 1) ? nl : max_len - 1;
                buf[pos] = '\0';
                user_print(buf);
            } else {
                buf[0] = '\0'; pos = 0;
            }
            continue;
        }

        if (c == '\t') { /* Tab completion */
            buf[pos] = '\0';
            /* find start of current word */
            int word_start = pos;
            while (word_start > 0 && buf[word_start - 1] != ' ') word_start--;
            const char* prefix = buf + word_start;
            const char* match = shell_complete_nth(prefix, 0);
            if (match) {
                /* erase partial word */
                int plen = slen(prefix);
                for (int i = 0; i < plen; i++) { user_putchar('\b'); user_putchar(' '); user_putchar('\b'); }
                /* write completion */
                int mlen = slen(match);
                for (int i = 0; i < mlen && (word_start + i) < max_len - 2; i++) {
                    buf[word_start + i] = match[i];
                    user_putchar(match[i]);
                }
                buf[word_start + mlen] = ' ';
                user_putchar(' ');
                pos = word_start + mlen + 1;
                buf[pos] = '\0';
            }
            continue;
        }

        if (c == 3) { /* Ctrl+C */
            user_print("^C\r\n");
            buf[0] = '\0';
            return 0;
        }

        if (pos < max_len - 1) {
            buf[pos++] = c;
            user_putchar(c);
        }
    }
}

/* --- Pipe buffer for | operator --- */
static char pipe_buf[4096];
static int  pipe_buf_len = 0;
static int  pipe_buf_pos = 0;
static int  using_pipe_in  = 0;  /* 1 if stdin reads from pipe_buf */
static int  using_pipe_out = 0;  /* 1 if stdout writes to pipe_buf */

/* --- Redirection state --- */
static char redir_out_file[128];  /* file for > or >> */
static int  redir_out_append = 0; /* 1 = append, 0 = truncate */
static char redir_in_file[128];   /* file for < */
static int  redir_out_active = 0;
static int  redir_in_active  = 0;
static char redir_out_buf[8192];  /* buffer for redirected output */
static int  redir_out_len = 0;

/* ---- exec helper that prints a uint ---- */
static void sprint_uint(char* buf, unsigned int v) { uint_to_str(v, buf); }

static void shell_print(const char* s) {
    if (using_pipe_out) {
        int l = slen(s);
        for (int i = 0; i < l && pipe_buf_len < (int)sizeof(pipe_buf) - 1; i++) {
            pipe_buf[pipe_buf_len++] = s[i];
        }
    } else if (redir_out_active) {
        int l = slen(s);
        for (int i = 0; i < l && redir_out_len < (int)sizeof(redir_out_buf) - 1; i++) {
            redir_out_buf[redir_out_len++] = s[i];
        }
    } else {
        user_print(s);
    }
}

/* --- Parse and execute a single command with redirection info already stripped --- */
static void shell_exec_cmd(char* cmd, int background) {
    /* Strip leading spaces */
    while (*cmd == ' ') cmd++;
    if (*cmd == '\0') return;

    /* ---- Tokenize ---- */
    char* argv[8] = {NULL};
    int argc = 0;
    char* p = cmd;
    while (*p == ' ') p++;
    while (*p && argc < 8) {
        argv[argc++] = p;
        while (*p && *p != ' ') p++;
        if (*p) { *p++ = '\0'; while (*p == ' ') p++; }
    }
    if (argc == 0) return;

    /* ========================
     * BUILT-IN COMMANDS
     * ======================== */

    /* help */
    if (scmp(argv[0], "help") == 0) {
        shell_print("Commands: help clear ver time echo dir ls cat create write read delete\r\n");
        shell_print("          exec cd pwd mkdir ps kill chmod link ln env export history net arp arpwho\r\n");
        return;
    }

    /* net / nic */
    if (scmp(argv[0], "net") == 0 || scmp(argv[0], "nic") == 0) {
        rtl8139_print_info();
        if (argc >= 2 && scmp(argv[1], "send") == 0) {
            uint8_t dummy_packet[64];
            memset(dummy_packet, 0xFF, 6);
            memcpy(dummy_packet + 6, rtl8139_device.mac, 6);
            dummy_packet[12] = 0x08; dummy_packet[13] = 0x00;
            for (int i = 14; i < 64; i++) dummy_packet[i] = (uint8_t)i;
            shell_print("Sending test raw Ethernet packet...\r\n");
            if (rtl8139_send_packet(dummy_packet, 64) == 0) {
                shell_print("Packet sent successfully.\r\n");
            } else {
                shell_print("Failed to send packet.\r\n");
            }
        }
        return;
    }

    /* arp */
    if (scmp(argv[0], "arp") == 0) {
        arp_print_table();
        return;
    }

    /* arpwho <ip> */
    if (scmp(argv[0], "arpwho") == 0) {
        if (argc < 2) {
            shell_print("Usage: arpwho <target_ip>\r\n");
            return;
        }
        uint32_t target_ip = parse_ip(argv[1]);
        if (target_ip == 0) {
            shell_print("Invalid IP address format!\r\n");
            return;
        }
        arp_send_request(target_ip);
        return;
    }

    /* ping <ip> */
    if (scmp(argv[0], "ping") == 0) {
        if (argc < 2) {
            shell_print("Usage: ping <target_ip>\r\n");
            return;
        }
        uint32_t target_ip = parse_ip(argv[1]);
        if (target_ip == 0) {
            shell_print("Invalid IP address format!\r\n");
            return;
        }
        shell_print("[ICMP] PING ");
        shell_print(argv[1]);
        shell_print(" with 28 bytes of data:\r\n");
        icmp_send_ping(target_ip);
        return;
    }

    /* udpsend <ip> <port> <message> */
    if (scmp(argv[0], "udpsend") == 0) {
        if (argc < 4) {
            shell_print("Usage: udpsend <target_ip> <target_port> <message>\r\n");
            return;
        }
        uint32_t target_ip = parse_ip(argv[1]);
        if (target_ip == 0) {
            shell_print("Invalid IP address format!\r\n");
            return;
        }
        unsigned int port = 0;
        for (char* s = argv[2]; *s; s++) port = port * 10 + (*s - '0');
        if (port == 0 || port > 65535) {
            shell_print("Invalid port number!\r\n");
            return;
        }
        const char* msg = argv[3];
        shell_print("Sending UDP message to ");
        shell_print(argv[1]);
        shell_print(":");
        shell_print(argv[2]);
        shell_print("...\r\n");
        if (udp_send(target_ip, 5000, (uint16_t)port, msg, strlen(msg)) == 0) {
            shell_print("UDP packet sent successfully.\r\n");
        } else {
            shell_print("Failed to send UDP packet.\r\n");
        }
        return;
    }

    /* clear */
    if (scmp(argv[0], "clear") == 0) { user_clear_screen(); return; }

    /* ver */
    if (scmp(argv[0], "ver") == 0) { shell_print("VnOS v1.0 (Ring 3 Shell)\r\n"); return; }

    /* history */
    if (scmp(argv[0], "history") == 0) {
        for (int i = 0; i < shell_history_count && i < SHELL_HISTORY_SIZE; i++) {
            int idx = (shell_history_count > SHELL_HISTORY_SIZE)
                      ? (shell_history_count - SHELL_HISTORY_SIZE + i)
                      : i;
            char num[8]; uint_to_str(idx + 1, num);
            shell_print("  "); shell_print(num); shell_print("  ");
            shell_print(shell_history[(idx) % SHELL_HISTORY_SIZE]);
            shell_print("\r\n");
        }
        return;
    }

    /* time */
    if (scmp(argv[0], "time") == 0) {
        unsigned int t = user_get_ticks();
        char num[16]; uint_to_str(t, num);
        shell_print("Uptime ticks: "); shell_print(num); shell_print("\r\n");
        return;
    }

    /* echo */
    if (scmp(argv[0], "echo") == 0) {
        for (int i = 1; i < argc; i++) {
            if (i > 1) shell_print(" ");
            shell_print(argv[i]);
        }
        shell_print("\r\n");
        return;
    }

    /* env */
    if (scmp(argv[0], "env") == 0) {
        for (int i = 0; i < shell_env_count; i++) {
            shell_print(shell_env_keys[i]); shell_print("=");
            shell_print(shell_env_vals[i]); shell_print("\r\n");
        }
        return;
    }

    /* export KEY=VAL  or  export KEY */
    if (scmp(argv[0], "export") == 0) {
        if (argc < 2) {
            for (int i = 0; i < shell_env_count; i++) {
                shell_print("export "); shell_print(shell_env_keys[i]);
                shell_print("="); shell_print(shell_env_vals[i]); shell_print("\r\n");
            }
            return;
        }
        static char kbuf[SHELL_ENV_KEY_MAX];
        static char vbuf[SHELL_ENV_VAL_MAX];
        kbuf[0] = '\0'; vbuf[0] = '\0';
        char* eq = argv[1];
        int ki = 0;
        while (*eq && *eq != '=') kbuf[ki++] = *eq++;
        kbuf[ki] = '\0';
        if (*eq == '=') { eq++; strncopy(vbuf, eq, SHELL_ENV_VAL_MAX - 1); }
        shell_env_set(kbuf, vbuf);
        return;
    }

    /* dir / ls */
    if (scmp(argv[0], "dir") == 0 || scmp(argv[0], "ls") == 0) {
        user_dir();
        return;
    }

    /* pwd */
    if (scmp(argv[0], "pwd") == 0) {
        static char cwd[256];
        cwd[0] = '\0';
        user_getcwd(cwd, 256);
        shell_print(cwd); shell_print("\r\n");
        return;
    }

    /* cd */
    if (scmp(argv[0], "cd") == 0) {
        const char* path = (argc >= 2) ? argv[1] : shell_env_get("HOME");
        if (!path || path[0] == '\0') path = "/";
        if (user_chdir(path) != 0) shell_print("cd: directory not found\r\n");
        return;
    }

    /* mkdir */
    if (scmp(argv[0], "mkdir") == 0) {
        if (argc < 2) { shell_print("Usage: mkdir <dir>\r\n"); return; }
        int r = user_mkdir(argv[1]);
        if (r == 0) shell_print("Directory created.\r\n");
        else shell_print("mkdir: failed.\r\n");
        return;
    }

    /* create */
    if (scmp(argv[0], "create") == 0) {
        if (argc < 2) { shell_print("Usage: create <file>\r\n"); return; }
        int r = user_create(argv[1]);
        if (r == 0) shell_print("File created.\r\n");
        else if (r == -2) shell_print("Error: file already exists.\r\n");
        else shell_print("Error: could not create file.\r\n");
        return;
    }

    /* write */
    if (scmp(argv[0], "write") == 0) {
        if (argc < 3) { shell_print("Usage: write <file> <text>\r\n"); return; }
        static char tbuf[512];
        tbuf[0] = '\0';
        int off = 0;
        for (int i = 2; i < argc; i++) {
            if (i > 2 && off < 510) tbuf[off++] = ' ';
            int l = slen(argv[i]);
            for (int j = 0; j < l && off < 511; j++) tbuf[off++] = argv[i][j];
        }
        tbuf[off] = '\0';
        int r = user_write(argv[1], tbuf, off);
        if (r == 0) shell_print("Written.\r\n"); else shell_print("Error: write failed.\r\n");
        return;
    }

    /* read / cat */
    if (scmp(argv[0], "read") == 0 || scmp(argv[0], "cat") == 0) {
        if (argc < 2) { shell_print("Usage: cat <file>\r\n"); return; }
        /* Support reading from pipe_buf as stdin if using_pipe_in */
        if (using_pipe_in && scmp(argv[0], "cat") == 0 && argc < 2) {
            shell_print(pipe_buf);
            return;
        }
        static char rbuf[512];
        rbuf[0] = '\0';
        int bytes = user_read(argv[1], rbuf, 511);
        if (bytes < 0) { shell_print("Error: file not found.\r\n"); return; }
        if (bytes == 0) shell_print("[empty file]");
        else shell_print(rbuf);
        shell_print("\r\n");
        return;
    }

    /* delete */
    if (scmp(argv[0], "delete") == 0 || scmp(argv[0], "rm") == 0) {
        if (argc < 2) { shell_print("Usage: delete <file>\r\n"); return; }
        int r = user_delete(argv[1]);
        if (r == 0) shell_print("Deleted.\r\n"); else shell_print("Error: delete failed.\r\n");
        return;
    }

    /* ps */
    if (scmp(argv[0], "ps") == 0) {
        static char psbuf[2048];
        psbuf[0] = '\0';
        user_ps(psbuf, sizeof(psbuf));
        shell_print(psbuf);
        return;
    }

    /* kill <pid> [sig] */
    if (scmp(argv[0], "kill") == 0) {
        if (argc < 2) { shell_print("Usage: kill <pid> [sig]\r\n"); return; }
        int pid = 0;
        for (char* s = argv[1]; *s; s++) pid = pid * 10 + (*s - '0');
        int sig = (argc >= 3) ? (argv[2][0] - '0') : 15; /* default SIGTERM */
        if (argc >= 3) {
            sig = 0;
            for (char* s = argv[2]; *s; s++) sig = sig * 10 + (*s - '0');
        }
        int r = user_kill(pid, sig);
        if (r == 0) shell_print("Signal sent.\r\n"); else shell_print("kill: no such process.\r\n");
        return;
    }

    /* chmod <mode> <file> */
    if (scmp(argv[0], "chmod") == 0) {
        if (argc < 3) { shell_print("Usage: chmod <mode> <file>\r\n"); return; }
        unsigned int mode = 0;
        for (char* s = argv[1]; *s; s++) mode = mode * 8 + (*s - '0');
        int r = user_chmod(argv[2], (unsigned short)mode);
        if (r == 0) shell_print("Mode changed.\r\n"); else shell_print("chmod: failed.\r\n");
        return;
    }

    /* link <src> <dst>  (hard link) */
    if (scmp(argv[0], "link") == 0) {
        if (argc < 3) { shell_print("Usage: link <src> <dst>\r\n"); return; }
        int r = user_link(argv[1], argv[2]);
        if (r == 0) shell_print("Hard link created.\r\n"); else shell_print("link: failed.\r\n");
        return;
    }

    /* ln [-s] <src> <dst>  (symlink) */
    if (scmp(argv[0], "ln") == 0) {
        int sym = 0;
        int si = 1;
        if (argc >= 2 && scmp(argv[1], "-s") == 0) { sym = 1; si = 2; }
        if (argc < si + 2) { shell_print("Usage: ln [-s] <src> <dst>\r\n"); return; }
        int r;
        if (sym) r = user_symlink(argv[si], argv[si + 1]);
        else     r = user_link(argv[si], argv[si + 1]);
        if (r == 0) shell_print("Link created.\r\n"); else shell_print("ln: failed.\r\n");
        return;
    }

    /* exec <filename> [&] */
    if (scmp(argv[0], "exec") == 0) {
        if (argc < 2) { shell_print("Usage: exec <file.elf> [&]\r\n"); return; }
        const char* fname = argv[1];
        shell_print("Loading: "); shell_print(fname); shell_print("...\r\n");
        int pid = user_fork();
        if (pid == 0) {
            user_exec(fname);
            user_exit();
        } else if (pid > 0) {
            char num[16]; uint_to_str(pid, num);
            shell_print("Started PID "); shell_print(num); shell_print("\r\n");
            if (!background) {
                int status = 0;
                user_waitpid(pid, &status, 0);
            }
        } else {
            shell_print("Fork failed!\r\n");
        }
        return;
    }

    /* Unknown command */
    shell_print("Command not found: "); shell_print(argv[0]); shell_print("\r\n");
}

/* --- Parse pipeline and redirection from raw command line --- */
static void shell_run_line(char* line) {
    /* Expand environment variables */
    static char expanded[256];
    expanded[0] = '\0';
    shell_expand_vars(line, expanded, sizeof(expanded));

    /* Check for background (&) */
    int bg = 0;
    int len = slen(expanded);
    if (len > 0 && expanded[len - 1] == '&') {
        bg = 1;
        expanded[len - 1] = '\0';
        /* trim trailing spaces */
        len--;
        while (len > 0 && expanded[len - 1] == ' ') { expanded[--len] = '\0'; }
    }

    /* Split on pipe '|' — simple single-pipe support */
    char* pipe_pos = NULL;
    for (int i = 0; expanded[i]; i++) {
        if (expanded[i] == '|') { pipe_pos = &expanded[i]; break; }
    }

    if (pipe_pos) {
        *pipe_pos = '\0';
        char* cmd1 = expanded;
        char* cmd2 = pipe_pos + 1;
        while (*cmd2 == ' ') cmd2++;

        /* Run cmd1 with stdout→pipe_buf */
        pipe_buf[0] = '\0'; pipe_buf_len = 0;
        using_pipe_out = 1;
        shell_exec_cmd(cmd1, 0);
        using_pipe_out = 0;
        pipe_buf[pipe_buf_len] = '\0';

        /* Run cmd2 with stdin from pipe_buf */
        pipe_buf_pos = 0;
        using_pipe_in = 1;
        shell_exec_cmd(cmd2, bg);
        using_pipe_in = 0;
        return;
    }

    /* Detect redirection tokens */
    redir_out_active = 0; redir_in_active = 0;
    redir_out_append = 0;
    redir_out_buf[0] = '\0'; redir_out_len = 0;

    static char cmd_part[256];
    cmd_part[0] = '\0';
    int ci = 0;
    for (int i = 0; expanded[i]; ) {
        if (expanded[i] == '>' && expanded[i + 1] == '>') {
            /* >> append */
            redir_out_append = 1;
            redir_out_active = 1;
            i += 2; while (expanded[i] == ' ') i++;
            int fi = 0;
            while (expanded[i] && expanded[i] != ' ') redir_out_file[fi++] = expanded[i++];
            redir_out_file[fi] = '\0';
        } else if (expanded[i] == '>') {
            /* > truncate */
            redir_out_active = 1; redir_out_append = 0;
            i++; while (expanded[i] == ' ') i++;
            int fi = 0;
            while (expanded[i] && expanded[i] != ' ') redir_out_file[fi++] = expanded[i++];
            redir_out_file[fi] = '\0';
        } else if (expanded[i] == '<') {
            /* < input redirect */
            redir_in_active = 1;
            i++; while (expanded[i] == ' ') i++;
            int fi = 0;
            while (expanded[i] && expanded[i] != ' ') redir_in_file[fi++] = expanded[i++];
            redir_in_file[fi] = '\0';
        } else {
            if (ci < 255) cmd_part[ci++] = expanded[i++];
            else i++;
        }
    }
    cmd_part[ci] = '\0';

    /* If input redirect: load file into pipe buffer and set as stdin */
    if (redir_in_active) {
        static char fbuf[4096];
        fbuf[0] = '\0';
        int fb = user_read(redir_in_file, fbuf, sizeof(fbuf) - 1);
        if (fb > 0) {
            for (int i = 0; i < fb && pipe_buf_len < (int)sizeof(pipe_buf) - 1; i++)
                pipe_buf[pipe_buf_len++] = fbuf[i];
            pipe_buf[pipe_buf_len] = '\0';
            using_pipe_in = 1;
        }
    }

    shell_exec_cmd(cmd_part, bg);

    if (redir_in_active) { using_pipe_in = 0; pipe_buf_len = 0; }

    /* Flush output redirect */
    if (redir_out_active && redir_out_len > 0) {
        redir_out_buf[redir_out_len] = '\0';
        if (redir_out_append) {
            /* Read existing, append, write back */
            static char existing[4096];
            existing[0] = '\0';
            int exist_len = user_read(redir_out_file, existing, sizeof(existing) - 1);
            if (exist_len < 0) exist_len = 0;
            if (exist_len + redir_out_len < (int)sizeof(existing) - 1) {
                for (int i = 0; i < redir_out_len; i++) existing[exist_len + i] = redir_out_buf[i];
                user_write(redir_out_file, existing, exist_len + redir_out_len);
            }
        } else {
            /* Create if not exists, then write */
            user_create(redir_out_file);
            user_write(redir_out_file, redir_out_buf, redir_out_len);
        }
        redir_out_len = 0;
        redir_out_active = 0;
    }
}

void user_mode_entry(void) {
    user_clear_screen();
    user_print("\r\n=== VnOS User Mode Shell v1.0 (Ring 3) ===\r\n");
    user_print("Type 'help' for commands. Up/Down=History, Tab=Complete.\r\n\r\n");

    shell_env_init();

    static char cmd_buffer[256];
    static char prompt[64];

    while (1) {
        /* Build prompt with CWD */
        static char cwd[128];
        cwd[0] = '\0';
        user_getcwd(cwd, sizeof(cwd));
        prompt[0] = '\0';
        /* simple: "root@vnos:/cwd$ " */
        int pi = 0;
        const char* host = "root@vnos:";
        for (int i = 0; host[i]; i++) prompt[pi++] = host[i];
        for (int i = 0; cwd[i] && pi < 60; i++) prompt[pi++] = cwd[i];
        prompt[pi++] = '$'; prompt[pi++] = ' '; prompt[pi] = '\0';
        user_print(prompt);

        int len = shell_readline(cmd_buffer, sizeof(cmd_buffer));
        if (len == 0) continue;
        history_push(cmd_buffer);
        shell_run_line(cmd_buffer);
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

void cmd_net(cmd_args_t* args) {
    rtl8139_print_info();
    if (args->argc >= 2 && strcmp(args->argv[1], "send") == 0) {
        uint8_t dummy_packet[64];
        memset(dummy_packet, 0xFF, 6);
        memcpy(dummy_packet + 6, rtl8139_device.mac, 6);
        dummy_packet[12] = 0x08; dummy_packet[13] = 0x00;
        for (int i = 14; i < 64; i++) dummy_packet[i] = (uint8_t)i;
        print_string("Sending test raw Ethernet packet...\r\n");
        if (rtl8139_send_packet(dummy_packet, 64) == 0) {
            print_string("Packet sent successfully.\r\n");
        } else {
            print_string("Failed to send packet.\r\n");
        }
    }
}

void cmd_help_handler(cmd_args_t* args);

cmd_entry_t command_table[] = {
    {"help",   cmd_help_handler}, {"clear",  cmd_clear}, {"ver",    cmd_ver},
    {"mem",    cmd_mem},   {"dir",    cmd_dir},   {"create", cmd_create},
    {"write",  cmd_write}, {"read",   cmd_read},  {"delete", cmd_delete},
    {"echo",   cmd_echo},  {"time",   cmd_time}, {"exec",    cmd_exec},
    {"net",    cmd_net}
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

    print_string(" -> Khoi tao PCI & Driver RTL8139 NIC...\r\n");
    rtl8139_init();

    print_string(" -> Khoi tao ARP Protocol Stack & ARP Cache...\r\n");
    arp_init();

    print_string(" -> Khoi tao bo lap lich Round-Robin (multitasking)...\r\n");
    asm volatile("cli");
    task_init();
    
    mutex_init(&test_mutex);

    task_create("shell", user_mode_entry, 0, PRIORITY_NORMAL);
    task_create("spinner", task2_entry, 0, PRIORITY_LOW);
    task_create("counter", task3_entry, 0, PRIORITY_LOW);
    clear_screen();

    asm volatile("sti");

    task_exit();
}