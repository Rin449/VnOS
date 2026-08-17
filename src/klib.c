#include "klib.h"
#include "vga_driver.h"

void* memset(void* dest, int val, size_t len) {
    uint8_t* p = (uint8_t*)dest;
    while (len--) *p++ = (uint8_t)val;
    return dest;
}

void* memcpy(void* dest, const void* src, size_t len) {
    uint8_t* d = (uint8_t*)dest;
    const uint8_t* s = (const uint8_t*)src;
    while (len--) *d++ = *s++;
    return dest;
}

void* memmove(void* dest, const void* src, size_t len) {
    uint8_t* d = (uint8_t*)dest;
    const uint8_t* s = (const uint8_t*)src;

    if (d == s || len == 0) return dest;

    if (d < s) {
        while (len--) *d++ = *s++;
    } else {
        d += len;
        s += len;
        while (len--) *--d = *--s;
    }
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

int strncmp(const char* s1, const char* s2, size_t n) {
    while (n-- && *s1 && *s2 && *s1 == *s2) { s1++; s2++; }
    if (n == (size_t)-1) return 0; 
    return (unsigned char)*s1 - (unsigned char)*s2;
}

char* strcpy(char* dest, const char* src) {
    char* d = dest;
    while ((*d++ = *src++));
    return dest;
}

char* strncpy(char* dest, const char* src, size_t n) {
    char* d = dest;
    while (n && (*d++ = *src++)) n--;
    while (n--) *d++ = '\0'; 
    return dest;
}

void print_uint(unsigned int n) {
    char buf[11];
    int i = 10;
    buf[10] = '\0';
    if (n == 0) { print_char('0'); return; }
    while (n > 0 && i > 0) {
        buf[--i] = '0' + (n % 10);
        n /= 10;
    }
    print_string(buf + i);
}

char* strcat(char* dest, const char* src) {
    char* d = dest;
    while (*d) d++;
    while ((*d++ = *src++));
    return dest;
}

void print_hex(unsigned int n) {
    static const char hex_digits[] = "0123456789ABCDEF";
    char buf[9];
    buf[8] = '\0';
    if (n == 0) {
        print_string("0");
        return;
    }
    int i = 8;
    while (n > 0 && i > 0) {
        buf[--i] = hex_digits[n & 0x0F];
        n >>= 4;
    }
    print_string(buf + i);
}