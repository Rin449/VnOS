#include "vfs.h"
#include "ata.h"
#include "klib.h"
#include "vga_driver.h"
#include "task.h"

#define MAX_FILES        16
#define SECTORS_PER_FILE  64                          /* 64 × 512 = 32 768 bytes / extent */
#define MAX_FILE_BYTES   (SECTORS_PER_FILE * 512)    /* 32 768 */

#define TABLE_LBA        100                          /* Sector chứa File Table */
#define DATA_BASE_LBA    (TABLE_LBA + 1)             /* Sector đầu tiên của vùng data */

#define TYPE_FILE     1
#define TYPE_DIR      2
#define TYPE_SYMLINK  3

#define DEFAULT_MODE_DIR  0755
#define DEFAULT_MODE_FILE 0644
#define DEFAULT_MODE_EXEC 0755

typedef struct {
    uint8_t      is_used;        /* 1 = đang dùng, 0 = trống */
    uint8_t      type;           /* 1 = file, 2 = directory, 3 = symlink */
    uint16_t     mode;           /* Quyền truy cập (0755, 0644, ...) */
    uint32_t     size;           /* Kích thước thực tế (bytes) */
    uint32_t     start_lba;      /* Sector bắt đầu vùng data chính */
    uint16_t     nlink;          /* Số hard links */
    uint16_t     blocks_count;   /* Số sectors cấp phát */
    uint32_t     extra_lba[2];   /* Extents mở rộng cho file lớn (>32KB) */
    char         reserved[8];    /* Đệm để đủ 32 bytes */
} __attribute__((packed)) DiskInode;

typedef struct {
    char         name[28];       /* Tên dentry (tối đa 27 ký tự + '\0') */
    uint32_t     inode_id;       /* Inode ID */
} __attribute__((packed)) vnfs_dentry_t;

typedef struct {
    char         filename[12];   /* Tên file cũ */
    unsigned int start_lba;
    unsigned int size;
    uint8_t      is_used;
    uint8_t      padding[11];
} __attribute__((packed)) OldFileEntry;

static DiskInode file_table[MAX_FILES];

static int sync_table_to_disk(void) {
    unsigned short sector[256];
    memset(sector, 0, sizeof(sector));
    memcpy(sector, file_table, sizeof(file_table));
    int err = ata_write_sectors(TABLE_LBA, 1, sector);

    if (err != ATA_OK) {
        print_string("VnFS: Loi ghi File Table (ATA err ");
        print_uint(-err);
    }
    return err;
}

static int vnfs_read_inode(uint32_t inode_id, char* buffer, unsigned int max_len) {
    if (inode_id >= MAX_FILES || !file_table[inode_id].is_used) return -1;
    unsigned int size = file_table[inode_id].size;
    if (size == 0 || max_len == 0) {
        if (max_len > 0) buffer[0] = '\0';
        return 0;
    }

    unsigned int to_read = (size < max_len) ? size : max_len;
    unsigned int total_read = 0;

    // Read Extent 0 (start_lba)
    unsigned int ex0_bytes = (to_read < MAX_FILE_BYTES) ? to_read : MAX_FILE_BYTES;
    unsigned int sec0 = (ex0_bytes + 511) / 512;
    if (sec0 > 0) {
        static unsigned char sector_buf[MAX_FILE_BYTES];
        int err = ata_read_sectors(file_table[inode_id].start_lba, sec0, (unsigned short*)sector_buf);
        if (err != ATA_OK) return -1;
        memcpy(buffer, sector_buf, ex0_bytes);
        total_read += ex0_bytes;
    }

    // Read Extent 1 (extra_lba[0]) if file > 32KB
    if (to_read > MAX_FILE_BYTES && file_table[inode_id].extra_lba[0]) {
        unsigned int rem = to_read - MAX_FILE_BYTES;
        unsigned int ex1_bytes = (rem < MAX_FILE_BYTES) ? rem : MAX_FILE_BYTES;
        unsigned int sec1 = (ex1_bytes + 511) / 512;
        static unsigned char sector_buf[MAX_FILE_BYTES];
        int err = ata_read_sectors(file_table[inode_id].extra_lba[0], sec1, (unsigned short*)sector_buf);
        if (err == ATA_OK) {
            memcpy(buffer + total_read, sector_buf, ex1_bytes);
            total_read += ex1_bytes;
        }
    }

    // Read Extent 2 (extra_lba[1]) if file > 64KB
    if (to_read > MAX_FILE_BYTES * 2 && file_table[inode_id].extra_lba[1]) {
        unsigned int rem = to_read - (MAX_FILE_BYTES * 2);
        unsigned int ex2_bytes = (rem < MAX_FILE_BYTES) ? rem : MAX_FILE_BYTES;
        unsigned int sec2 = (ex2_bytes + 511) / 512;
        static unsigned char sector_buf[MAX_FILE_BYTES];
        int err = ata_read_sectors(file_table[inode_id].extra_lba[1], sec2, (unsigned short*)sector_buf);
        if (err == ATA_OK) {
            memcpy(buffer + total_read, sector_buf, ex2_bytes);
            total_read += ex2_bytes;
        }
    }

    return (int)total_read;
}

