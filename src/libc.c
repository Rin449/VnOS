#include "libc.h"

/* Standard memory and string functions for User Mode */

void* memset(void* dest, int val, unsigned int len) {
    unsigned char* p = (unsigned char*)dest;
    while (len--) *p++ = (unsigned char)val;
    return dest;
}

void* memcpy(void* dest, const void* src, unsigned int len) {
    unsigned char* d = (unsigned char*)dest;
    const unsigned char* s = (const unsigned char*)src;
    while (len--) *d++ = *s++;
    return dest;
}

int strlen(const char* s) {
    int n = 0;
    while (*s++) n++;
    return n;
}

int strcmp(const char* s1, const char* s2) {
    while (*s1 && *s2 && *s1 == *s2) { s1++; s2++; }
    return (unsigned char)*s1 - (unsigned char)*s2;
}

int strncmp(const char* s1, const char* s2, unsigned int n) {
    while (n-- && *s1 && *s2 && *s1 == *s2) { s1++; s2++; }
    if (n == (unsigned int)-1) return 0;
    return (unsigned char)*s1 - (unsigned char)*s2;
}

char* strcpy(char* dest, const char* src) {
    char* d = dest;
    while ((*d++ = *src++));
    return dest;
}

char* strncpy(char* dest, const char* src, unsigned int n) {
    char* d = dest;
    while (n && (*d++ = *src++)) n--;
    while (n--) *d++ = '\0';
    return dest;
}

char* strcat(char* dest, const char* src) {
    char* d = dest;
    while (*d) d++;
    while ((*d++ = *src++));
    return dest;
}

/* User Memory Allocator (malloc/free) */

typedef struct malloc_header {
    unsigned int size;
    int is_free;
    struct malloc_header* next;
} malloc_header_t;

static malloc_header_t* malloc_head = NULL;

void* malloc(unsigned int size) {
    if (size == 0) return NULL;
    
    // Align block size to 8 bytes for performance and alignment requirements
    size = (size + 7) & ~7;
    
    malloc_header_t* curr = malloc_head;
    malloc_header_t* prev = NULL;
    
    // 1. Search existing blocks (First-Fit)
    while (curr) {
        if (curr->is_free && curr->size >= size) {
            // Check if we can split the block
            if (curr->size >= size + sizeof(malloc_header_t) + 8) {
                malloc_header_t* new_block = (malloc_header_t*)((char*)curr + sizeof(malloc_header_t) + size);
                new_block->size = curr->size - size - sizeof(malloc_header_t);
                new_block->is_free = 1;
                new_block->next = curr->next;
                
                curr->size = size;
                curr->is_free = 0;
                curr->next = new_block;
            } else {
                curr->is_free = 0;
            }
            return (void*)(curr + 1);
        }
        prev = curr;
        curr = curr->next;
    }
    
    // 2. Request new pages from Kernel via sbrk
    unsigned int alloc_size = size + sizeof(malloc_header_t);
    unsigned int page_aligned_size = (alloc_size + 4095) & ~4095;
    
    void* sbrk_res = user_sbrk((int)page_aligned_size);
    if (sbrk_res == (void*)-1) {
        return NULL;
    }
    
    malloc_header_t* new_block = (malloc_header_t*)sbrk_res;
    new_block->size = page_aligned_size - sizeof(malloc_header_t);
    new_block->is_free = 0;
    new_block->next = NULL;
    
    if (prev) {
        prev->next = new_block;
    } else {
        malloc_head = new_block;
    }
    
    // Split the new block if we obtained extra memory
    if (new_block->size >= size + sizeof(malloc_header_t) + 8) {
        malloc_header_t* free_block = (malloc_header_t*)((char*)new_block + sizeof(malloc_header_t) + size);
        free_block->size = new_block->size - size - sizeof(malloc_header_t);
        free_block->is_free = 1;
        free_block->next = NULL;
        
        new_block->size = size;
        new_block->next = free_block;
    }
    
    return (void*)(new_block + 1);
}

void free(void* ptr) {
    if (!ptr) return;
    
    malloc_header_t* block = (malloc_header_t*)ptr - 1;
    block->is_free = 1;
    
    // Coalesce adjacent free blocks to prevent fragmentation
    malloc_header_t* curr = malloc_head;
    while (curr) {
        if (curr->is_free && curr->next && curr->next->is_free) {
            curr->size += sizeof(malloc_header_t) + curr->next->size;
            curr->next = curr->next->next;
        } else {
            curr = curr->next;
        }
    }
}

