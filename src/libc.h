#ifndef LIBC_H
#define LIBC_H

#include "syscall.h"
#include <stdarg.h>

// File API
#define O_RDONLY 0
#define O_WRONLY 1
#define O_RDWR   2
#define O_CREAT  64

int open(const char* filename, int flags);
int read(int fd, void* buf, unsigned int count);
int write(int fd, const void* buf, unsigned int count);
int close(int fd);

// Memory API
void* malloc(unsigned int size);
void free(void* ptr);

// I/O API
int printf(const char* format, ...);
int scanf(const char* format, ...);
int sprintf(char* buf, const char* format, ...);
int sscanf(const char* buf, const char* format, ...);

#endif /* LIBC_H */
