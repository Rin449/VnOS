#include "klib.h"
#include "syscall.h"

void user_print(const char* str) {
    asm volatile ("int $0x80" :: "a"(SYS_PRINT), "b"((uint32_t)str) : "memory");
}

unsigned int user_get_ticks(void) {
    unsigned int ticks;
    asm volatile ("int $0x80" : "=a"(ticks) : "a"(SYS_GETTICKS));
    return ticks;
}

char user_getchar(void) {
    char c;
    asm volatile ("int $0x80" : "=a"(c) : "a"(SYS_GETCHAR));
    return c;
}

void user_putchar(char c) {
    asm volatile ("int $0x80" :: "a"(SYS_PUTCHAR), "b"((uint32_t)c) : "memory");
}

void user_readline(char* buffer, unsigned int max_len) {
    if (max_len == 0) return;
    unsigned int i = 0;
    char c;
    while (i < max_len - 1) {
        asm volatile("int $0x80" : "=a"(c) : "a"(SYS_GETCHAR));
        if (c == 13 || c == '\n') break;
        if (c == 8) {
            if (i > 0) {
                i--;
                asm volatile("int $0x80" :: "a"(SYS_PUTCHAR), "b"((uint32_t)8));
                asm volatile("int $0x80" :: "a"(SYS_PUTCHAR), "b"((uint32_t)' '));
                asm volatile("int $0x80" :: "a"(SYS_PUTCHAR), "b"((uint32_t)8));
            }
            continue;
        }
        if (c >= ' ' && c <= '~') {
            asm volatile("int $0x80" :: "a"(SYS_PUTCHAR), "b"((uint32_t)c));
            buffer[i++] = c;
        }
    }
    buffer[i] = '\0';
    asm volatile("int $0x80" :: "a"(SYS_PUTCHAR), "b"((uint32_t)'\r'));
    asm volatile("int $0x80" :: "a"(SYS_PUTCHAR), "b"((uint32_t)'\n'));
}

void user_clear_screen(void) {
    asm volatile ("int $0x80" :: "a"(SYS_CLEAR));
}

int user_create(const char* filename) {
    int ret;
    asm volatile ("int $0x80" : "=a"(ret) : "a"(SYS_CREATE), "b"((uint32_t)filename) : "memory");
    return ret;
}

int user_write(const char* filename, const char* data, unsigned int size) {
    int ret;
    asm volatile ("int $0x80" : "=a"(ret) : "a"(SYS_WRITE), "b"((uint32_t)filename), "c"((uint32_t)data), "d"(size) : "memory");
    return ret;
}

int user_read(const char* filename, char* buffer, unsigned int max_len) {
    int ret;
    asm volatile ("int $0x80" : "=a"(ret) : "a"(SYS_READ), "b"((uint32_t)filename), "c"((uint32_t)buffer), "d"(max_len) : "memory");
    return ret;
}

int user_delete(const char* filename) {
    int ret;
    asm volatile ("int $0x80" : "=a"(ret) : "a"(SYS_DELETE), "b"((uint32_t)filename) : "memory");
    return ret;
}

void user_dir(void) {
    asm volatile ("int $0x80" :: "a"(SYS_DIR));
}

void user_sleep(unsigned int ticks) {
    asm volatile ("int $0x80" :: "a"(SYS_SLEEP), "b"(ticks) : "memory");
}

int user_exec(const char* filename) {
    int ret;
    asm volatile("int $0x80" : "=a"(ret) : "a"(SYS_EXEC), "b"((uint32_t)filename) : "memory");
    return ret;
}

int user_fork(void) {
    int ret;
    asm volatile("int $0x80" : "=a"(ret) : "a"(SYS_FORK) : "memory");
    return ret;
}

void user_exit(void) {
    asm volatile("int $0x80" :: "a"(SYS_EXIT) : "memory");
    while (1);
}

void* user_sbrk(int increment) {
    void* ret;
    asm volatile("int $0x80" : "=a"(ret) : "a"(SYS_SBRK), "b"(increment) : "memory");
    return ret;
}

int user_chdir(const char* path) {
    int ret;
    asm volatile ("int $0x80" : "=a"(ret) : "a"(SYS_CHDIR), "b"((uint32_t)path) : "memory");
    return ret;
}

int user_getcwd(char* buffer, unsigned int max_len) {
    int ret;
    asm volatile ("int $0x80" : "=a"(ret) : "a"(SYS_GETCWD), "b"((uint32_t)buffer), "c"(max_len) : "memory");
    return ret;
}

int user_mkdir(const char* path) {
    int ret;
    asm volatile ("int $0x80" : "=a"(ret) : "a"(SYS_MKDIR), "b"((uint32_t)path) : "memory");
    return ret;
}

void user_exit_code(int code) {
    asm volatile("int $0x80" :: "a"(SYS_EXIT), "b"((uint32_t)code) : "memory");
    while (1);
}

int user_waitpid(int pid, int* status, int options) {
    int ret;
    asm volatile("int $0x80" : "=a"(ret) : "a"(SYS_WAITPID), "b"((uint32_t)pid), "c"((uint32_t)status), "d"((uint32_t)options) : "memory");
    return ret;
}

int user_kill(int pid, int sig) {
    int ret;
    asm volatile("int $0x80" : "=a"(ret) : "a"(SYS_KILL), "b"((uint32_t)pid), "c"((uint32_t)sig) : "memory");
    return ret;
}

int user_getpid(void) {
    int ret;
    asm volatile("int $0x80" : "=a"(ret) : "a"(SYS_GETPID) : "memory");
    return ret;
}

int user_getppid(void) {
    int ret;
    asm volatile("int $0x80" : "=a"(ret) : "a"(SYS_GETPPID) : "memory");
    return ret;
}

int user_ps(char* buffer, unsigned int max_len) {
    int ret;
    asm volatile("int $0x80" : "=a"(ret) : "a"(SYS_PS), "b"((uint32_t)buffer), "c"(max_len) : "memory");
    return ret;
}

int user_link(const char* oldpath, const char* newpath) {
    int ret;
    asm volatile("int $0x80" : "=a"(ret) : "a"(SYS_LINK), "b"((uint32_t)oldpath), "c"((uint32_t)newpath) : "memory");
    return ret;
}

int user_symlink(const char* target, const char* linkpath) {
    int ret;
    asm volatile("int $0x80" : "=a"(ret) : "a"(SYS_SYMLINK), "b"((uint32_t)target), "c"((uint32_t)linkpath) : "memory");
    return ret;
}

int user_readlink(const char* path, char* buf, unsigned int max_len) {
    int ret;
    asm volatile("int $0x80" : "=a"(ret) : "a"(SYS_READLINK), "b"((uint32_t)path), "c"((uint32_t)buf), "d"(max_len) : "memory");
    return ret;
}

int user_chmod(const char* path, uint16_t mode) {
    int ret;
    asm volatile("int $0x80" : "=a"(ret) : "a"(SYS_CHMOD), "b"((uint32_t)path), "c"((uint32_t)mode) : "memory");
    return ret;
}

int user_stat(const char* path, void* stat_buf) {
    int ret;
    asm volatile("int $0x80" : "=a"(ret) : "a"(SYS_STAT), "b"((uint32_t)path), "c"((uint32_t)stat_buf) : "memory");
    return ret;
}