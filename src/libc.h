#ifndef LIBC_H
#define LIBC_H

#include "syscall.h"
#include <stdarg.h>

// File open flags
#define O_RDONLY  0
#define O_WRONLY  1
#define O_RDWR    2
#define O_CREAT   64
#define O_APPEND  1024
#define O_TRUNC   512

// lseek whence values
#define SEEK_SET  0
#define SEEK_CUR  1
#define SEEK_END  2

// File type constants
#define S_IFREG   0100000
#define S_IFDIR   0040000
#define S_IFLNK   0120000
#define S_IRUSR   0400
#define S_IWUSR   0200
#define S_IXUSR   0100
#define S_IRGRP   0040
#define S_IWGRP   0020
#define S_IXGRP   0010
#define S_IROTH   0004
#define S_IWOTH   0002
#define S_IXOTH   0001

typedef struct {
    unsigned int   st_ino;    /* inode number */
    unsigned short st_mode;   /* file mode/permissions */
    unsigned short st_nlink;  /* number of hard links */
    unsigned int   st_size;   /* total size, in bytes */
    unsigned char  st_type;   /* file type: 1=file, 2=dir, 3=symlink */
    unsigned char  _pad[3];
} stat_t;

// File API
int   open    (const char* filename, int flags);
int   read    (int fd, void* buf, unsigned int count);
int   write   (int fd, const void* buf, unsigned int count);
int   close   (int fd);
int   lseek   (int fd, int offset, int whence);
int   fstat   (int fd, stat_t* st);
int   stat    (const char* path, stat_t* st);
int   unlink  (const char* path);
int   link    (const char* oldpath, const char* newpath);
int   symlink (const char* target, const char* linkpath);
int   readlink(const char* path, char* buf, unsigned int bufsize);
int   chmod   (const char* path, unsigned short mode);

// Memory API
void* malloc(unsigned int size);
void  free(void* ptr);

// I/O API
int printf(const char* format, ...);
int scanf(const char* format, ...);
int sprintf(char* buf, const char* format, ...);
int sscanf(const char* buf, const char* format, ...);

#endif /* LIBC_H */