static int vnfs_write_inode(uint32_t inode_id, const char* buffer, unsigned int size) {
    if (inode_id >= MAX_FILES || !file_table[inode_id].is_used) return -1;

    unsigned int written = 0;

    // Write Extent 0 (up to 32KB)
    unsigned int ex0_bytes = (size < MAX_FILE_BYTES) ? size : MAX_FILE_BYTES;
    unsigned int sec0 = (ex0_bytes + 511) / 512;
    if (sec0 == 0) sec0 = 1;

    static unsigned char sector_buf[MAX_FILE_BYTES];
    memset(sector_buf, 0, sizeof(sector_buf));
    memcpy(sector_buf, buffer, ex0_bytes);

    int err = ata_write_sectors(file_table[inode_id].start_lba, sec0, (unsigned short*)sector_buf);
    if (err != ATA_OK) return -1;
    written += ex0_bytes;

    // Write Extent 1 (if size > 32KB)
    if (size > MAX_FILE_BYTES) {
        if (!file_table[inode_id].extra_lba[0]) {
            file_table[inode_id].extra_lba[0] = DATA_BASE_LBA + (MAX_FILES + inode_id * 2) * SECTORS_PER_FILE;
        }
        unsigned int rem = size - MAX_FILE_BYTES;
        unsigned int ex1_bytes = (rem < MAX_FILE_BYTES) ? rem : MAX_FILE_BYTES;
        unsigned int sec1 = (ex1_bytes + 511) / 512;
        if (sec1 == 0) sec1 = 1;

        memset(sector_buf, 0, sizeof(sector_buf));
        memcpy(sector_buf, buffer + written, ex1_bytes);
        ata_write_sectors(file_table[inode_id].extra_lba[0], sec1, (unsigned short*)sector_buf);
        written += ex1_bytes;
    }

    // Write Extent 2 (if size > 64KB)
    if (size > MAX_FILE_BYTES * 2) {
        if (!file_table[inode_id].extra_lba[1]) {
            file_table[inode_id].extra_lba[1] = DATA_BASE_LBA + (MAX_FILES + inode_id * 2 + 1) * SECTORS_PER_FILE;
        }
        unsigned int rem = size - (MAX_FILE_BYTES * 2);
        unsigned int ex2_bytes = (rem < MAX_FILE_BYTES) ? rem : MAX_FILE_BYTES;
        unsigned int sec2 = (ex2_bytes + 511) / 512;
        if (sec2 == 0) sec2 = 1;

        memset(sector_buf, 0, sizeof(sector_buf));
        memcpy(sector_buf, buffer + written, ex2_bytes);
        ata_write_sectors(file_table[inode_id].extra_lba[1], sec2, (unsigned short*)sector_buf);
        written += ex2_bytes;
    }

    file_table[inode_id].size = size;
    file_table[inode_id].blocks_count = (size + 511) / 512;
    return sync_table_to_disk() == ATA_OK ? 0 : -1;
}

