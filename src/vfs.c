#include "vfs.h"
#include "vga_driver.h"

static vfs_mount_t mount_table[VFS_MAX_MOUNTS];
static int num_mounts = 0;
static file_system_t* active_fs = (void*)0;

void vfs_init(void) {
    num_mounts = 0;
    active_fs = (void*)0;
    for (int i = 0; i < VFS_MAX_MOUNTS; i++) {
        mount_table[i].mount_point[0] = '\0';
        mount_table[i].fs = (void*)0;
    }
}

int vfs_mount(const char* mount_point, file_system_t* fs) {
    if (!mount_point || !fs) return -1;
    if (num_mounts >= VFS_MAX_MOUNTS) return -1;

    for (int i = 0; i < num_mounts; i++) {
        if (strcmp(mount_table[i].mount_point, mount_point) == 0) {
            mount_table[i].fs = fs;
            return 0;
        }
    }

    strncpy(mount_table[num_mounts].mount_point, mount_point, sizeof(mount_table[num_mounts].mount_point) - 1);
    mount_table[num_mounts].fs = fs;
    num_mounts++;
    return 0;
}

int vfs_unmount(const char* mount_point) {
    if (!mount_point) return -1;
    for (int i = 0; i < num_mounts; i++) {
        if (strcmp(mount_table[i].mount_point, mount_point) == 0) {
            for (int j = i; j < num_mounts - 1; j++) {
                mount_table[j] = mount_table[j + 1];
            }
            num_mounts--;
            return 0;
        }
    }
    return -1;
}

static file_system_t* get_fs_for_path(const char* path) {
    (void)path;
    // Currently default to root mount or active_fs
    if (num_mounts > 0 && mount_table[0].fs) {
        return mount_table[0].fs;
    }
    return active_fs;
}

int vfs_register(file_system_t* fs) {
    if (!fs) return -1;
    active_fs = fs;
    vfs_mount("/", fs);
    print_string("VFS: Registered [");
    print_string(fs->fs_name);
    print_string("]\r\n");
    return 0;
}

int vfs_create(const char* filename) {
    file_system_t* fs = get_fs_for_path(filename);
    if (fs && fs->ops.create) return fs->ops.create(filename);
    return -1;
}

int vfs_read(const char* filename, char* buffer, unsigned int max_len) {
    file_system_t* fs = get_fs_for_path(filename);
    if (fs && fs->ops.read) return fs->ops.read(filename, buffer, max_len);
    return -1;
}

int vfs_write(const char* filename, const char* buffer, unsigned int size) {
    file_system_t* fs = get_fs_for_path(filename);
    if (fs && fs->ops.write) return fs->ops.write(filename, buffer, size);
    return -1;
}

int vfs_remove(const char* filename) {
    file_system_t* fs = get_fs_for_path(filename);
    if (fs && fs->ops.remove) return fs->ops.remove(filename);
    return -1;
}

int vfs_stat(const char* filename) {
    file_system_t* fs = get_fs_for_path(filename);
    if (fs && fs->ops.stat) return fs->ops.stat(filename);
    return -1;
}

int vfs_stat_full(const char* filename, vfs_stat_t* st) {
    file_system_t* fs = get_fs_for_path(filename);
    if (fs && fs->ops.stat_full) return fs->ops.stat_full(filename, st);
    if (fs && fs->ops.stat && st) {
        int sz = fs->ops.stat(filename);
        if (sz >= 0) {
            st->st_size = (uint32_t)sz;
            st->st_mode = 0644;
            st->st_nlink = 1;
            st->st_type = 1;
            st->st_ino = 1;
            return 0;
        }
    }
    return -1;
}

void vfs_list(void) {
    file_system_t* fs = get_fs_for_path("/");
    if (fs && fs->ops.list)
        fs->ops.list();
    else
        print_string("\r\nNo filesystem active.\r\n");
}

int vfs_chdir(const char* path) {
    file_system_t* fs = get_fs_for_path(path);
    if (fs && fs->ops.chdir) return fs->ops.chdir(path);
    return -1;
}

int vfs_mkdir(const char* path) {
    file_system_t* fs = get_fs_for_path(path);
    if (fs && fs->ops.mkdir) return fs->ops.mkdir(path);
    return -1;
}

int vfs_link(const char* oldpath, const char* newpath) {
    file_system_t* fs = get_fs_for_path(oldpath);
    if (fs && fs->ops.link) return fs->ops.link(oldpath, newpath);
    return -1;
}

int vfs_symlink(const char* target, const char* linkpath) {
    file_system_t* fs = get_fs_for_path(linkpath);
    if (fs && fs->ops.symlink) return fs->ops.symlink(target, linkpath);
    return -1;
}

int vfs_readlink(const char* path, char* buf, unsigned int max_len) {
    file_system_t* fs = get_fs_for_path(path);
    if (fs && fs->ops.readlink) return fs->ops.readlink(path, buf, max_len);
    return -1;
}

int vfs_chmod(const char* path, uint16_t mode) {
    file_system_t* fs = get_fs_for_path(path);
    if (fs && fs->ops.chmod) return fs->ops.chmod(path, mode);
    return -1;
}

