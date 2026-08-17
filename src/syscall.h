#ifndef SYSCALL_H
#define SYSCALL_H

#include "klib.h"

#define SYS_PRINT      1
#define SYS_GETTICKS   2
#define SYS_GETCHAR    3
#define SYS_PUTCHAR    4
#define SYS_READLINE   5
#define SYS_CLEAR      6
#define SYS_CREATE     7
#define SYS_WRITE      8
#define SYS_READ       9
#define SYS_DELETE     10
#define SYS_DIR        11
#define SYS_SLEEP      12
#define SYS_WAITKEY    13   /* Block task cho đến khi có phím trong buffer */
#define SYS_EXEC       14
#define SYS_FORK       15
#define SYS_EXIT       16
#define SYS_SBRK       17
#define SYS_CHDIR      18
#define SYS_GETCWD     19
#define SYS_MKDIR      20
#define SYS_WAITPID    21
#define SYS_KILL       22
#define SYS_GETPID     23
#define SYS_GETPPID    24
#define SYS_PS         25
#define SYS_LINK       26
#define SYS_SYMLINK    27
#define SYS_READLINK   28
#define SYS_CHMOD      29
#define SYS_STAT       30

void user_print(const char* str);
unsigned int user_get_ticks(void);
char user_getchar(void);
void user_putchar(char c);
void user_readline(char* buffer, unsigned int max_len);
void user_clear_screen(void);
int  user_create(const char* filename);
int  user_write(const char* filename, const char* data, unsigned int size);
int  user_read(const char* filename, char* buffer, unsigned int max_len);
int  user_delete(const char* filename);
void user_dir(void);
void user_sleep(unsigned int ticks);
int  user_exec(const char* filename);
int  user_fork(void);
void user_exit(void);
void user_exit_code(int code);
int  user_waitpid(int pid, int* status, int options);
int  user_kill(int pid, int sig);
int  user_getpid(void);
int  user_getppid(void);
int  user_ps(char* buffer, unsigned int max_len);
void* user_sbrk(int increment);
int  user_chdir(const char* path);
int  user_getcwd(char* buffer, unsigned int max_len);
int  user_mkdir(const char* path);
int  user_link(const char* oldpath, const char* newpath);
int  user_symlink(const char* target, const char* linkpath);
int  user_readlink(const char* path, char* buf, unsigned int max_len);
int  user_chmod(const char* path, uint16_t mode);
int  user_stat(const char* path, void* stat_buf);

#endif