/* User Simulated File Descriptor Table */

typedef struct {
    char filename[32];
    unsigned int offset;
    int is_used;
    int flags;
} user_fd_t;

static user_fd_t user_fds[16];
static int fds_initialized = 0;

static void init_fds(void) {
    if (!fds_initialized) {
        memset(user_fds, 0, sizeof(user_fds));
        // FD 0, 1, 2 are pre-allocated for stdin/stdout/stderr
        strcpy(user_fds[0].filename, "stdin");
        user_fds[0].is_used = 1;
        strcpy(user_fds[1].filename, "stdout");
        user_fds[1].is_used = 1;
        strcpy(user_fds[2].filename, "stderr");
        user_fds[2].is_used = 1;
        fds_initialized = 1;
    }
}

int open(const char* filename, int flags) {
    init_fds();
    
    // Find a free FD slot (starting at index 3)
    int fd = -1;
    for (int i = 3; i < 16; i++) {
        if (!user_fds[i].is_used) {
            fd = i;
            break;
        }
    }
    if (fd == -1) return -1;
    
    // Check if file exists, or if O_CREAT is specified
    char dummy_buf[1];
    int size = user_read(filename, dummy_buf, 0); // Check file status
    if (size < 0) {
        if (flags & O_CREAT) {
            int res = user_create(filename);
            if (res < 0) return -1;
        } else {
            return -1; // File not found
        }
    }
    
    strncpy(user_fds[fd].filename, filename, 31);
    user_fds[fd].filename[31] = '\0';
    user_fds[fd].offset = 0;
    user_fds[fd].flags = flags;
    user_fds[fd].is_used = 1;
    
    return fd;
}

int close(int fd) {
    init_fds();
    if (fd < 0 || fd >= 16 || !user_fds[fd].is_used) return -1;
    
    if (fd < 3) return 0; // Don't close standard console streams
    
    user_fds[fd].is_used = 0;
    return 0;
}

int lseek(int fd, int offset, int whence) {
    init_fds();
    if (fd < 3 || fd >= 16 || !user_fds[fd].is_used) return -1;

    int new_offset;
    if (whence == 0 /* SEEK_SET */) {
        new_offset = offset;
    } else if (whence == 1 /* SEEK_CUR */) {
        new_offset = (int)user_fds[fd].offset + offset;
    } else if (whence == 2 /* SEEK_END */) {
        static char tmp_buf[1];
        int file_size = user_read(user_fds[fd].filename, tmp_buf, 0);
        if (file_size < 0) file_size = 0;
        new_offset = file_size + offset;
    } else {
        return -1;
    }

    if (new_offset < 0) new_offset = 0;
    user_fds[fd].offset = (unsigned int)new_offset;
    return new_offset;
}

int fstat(int fd, stat_t* st) {
    init_fds();
    if (fd < 0 || fd >= 16 || !user_fds[fd].is_used || !st) return -1;
    if (fd < 3) {
        st->st_ino = fd;
        st->st_mode = 0666;
        st->st_nlink = 1;
        st->st_size = 0;
        st->st_type = 1;
        return 0;
    }
    return user_stat(user_fds[fd].filename, (void*)st);
}

int stat(const char* path, stat_t* st) {
    if (!path || !st) return -1;
    return user_stat(path, (void*)st);
}

int unlink(const char* path) {
    return user_delete(path);
}

int link(const char* oldpath, const char* newpath) {
    return user_link(oldpath, newpath);
}

int symlink(const char* target, const char* linkpath) {
    return user_symlink(target, linkpath);
}

int readlink(const char* path, char* buf, unsigned int bufsize) {
    return user_readlink(path, buf, bufsize);
}

int chmod(const char* path, unsigned short mode) {
    return user_chmod(path, (unsigned short)mode);
}

