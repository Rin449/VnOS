#include "vfs.h"
#include "vga_driver.h"

static file_system_t* active_fs = (void*)0;

void vfs_init(void) {
    active_fs = (void*)0;
}

int vfs_register(file_system_t* fs) {
    if (!fs) return -1;
    active_fs = fs;
    print_string("VFS: Registered [");
    print_string(fs->fs_name);
    print_string("]\r\n");
    return 0;
}

int vfs_create(const char* filename) {
    if (active_fs && active_fs->ops.create)
        return active_fs->ops.create(filename);
    return -1;
}

int vfs_read(const char* filename, char* buffer, unsigned int max_len) {
    if (active_fs && active_fs->ops.read)
        return active_fs->ops.read(filename, buffer, max_len);
    return -1;
}

int vfs_write(const char* filename, const char* buffer, unsigned int size) {
    if (active_fs && active_fs->ops.write)
        return active_fs->ops.write(filename, buffer, size);
    return -1;
}

int vfs_remove(const char* filename) {
    if (active_fs && active_fs->ops.remove)
        return active_fs->ops.remove(filename);
    return -1;
}

int vfs_stat(const char* filename) {
    if (active_fs && active_fs->ops.stat)
        return active_fs->ops.stat(filename);
    return -1;
}

void vfs_list(void) {
    if (active_fs && active_fs->ops.list)
        active_fs->ops.list();
    else
        print_string("\r\nNo filesystem active.\r\n");
}

int vfs_chdir(const char* path) {
    if (active_fs && active_fs->ops.chdir)
        return active_fs->ops.chdir(path);
    return -1;
}

int vfs_mkdir(const char* path) {
    if (active_fs && active_fs->ops.mkdir)
        return active_fs->ops.mkdir(path);
    return -1;
}