static int vnfs_lookup(uint32_t dir_inode, const char* name, uint32_t* child_inode) {
    if (dir_inode >= MAX_FILES || !file_table[dir_inode].is_used || file_table[dir_inode].type != TYPE_DIR) {
        return -1;
    }
    int size = file_table[dir_inode].size;
    if (size <= 0) return -1;

    vnfs_dentry_t dentries[MAX_FILES];
    memset(dentries, 0, sizeof(dentries));
    int bytes = vnfs_read_inode(dir_inode, (char*)dentries, sizeof(dentries));
    if (bytes < 0) return -1;
    int count = bytes / sizeof(vnfs_dentry_t);

    for (int i = 0; i < count; i++) {
        if (dentries[i].inode_id != 0 && strcmp(dentries[i].name, name) == 0) {
            *child_inode = dentries[i].inode_id;
            return 0;
        }
    }
    return -1;
}

static const char* next_component(const char* path, char* output) {
    while (*path == '/') path++;
    if (*path == '\0') return NULL;
    int i = 0;
    while (*path != '\0' && *path != '/') {
        if (i < 27) {
            output[i++] = *path;
        }
        path++;
    }
    output[i] = '\0';
    return path;
}

void normalize_path(const char* cwd, const char* path, char* out) {
    char temp[512];
    const char* active_cwd = cwd;
    if (active_cwd == NULL || active_cwd[0] == '\0') {
        active_cwd = "/";
    }
    if (path[0] == '/') {
        strcpy(temp, path);
    } else {
        strcpy(temp, active_cwd);
        int len = strlen(temp);
        if (len > 0 && temp[len - 1] != '/') {
            strcat(temp, "/");
        }
        strcat(temp, path);
    }

    char stack[16][32];
    int stack_ptr = 0;
    
    char comp[32];
    int comp_idx = 0;
    int i = 0;
    while (temp[i] != '\0') {
        if (temp[i] == '/') {
            if (comp_idx > 0) {
                comp[comp_idx] = '\0';
                if (strcmp(comp, ".") == 0) {
                } else if (strcmp(comp, "..") == 0) {
                    if (stack_ptr > 0) stack_ptr--;
                } else {
                    if (stack_ptr < 16) {
                        strcpy(stack[stack_ptr++], comp);
                    }
                }
                comp_idx = 0;
            }
        } else {
            if (comp_idx < 31) {
                comp[comp_idx++] = temp[i];
            }
        }
        i++;
    }
    if (comp_idx > 0) {
        comp[comp_idx] = '\0';
        if (strcmp(comp, ".") == 0) {
        } else if (strcmp(comp, "..") == 0) {
            if (stack_ptr > 0) stack_ptr--;
        } else {
            if (stack_ptr < 16) {
                strcpy(stack[stack_ptr++], comp);
            }
        }
    }

    out[0] = '/';
    out[1] = '\0';
    for (int j = 0; j < stack_ptr; j++) {
        strcat(out, stack[j]);
        if (j < stack_ptr - 1) {
            strcat(out, "/");
        }
    }
}

static int vnfs_resolve_absolute_depth(const char* path, uint32_t* out_inode, int depth) {
    if (depth > 8) return -1; // Symlink loop protection
    uint32_t curr_inode = 0; // Start at root
    char comp[28];
    const char* p = path;

    while ((p = next_component(p, comp)) != NULL) {
        uint32_t next;
        if (vnfs_lookup(curr_inode, comp, &next) != 0) {
            return -1;
        }
        if (file_table[next].type == TYPE_SYMLINK) {
            char target[256];
            char target_buf[512] = {0};
            ata_read_sectors(file_table[next].start_lba, 1, (unsigned short*)target_buf);
            strncpy(target, target_buf, 255);
            target[255] = '\0';

            char next_resolved[256];
            normalize_path(current_task ? current_task->cwd : "/", target, next_resolved);
            if (p != NULL && *p != '\0') {
                strcat(next_resolved, p);
            }
            return vnfs_resolve_absolute_depth(next_resolved, out_inode, depth + 1);
        }
        curr_inode = next;
    }

    *out_inode = curr_inode;
    return 0;
}

static int vnfs_resolve_absolute(const char* path, uint32_t* out_inode) {
    return vnfs_resolve_absolute_depth(path, out_inode, 0);
}