int read(int fd, void* buf, unsigned int count) {
    init_fds();
    if (fd < 0 || fd >= 16 || !user_fds[fd].is_used) return -1;
    
    if (fd == 0) {
        // Read from stdin (keyboard)
        char* char_buf = (char*)buf;
        unsigned int read_bytes = 0;
        while (read_bytes < count) {
            char c = user_getchar();
            if (c == '\r' || c == '\n') {
                user_putchar('\r');
                user_putchar('\n');
                break;
            }
            if (c == 8) { // Backspace handling
                if (read_bytes > 0) {
                    read_bytes--;
                    user_putchar(8);
                    user_putchar(' ');
                    user_putchar(8);
                }
                continue;
            }
            user_putchar(c);
            char_buf[read_bytes++] = c;
        }
        if (read_bytes < count) char_buf[read_bytes] = '\0';
        return read_bytes;
    }
    
    if (fd == 1 || fd == 2) return -1; // Cannot read from stdout/stderr
    
    static char temp_file_buf[4096];
    int file_size = user_read(user_fds[fd].filename, temp_file_buf, 4096);
    if (file_size < 0) return -1;
    
    if (user_fds[fd].offset >= (unsigned int)file_size) {
        return 0; // EOF reached
    }
    
    unsigned int available = file_size - user_fds[fd].offset;
    unsigned int to_read = (count < available) ? count : available;
    
    memcpy(buf, temp_file_buf + user_fds[fd].offset, to_read);
    user_fds[fd].offset += to_read;
    return to_read;
}

int write(int fd, const void* buf, unsigned int count) {
    init_fds();
    if (fd < 0 || fd >= 16 || !user_fds[fd].is_used) return -1;
    
    if (fd == 1 || fd == 2) {
        // Write to stdout/stderr
        const char* char_buf = (const char*)buf;
        for (unsigned int i = 0; i < count; i++) {
            user_putchar(char_buf[i]);
        }
        return count;
    }
    
    if (fd == 0) return -1; // Cannot write to stdin
    
    // Write to VNFS with offset simulation (Read-Modify-Write)
    static char temp_file_buf[4096];
    int file_size = user_read(user_fds[fd].filename, temp_file_buf, 4096);
    if (file_size < 0) file_size = 0;
    
    if (user_fds[fd].offset + count > 4096) {
        count = 4096 - user_fds[fd].offset; // Cap file size at 4KB limit
    }
    
    memcpy(temp_file_buf + user_fds[fd].offset, buf, count);
    
    int new_size = user_fds[fd].offset + count;
    if (new_size < file_size) new_size = file_size;
    
    int res = user_write(user_fds[fd].filename, temp_file_buf, new_size);
    if (res < 0) return -1;
    
    user_fds[fd].offset += count;
    return count;
}

/* User Formatting Helper Functions */

static void itoa(int val, char* buf, int base) {
    char tmp[32];
    int i = 0;
    int is_negative = 0;
    
    if (val == 0) {
        buf[0] = '0';
        buf[1] = '\0';
        return;
    }
    
    if (val < 0 && base == 10) {
        is_negative = 1;
        val = -val;
    }
    
    unsigned int uval = (unsigned int)val;
    while (uval > 0) {
        int rem = uval % base;
        tmp[i++] = (rem < 10) ? (rem + '0') : (rem - 10 + 'a');
        uval /= base;
    }
    
    int j = 0;
    if (is_negative) {
        buf[j++] = '-';
    }
    
    while (i > 0) {
        buf[j++] = tmp[--i];
    }
    buf[j] = '\0';
}

static void utoa(unsigned int val, char* buf, int base) {
    char tmp[32];
    int i = 0;
    
    if (val == 0) {
        buf[0] = '0';
        buf[1] = '\0';
        return;
    }
    
    while (val > 0) {
        int rem = val % base;
        tmp[i++] = (rem < 10) ? (rem + '0') : (rem - 10 + 'a');
        val /= base;
    }
    
    int j = 0;
    while (i > 0) {
        buf[j++] = tmp[--i];
    }
    buf[j] = '\0';
}

