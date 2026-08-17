#ifndef KLIB_H
#define KLIB_H

typedef unsigned int   size_t;
typedef unsigned char  uint8_t;
typedef unsigned short uint16_t;
typedef unsigned int   uint32_t;

#define NULL ((void*)0)

void* memset (void* dest, int val, size_t len);
void* memcpy (void* dest, const void* src, size_t len);
void* memmove(void* dest, const void* src, size_t len);

int strlen (const char* s);
int strcmp (const char* s1, const char* s2);
int strncmp(const char* s1, const char* s2, size_t n);
char* strcpy (char* dest, const char* src);
char* strncpy(char* dest, const char* src, size_t n);
char* strcat(char* dest, const char* src);

void  print_uint(unsigned int n); 
void  print_hex(unsigned int n);

static inline uint32_t __attribute__((always_inline)) irq_save(void) {
    uint32_t eflags;
    asm volatile("pushfl; cli; pop %0" : "=r"(eflags) :: "memory");
    return eflags;
}

static inline void __attribute__((always_inline)) irq_restore(uint32_t eflags) {
    if (eflags & 0x200) {
        asm volatile("sti");
    }
}
#endif