static int vnfs_resolve(const char* path, uint32_t* out_inode) {
    if (path == NULL) return -1;

    char resolved_path[256];
    
    // 1. If path is absolute
    if (path[0] == '/') {
        normalize_path("", path, resolved_path);
        if (vnfs_resolve_absolute(resolved_path, out_inode) == 0) {
            return 0;
        }
        return -1;
    }

    // 2. If path is relative, resolve relative to current_task->cwd
    normalize_path(current_task ? current_task->cwd : "/", path, resolved_path);
    if (vnfs_resolve_absolute(resolved_path, out_inode) == 0) {
        return 0;
    }

    // 3. Fallback to /bin/ if not found in CWD
    char bin_path[256];
    strcpy(bin_path, "/bin/");
    strcat(bin_path, path);
    char resolved_bin_path[256];
    normalize_path("", bin_path, resolved_bin_path);
    if (vnfs_resolve_absolute(resolved_bin_path, out_inode) == 0) {
        return 0;
    }

    return -1;
}

static int parse_parent_child(const char* path, char* parent_path, char* child_name) {
    int len = strlen(path);
    if (len == 0) return -1;

    int last_slash = -1;
    for (int i = len - 1; i >= 0; i--) {
        if (path[i] == '/') {
            last_slash = i;
            break;
        }
    }

    if (last_slash == -1) {
        strcpy(parent_path, "/");
        strncpy(child_name, path, 27);
        child_name[27] = '\0';
    } else if (last_slash == 0) {
        strcpy(parent_path, "/");
        strncpy(child_name, path + 1, 27);
        child_name[27] = '\0';
    } else {
        strncpy(parent_path, path, last_slash);
        parent_path[last_slash] = '\0';
        strncpy(child_name, path + last_slash + 1, 27);
        child_name[27] = '\0';
    }
    return 0;
}

static int vnfs_create_entry(const char* path, int type) {
    char parent_path[256];
    char child_name[28];
    if (parse_parent_child(path, parent_path, child_name) != 0) return -1;

    uint32_t parent_inode = 0;
    if (vnfs_resolve(parent_path, &parent_inode) != 0) {
        return -1; // Parent directory not found
    }

    uint32_t existing;
    if (vnfs_lookup(parent_inode, child_name, &existing) == 0) {
        return -2; // Entry already exists
    }

    int child_slot = -1;
    for (int i = 1; i < MAX_FILES; i++) {
        if (!file_table[i].is_used) {
            child_slot = i;
            break;
        }
    }
    if (child_slot == -1) return -1; // Inode table full

    file_table[child_slot].is_used = 1;
    file_table[child_slot].type = type;
    file_table[child_slot].mode = (type == TYPE_DIR) ? DEFAULT_MODE_DIR : DEFAULT_MODE_FILE;
    file_table[child_slot].size = 0;
    file_table[child_slot].start_lba = DATA_BASE_LBA + child_slot * SECTORS_PER_FILE;
    file_table[child_slot].nlink = (type == TYPE_DIR) ? 2 : 1;
    file_table[child_slot].blocks_count = SECTORS_PER_FILE;
    file_table[child_slot].extra_lba[0] = 0;
    file_table[child_slot].extra_lba[1] = 0;

    // Clear child's data sectors
    unsigned short zero[256] = {0};
    for (int s = 0; s < SECTORS_PER_FILE; s++) {
        ata_write_sectors(file_table[child_slot].start_lba + s, 1, zero);
    }

    vnfs_dentry_t dentries[MAX_FILES];
    memset(dentries, 0, sizeof(dentries));
    int parent_size = file_table[parent_inode].size;
    int count = parent_size / sizeof(vnfs_dentry_t);

    if (parent_size > 0) {
        vnfs_read_inode(parent_inode, (char*)dentries, sizeof(dentries));
    }

    if (count >= MAX_FILES) {
        file_table[child_slot].is_used = 0;
        return -1;
    }
    strncpy(dentries[count].name, child_name, 27);
    dentries[count].name[27] = '\0';
    dentries[count].inode_id = child_slot;

    int err = vnfs_write_inode(parent_inode, (const char*)dentries, (count + 1) * sizeof(vnfs_dentry_t));
    if (err != 0) {
        file_table[child_slot].is_used = 0;
        return -1;
    }

    return sync_table_to_disk() == ATA_OK ? 0 : -1;
}