int sprintf(char* buf, const char* format, ...) {
    va_list args;
    va_start(args, format);
    int written = 0;
    const char* p = format;
    char* d = buf;
    
    while (*p) {
        if (*p == '%') {
            p++;
            if (*p == '\0') break;
            
            if (*p == '%') {
                *d++ = '%';
                written++;
            } else if (*p == 'c') {
                char c = (char)va_arg(args, int);
                *d++ = c;
                written++;
            } else if (*p == 's') {
                char* s = va_arg(args, char*);
                if (!s) s = "(null)";
                while (*s) {
                    *d++ = *s++;
                    written++;
                }
            } else if (*p == 'd') {
                int val = va_arg(args, int);
                char num_buf[32];
                itoa(val, num_buf, 10);
                char* s = num_buf;
                while (*s) {
                    *d++ = *s++;
                    written++;
                }
            } else if (*p == 'u') {
                unsigned int val = va_arg(args, unsigned int);
                char num_buf[32];
                utoa(val, num_buf, 10);
                char* s = num_buf;
                while (*s) {
                    *d++ = *s++;
                    written++;
                }
            } else if (*p == 'x' || *p == 'X') {
                unsigned int val = va_arg(args, unsigned int);
                char num_buf[32];
                utoa(val, num_buf, 16);
                char* s = num_buf;
                while (*s) {
                    *d++ = *s++;
                    written++;
                }
            }
        } else {
            *d++ = *p;
            written++;
        }
        p++;
    }
    *d = '\0';
    va_end(args);
    return written;
}

int printf(const char* format, ...) {
    static char printf_buf[1024];
    va_list args;
    va_start(args, format);
    
    int written = 0;
    const char* p = format;
    char* d = printf_buf;
    
    while (*p) {
        if (*p == '%') {
            p++;
            if (*p == '\0') break;
            
            if (*p == '%') {
                *d++ = '%';
                written++;
            } else if (*p == 'c') {
                char c = (char)va_arg(args, int);
                *d++ = c;
                written++;
            } else if (*p == 's') {
                char* s = va_arg(args, char*);
                if (!s) s = "(null)";
                while (*s) {
                    *d++ = *s++;
                    written++;
                }
            } else if (*p == 'd') {
                int val = va_arg(args, int);
                char num_buf[32];
                itoa(val, num_buf, 10);
                char* s = num_buf;
                while (*s) {
                    *d++ = *s++;
                    written++;
                }
            } else if (*p == 'u') {
                unsigned int val = va_arg(args, unsigned int);
                char num_buf[32];
                utoa(val, num_buf, 10);
                char* s = num_buf;
                while (*s) {
                    *d++ = *s++;
                    written++;
                }
            } else if (*p == 'x' || *p == 'X') {
                unsigned int val = va_arg(args, unsigned int);
                char num_buf[32];
                utoa(val, num_buf, 16);
                char* s = num_buf;
                while (*s) {
                    *d++ = *s++;
                    written++;
                }
            }
        } else {
            *d++ = *p;
            written++;
        }
        p++;
    }
    *d = '\0';
    va_end(args);
    
    write(1, printf_buf, written);
    return written;
}


int vsscanf(const char* buf, const char* format, va_list args) {
    int matched = 0;
    const char* p = format;
    const char* s = buf;
    
    while (*p && *s) {
        if (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r') {
            while (*s == ' ' || *s == '\t' || *s == '\n' || *s == '\r') s++;
            p++;
            continue;
        }
        
        if (*p == '%') {
            p++;
            if (*p == '\0') break;
            
            if (*p == 'c') {
                char* c = va_arg(args, char*);
                *c = *s++;
                matched++;
            } else if (*p == 's') {
                char* out_str = va_arg(args, char*);
                while (*s && *s != ' ' && *s != '\t' && *s != '\n' && *s != '\r') {
                    *out_str++ = *s++;
                }
                *out_str = '\0';
                matched++;
            } else if (*p == 'd') {
                int* out_val = va_arg(args, int*);
                int sign = 1;
                if (*s == '-') {
                    sign = -1;
                    s++;
                } else if (*s == '+') {
                    s++;
                }
                int val = 0;
                int digit_seen = 0;
                while (*s >= '0' && *s <= '9') {
                    val = val * 10 + (*s - '0');
                    s++;
                    digit_seen = 1;
                }
                if (digit_seen) {
                    *out_val = val * sign;
                    matched++;
                } else {
                    break;
                }
            }
        } else {
            if (*p == *s) {
                p++;
                s++;
            } else {
                break;
            }
        }
    }
    return matched;
}

int sscanf(const char* buf, const char* format, ...) {
    va_list args;
    va_start(args, format);
    int matched = vsscanf(buf, format, args);
    va_end(args);
    return matched;
}

int scanf(const char* format, ...) {
    static char scanf_buf[256];
    int len = read(0, scanf_buf, 255);
    if (len <= 0) return 0;
    scanf_buf[len] = '\0';
    
    va_list args;
    va_start(args, format);
    int matched = vsscanf(scanf_buf, format, args);
    va_end(args);
    return matched;
}