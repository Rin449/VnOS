#ifndef VFS_H
#define VFS_H

#define VFS_MAX_FILENAME  12
#define VFS_MAX_FILE_SIZE 4096

typedef struct {
    int  (*create)(const char* filename);
    int  (*read)  (const char* filename, char* buffer, unsigned int max_len);
    int  (*write) (const char* filename, const char* buffer, unsigned int size);
    int  (*remove)(const char* filename);
    int  (*stat)  (const char* filename);
    void (*list)  (void);
    int  (*chdir) (const char* path);
    int  (*mkdir) (const char* path);
} vfs_operations_t;

typedef struct {
    char             fs_name[16];
    vfs_operations_t ops;
} file_system_t;

void vfs_init    (void);
int  vfs_register(file_system_t* fs);

int  vfs_create(const char* filename);
int  vfs_read  (const char* filename, char* buffer, unsigned int max_len);
int  vfs_write (const char* filename, const char* buffer, unsigned int size);
int  vfs_remove(const char* filename);
int  vfs_stat  (const char* filename);
void vfs_list  (void);
int  vfs_chdir (const char* path);
int  vfs_mkdir (const char* path);

#endif /* VFS_H */