static int vnfs_create(const char* path) {
    char abs_path[256];
    normalize_path(current_task ? current_task->cwd : "/", path, abs_path);
    return vnfs_create_entry(abs_path, TYPE_FILE);
}

static int vnfs_write(const char* path, const char* buffer, unsigned int size) {
    uint32_t inode_id;
    if (vnfs_resolve(path, &inode_id) != 0) return -1;
    return vnfs_write_inode(inode_id, buffer, size);
}

static int vnfs_read(const char* path, char* buffer, unsigned int max_len) {
    uint32_t inode_id;
    if (vnfs_resolve(path, &inode_id) != 0) return -1;
    return vnfs_read_inode(inode_id, buffer, max_len);
}

static int vnfs_delete(const char* path) {
    char abs_path[256];
    normalize_path(current_task ? current_task->cwd : "/", path, abs_path);

    char parent_path[256];
    char child_name[28];
    if (parse_parent_child(abs_path, parent_path, child_name) != 0) return -1;

    uint32_t parent_inode = 0;
    if (vnfs_resolve(parent_path, &parent_inode) != 0) return -1;

    uint32_t child_inode = 0;
    if (vnfs_lookup(parent_inode, child_name, &child_inode) != 0) return -1;

    if (file_table[child_inode].type == TYPE_DIR) {
        vnfs_dentry_t dentries[MAX_FILES];
        int size = file_table[child_inode].size;
        if (size > 0) {
            vnfs_read_inode(child_inode, (char*)dentries, sizeof(dentries));
            int count = size / sizeof(vnfs_dentry_t);
            for (int i = 0; i < count; i++) {
                if (dentries[i].inode_id != 0) return -1; // Directory not empty
            }
        }
    }

    // Decrement hardlink count
    if (file_table[child_inode].nlink > 0) {
        file_table[child_inode].nlink--;
    }

    // Only deallocate if link count reached 0
    if (file_table[child_inode].nlink == 0) {
        unsigned short zero[256] = {0};
        for (int s = 0; s < SECTORS_PER_FILE; s++) {
            ata_write_sectors(file_table[child_inode].start_lba + s, 1, zero);
        }
        if (file_table[child_inode].extra_lba[0]) {
            for (int s = 0; s < SECTORS_PER_FILE; s++) {
                ata_write_sectors(file_table[child_inode].extra_lba[0] + s, 1, zero);
            }
        }
        if (file_table[child_inode].extra_lba[1]) {
            for (int s = 0; s < SECTORS_PER_FILE; s++) {
                ata_write_sectors(file_table[child_inode].extra_lba[1] + s, 1, zero);
            }
        }

        file_table[child_inode].is_used = 0;
        file_table[child_inode].type = 0;
        file_table[child_inode].size = 0;
        file_table[child_inode].extra_lba[0] = 0;
        file_table[child_inode].extra_lba[1] = 0;
    }

    // Remove dentry from parent
    vnfs_dentry_t dentries[MAX_FILES];
    memset(dentries, 0, sizeof(dentries));
    int parent_size = file_table[parent_inode].size;
    int count = parent_size / sizeof(vnfs_dentry_t);
    vnfs_read_inode(parent_inode, (char*)dentries, sizeof(dentries));

    int found = 0;
    for (int i = 0; i < count; i++) {
        if (dentries[i].inode_id == child_inode) {
            for (int j = i; j < count - 1; j++) {
                dentries[j] = dentries[j + 1];
            }
            memset(&dentries[count - 1], 0, sizeof(vnfs_dentry_t));
            found = 1;
            break;
        }
    }

    if (found) {
        vnfs_write_inode(parent_inode, (const char*)dentries, (count - 1) * sizeof(vnfs_dentry_t));
    }
    return sync_table_to_disk() == ATA_OK ? 0 : -1;
}

static int vnfs_stat(const char* path) {
    uint32_t inode_id;
    if (vnfs_resolve(path, &inode_id) != 0) return -1;
    return (int)file_table[inode_id].size;
}

