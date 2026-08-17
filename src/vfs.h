#ifndef VFS_H
#define VFS_H

#include "klib.h"

#define VFS_MAX_FILENAME  28
#define VFS_MAX_FILE_SIZE (64 * 1024 * 1024)
#define VFS_MAX_MOUNTS    8

typedef struct {
    uint32_t st_ino;
    uint16_t st_mode;
    uint16_t st_nlink;
    uint32_t st_size;
    uint8_t  st_type;
} vfs_stat_t;

typedef struct {
    int  (*create)  (const char* filename);
    int  (*read)    (const char* filename, char* buffer, unsigned int max_len);
    int  (*write)   (const char* filename, const char* buffer, unsigned int size);
    int  (*remove)  (const char* filename);
    int  (*stat)    (const char* filename);
    int  (*stat_full)(const char* filename, vfs_stat_t* st);
    void (*list)    (void);
    int  (*chdir)   (const char* path);
    int  (*mkdir)   (const char* path);
    int  (*link)    (const char* oldpath, const char* newpath);
    int  (*symlink) (const char* target, const char* linkpath);
    int  (*readlink)(const char* path, char* buf, unsigned int max_len);
    int  (*chmod)   (const char* path, uint16_t mode);
} vfs_operations_t;

typedef struct {
    char             fs_name[16];
    vfs_operations_t ops;
} file_system_t;

typedef struct {
    char             mount_point[64];
    file_system_t*   fs;
} vfs_mount_t;

void vfs_init      (void);
int  vfs_register  (file_system_t* fs);
int  vfs_mount     (const char* mount_point, file_system_t* fs);
int  vfs_unmount   (const char* mount_point);

int  vfs_create    (const char* filename);
int  vfs_read      (const char* filename, char* buffer, unsigned int max_len);
int  vfs_write     (const char* filename, const char* buffer, unsigned int size);
int  vfs_remove    (const char* filename);
int  vfs_stat      (const char* filename);
int  vfs_stat_full (const char* filename, vfs_stat_t* st);
void vfs_list      (void);
int  vfs_chdir     (const char* path);
int  vfs_mkdir     (const char* path);
int  vfs_link      (const char* oldpath, const char* newpath);
int  vfs_symlink   (const char* target, const char* linkpath);
int  vfs_readlink  (const char* path, char* buf, unsigned int max_len);
int  vfs_chmod     (const char* path, uint16_t mode);

#endif /* VFS_H */