static int vnfs_stat_full(const char* path, vfs_stat_t* st) {
    if (!st) return -1;
    uint32_t inode_id;
    if (vnfs_resolve(path, &inode_id) != 0) return -1;
    st->st_ino = inode_id;
    st->st_mode = file_table[inode_id].mode ? file_table[inode_id].mode : 0644;
    st->st_nlink = file_table[inode_id].nlink ? file_table[inode_id].nlink : 1;
    st->st_size = file_table[inode_id].size;
    st->st_type = file_table[inode_id].type;
    return 0;
}

static int vnfs_link(const char* oldpath, const char* newpath) {
    uint32_t old_inode;
    if (vnfs_resolve(oldpath, &old_inode) != 0) return -1;
    if (file_table[old_inode].type == TYPE_DIR) return -1; // Cannot hardlink directories

    char parent_path[256];
    char child_name[28];
    if (parse_parent_child(newpath, parent_path, child_name) != 0) return -1;

    uint32_t parent_inode = 0;
    if (vnfs_resolve(parent_path, &parent_inode) != 0) return -1;

    uint32_t existing;
    if (vnfs_lookup(parent_inode, child_name, &existing) == 0) return -2; // Exists

    vnfs_dentry_t dentries[MAX_FILES];
    memset(dentries, 0, sizeof(dentries));
    int parent_size = file_table[parent_inode].size;
    int count = parent_size / sizeof(vnfs_dentry_t);
    if (parent_size > 0) {
        vnfs_read_inode(parent_inode, (char*)dentries, sizeof(dentries));
    }
    if (count >= MAX_FILES) return -1;

    strncpy(dentries[count].name, child_name, 27);
    dentries[count].name[27] = '\0';
    dentries[count].inode_id = old_inode;

    int err = vnfs_write_inode(parent_inode, (const char*)dentries, (count + 1) * sizeof(vnfs_dentry_t));
    if (err != 0) return -1;

    file_table[old_inode].nlink++;
    return sync_table_to_disk() == ATA_OK ? 0 : -1;
}

static int vnfs_symlink(const char* target, const char* linkpath) {
    if (!target || !linkpath) return -1;
    int target_len = strlen(target);
    if (target_len == 0 || target_len > 255) return -1;

    char parent_path[256];
    char child_name[28];
    if (parse_parent_child(linkpath, parent_path, child_name) != 0) return -1;

    uint32_t parent_inode = 0;
    if (vnfs_resolve(parent_path, &parent_inode) != 0) return -1;

    uint32_t existing;
    if (vnfs_lookup(parent_inode, child_name, &existing) == 0) return -2; // Exists

    int child_slot = -1;
    for (int i = 1; i < MAX_FILES; i++) {
        if (!file_table[i].is_used) {
            child_slot = i;
            break;
        }
    }
    if (child_slot == -1) return -1;

    file_table[child_slot].is_used = 1;
    file_table[child_slot].type = TYPE_SYMLINK;
    file_table[child_slot].mode = 0777;
    file_table[child_slot].size = target_len;
    file_table[child_slot].start_lba = DATA_BASE_LBA + child_slot * SECTORS_PER_FILE;
    file_table[child_slot].nlink = 1;
    file_table[child_slot].blocks_count = SECTORS_PER_FILE;
    file_table[child_slot].extra_lba[0] = 0;
    file_table[child_slot].extra_lba[1] = 0;

    // Write target path string into symlink's data sector
    char target_buf[512] = {0};
    strcpy(target_buf, target);
    ata_write_sectors(file_table[child_slot].start_lba, 1, (unsigned short*)target_buf);

    vnfs_dentry_t dentries[MAX_FILES];
    memset(dentries, 0, sizeof(dentries));
    int parent_size = file_table[parent_inode].size;
    int count = parent_size / sizeof(vnfs_dentry_t);
    if (parent_size > 0) {
        vnfs_read_inode(parent_inode, (char*)dentries, sizeof(dentries));
    }
    if (count >= MAX_FILES) {
        file_table[child_slot].is_used = 0;
        return -1;
    }

    strncpy(dentries[count].name, child_name, 27);
    dentries[count].name[27] = '\0';
    dentries[count].inode_id = child_slot;

    int err = vnfs_write_inode(parent_inode, (const char*)dentries, (count + 1) * sizeof(vnfs_dentry_t));
    if (err != 0) {
        file_table[child_slot].is_used = 0;
        return -1;
    }

    return sync_table_to_disk() == ATA_OK ? 0 : -1;
}

static int vnfs_readlink(const char* path, char* buf, unsigned int max_len) {
    if (!path || !buf || max_len == 0) return -1;
    uint32_t inode_id;
    if (vnfs_resolve(path, &inode_id) != 0) return -1;
    if (file_table[inode_id].type != TYPE_SYMLINK) return -1;

    char target_buf[512] = {0};
    int err = ata_read_sectors(file_table[inode_id].start_lba, 1, (unsigned short*)target_buf);
    if (err != ATA_OK) return -1;

    strncpy(buf, target_buf, max_len - 1);
    buf[max_len - 1] = '\0';
    return strlen(buf);
}

static int vnfs_chmod(const char* path, uint16_t mode) {
    uint32_t inode_id;
    if (vnfs_resolve(path, &inode_id) != 0) return -1;
    file_table[inode_id].mode = mode;
    return sync_table_to_disk() == ATA_OK ? 0 : -1;
}

static int vnfs_chdir(const char* path) {
    uint32_t inode_id;
    if (vnfs_resolve(path, &inode_id) == 0) {
        if (file_table[inode_id].type == TYPE_DIR) {
            return 0; // Valid directory
        }
    }
    return -1;
}

static int vnfs_create_dir(const char* path) {
    char abs_path[256];
    normalize_path(current_task ? current_task->cwd : "/", path, abs_path);
    return vnfs_create_entry(abs_path, TYPE_DIR);
}

static void format_mode_str(uint8_t type, uint16_t mode, char* str) {
    str[0] = (type == TYPE_DIR) ? 'd' : ((type == TYPE_SYMLINK) ? 'l' : '-');
    str[1] = (mode & 0400) ? 'r' : '-';
    str[2] = (mode & 0200) ? 'w' : '-';
    str[3] = (mode & 0100) ? 'x' : '-';
    str[4] = (mode & 0040) ? 'r' : '-';
    str[5] = (mode & 0020) ? 'w' : '-';
    str[6] = (mode & 0010) ? 'x' : '-';
    str[7] = (mode & 0004) ? 'r' : '-';
    str[8] = (mode & 0002) ? 'w' : '-';
    str[9] = (mode & 0001) ? 'x' : '-';
    str[10] = '\0';
}

static void vnfs_print_tree(uint32_t inode_id, int indent) {
    if (inode_id >= MAX_FILES || !file_table[inode_id].is_used) return;

    if (file_table[inode_id].type == TYPE_DIR) {
        vnfs_dentry_t dentries[MAX_FILES];
        int size = file_table[inode_id].size;
        if (size <= 0) return;

        vnfs_read_inode(inode_id, (char*)dentries, sizeof(dentries));
        int count = size / sizeof(vnfs_dentry_t);

        for (int i = 0; i < count; i++) {
            if (dentries[i].inode_id != 0) {
                uint32_t cid = dentries[i].inode_id;
                char mode_str[12];
                format_mode_str(file_table[cid].type, file_table[cid].mode, mode_str);

                for (int s = 0; s < indent; s++) print_string("  ");
                print_string(mode_str);
                print_string(" ");
                print_uint(file_table[cid].nlink ? file_table[cid].nlink : 1);
                print_string(" ");
                print_string(dentries[i].name);

                if (file_table[cid].type == TYPE_DIR) {
                    print_string("/ (dir)\r\n");
                    vnfs_print_tree(cid, indent + 1);
                } else if (file_table[cid].type == TYPE_SYMLINK) {
                    char target[256] = {0};
                    vnfs_readlink(dentries[i].name, target, sizeof(target));
                    print_string(" -> ");
                    print_string(target);
                    print_string("\r\n");
                } else {
                    print_string(" (");
                    print_uint(file_table[cid].size);
                    print_string(" bytes)\r\n");
                }
            }
        }
    }
}

static void vnfs_list(void) {
    print_string("\r\n[VnFS] Directory Tree:\r\n");
    print_string("drwxr-xr-x 2 / (root)\r\n");
    vnfs_print_tree(0, 1);
}

static file_system_t vnos_native_fs = {
    .fs_name = "VnFS_ATA",
    .ops = {
        .create    = vnfs_create,
        .read      = vnfs_read,
        .write     = vnfs_write,
        .remove    = vnfs_delete,
        .stat      = vnfs_stat,
        .stat_full = vnfs_stat_full,
        .list      = vnfs_list,
        .chdir     = vnfs_chdir,
        .mkdir     = vnfs_create_dir,
        .link      = vnfs_link,
        .symlink   = vnfs_symlink,
        .readlink  = vnfs_readlink,
        .chmod     = vnfs_chmod
    }
};

void init_vnos_fs(void) {
    int err = ata_read_sectors(TABLE_LBA, 1, (unsigned short*)file_table);
    int needs_upgrade = 0;

    if (err != ATA_OK) {
        print_string("VnFS: Khong doc duoc File Table (ATA err). Khoi tao moi.\r\n");
        needs_upgrade = 1;
    } else {
        DiskInode* root_inode = (DiskInode*)&file_table[0];
        if (!root_inode->is_used || root_inode->type != TYPE_DIR) {
            needs_upgrade = 1;
        }
    }

    if (needs_upgrade) {
        print_string("VnFS: Formatting disk and installing directory structures...\r\n");
        
        OldFileEntry old_entries[MAX_FILES];
        int old_count = 0;
        if (err == ATA_OK) {
            memcpy(old_entries, file_table, sizeof(old_entries));
            for (int i = 0; i < MAX_FILES; i++) {
                if (old_entries[i].is_used && old_entries[i].filename[0] != '\0') {
                    old_count++;
                }
            }
        }

        memset(file_table, 0, sizeof(file_table));
        
        file_table[0].is_used = 1;
        file_table[0].type = TYPE_DIR;
        file_table[0].mode = DEFAULT_MODE_DIR;
        file_table[0].size = 0;
        file_table[0].start_lba = DATA_BASE_LBA;
        file_table[0].nlink = 2;
        file_table[0].blocks_count = SECTORS_PER_FILE;

        unsigned short zero[256] = {0};
        ata_write_sectors(DATA_BASE_LBA, 1, zero);
        
        sync_table_to_disk();

        vnfs_create_entry("/bin", TYPE_DIR);
        vnfs_create_entry("/home", TYPE_DIR);

        if (old_count > 0) {
            print_string("VnFS: Migrating old flat files into /bin...\r\n");
            for (int i = 0; i < MAX_FILES; i++) {
                if (old_entries[i].is_used && old_entries[i].filename[0] != '\0') {
                    int new_slot = -1;
                    for (int j = 1; j < MAX_FILES; j++) {
                        if (!file_table[j].is_used) {
                            new_slot = j;
                            break;
                        }
                    }
                    if (new_slot != -1) {
                        file_table[new_slot].is_used = 1;
                        file_table[new_slot].type = TYPE_FILE;
                        file_table[new_slot].mode = DEFAULT_MODE_FILE;
                        file_table[new_slot].size = old_entries[i].size;
                        file_table[new_slot].start_lba = old_entries[i].start_lba;
                        file_table[new_slot].nlink = 1;
                        file_table[new_slot].blocks_count = SECTORS_PER_FILE;
                        
                        vnfs_dentry_t dentries[MAX_FILES];
                        memset(dentries, 0, sizeof(dentries));
                        int bin_size = file_table[1].size;
                        int count = bin_size / sizeof(vnfs_dentry_t);
                        if (bin_size > 0) {
                            vnfs_read_inode(1, (char*)dentries, sizeof(dentries));
                        }
                        strncpy(dentries[count].name, old_entries[i].filename, 27);
                        dentries[count].inode_id = new_slot;
                        vnfs_write_inode(1, (const char*)dentries, (count + 1) * sizeof(vnfs_dentry_t));
                    }
                }
            }
            sync_table_to_disk();
        }
    }

    vfs_register(&vnos_native_fs);
}