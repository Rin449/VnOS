import struct
import sys
import os

TABLE_LBA = 100
SECTOR_SIZE = 512
DATA_BASE_LBA = TABLE_LBA + 1
SECTORS_PER_FILE = 64
MAX_FILES = 16

TYPE_FILE = 1
TYPE_DIR = 2
TYPE_SYMLINK = 3

def pack_inode(is_used, type_val, size, start_lba, mode=0o755, nlink=1):
    return struct.pack('<BBHIIHH8s8s', is_used, type_val, mode, size, start_lba, nlink, 64, b'\x00'*8, b'\x00'*8)

def pack_dentry(name, inode_id):
    name_bytes = name.encode('ascii')[:27]
    name_bytes = name_bytes + b'\x00' * (28 - len(name_bytes))
    return struct.pack('<28sI', name_bytes, inode_id)

def main():
    if len(sys.argv) < 4:
        print("Usage: python3 inject_files.py <os.img> <user_hello.elf> <user_test.elf>")
        sys.exit(1)
        
    img_path = sys.argv[1]
    hello_path = sys.argv[2]
    test_path = sys.argv[3]
    
    with open(hello_path, 'rb') as f:
        hello_data = f.read()
    with open(test_path, 'rb') as f:
        test_data = f.read()
        
    if len(hello_data) > SECTORS_PER_FILE * SECTOR_SIZE:
        print(f"Warning: user_hello.elf is too large ({len(hello_data)} bytes)")
    if len(test_data) > SECTORS_PER_FILE * SECTOR_SIZE:
        print(f"Warning: user_test.elf is too large ({len(test_data)} bytes)")

    # Construct inodes
    inodes = [b'\x00' * 32] * MAX_FILES
    
    inodes[0] = pack_inode(1, TYPE_DIR, 64, DATA_BASE_LBA, mode=0o755, nlink=2)
    
    inodes[1] = pack_inode(1, TYPE_DIR, 64, DATA_BASE_LBA + 1 * SECTORS_PER_FILE, mode=0o755, nlink=2)
    
    inodes[2] = pack_inode(1, TYPE_DIR, 0, DATA_BASE_LBA + 2 * SECTORS_PER_FILE, mode=0o755, nlink=2)
    
    inodes[3] = pack_inode(1, TYPE_FILE, len(hello_data), DATA_BASE_LBA + 3 * SECTORS_PER_FILE, mode=0o755, nlink=1)
    
    inodes[4] = pack_inode(1, TYPE_FILE, len(test_data), DATA_BASE_LBA + 4 * SECTORS_PER_FILE, mode=0o755, nlink=1)
    
    root_data = pack_dentry("bin", 1) + pack_dentry("home", 2)
    # Pad to sector size
    root_data += b'\x00' * (SECTOR_SIZE - len(root_data))
    
    bin_data = pack_dentry("user_hello.elf", 3) + pack_dentry("user_test.elf", 4)
    bin_data += b'\x00' * (SECTOR_SIZE - len(bin_data))
    
    # Open image and write
    with open(img_path, 'r+b') as f:
        f.seek(TABLE_LBA * SECTOR_SIZE)
        f.write(b''.join(inodes))
        
        f.seek(DATA_BASE_LBA * SECTOR_SIZE)
        f.write(root_data)
        
        f.seek((DATA_BASE_LBA + 1 * SECTORS_PER_FILE) * SECTOR_SIZE)
        f.write(bin_data)
        
        f.seek((DATA_BASE_LBA + 2 * SECTORS_PER_FILE) * SECTOR_SIZE)
        f.write(b'\x00' * SECTOR_SIZE)
        
        f.seek((DATA_BASE_LBA + 3 * SECTORS_PER_FILE) * SECTOR_SIZE)
        f.write(hello_data)
        hello_padding = (SECTORS_PER_FILE * SECTOR_SIZE) - len(hello_data)
        if hello_padding > 0:
            f.write(b'\x00' * hello_padding)
            
        f.seek((DATA_BASE_LBA + 4 * SECTORS_PER_FILE) * SECTOR_SIZE)
        f.write(test_data)
        test_padding = (SECTORS_PER_FILE * SECTOR_SIZE) - len(test_data)
        if test_padding > 0:
            f.write(b'\x00' * test_padding)
            
    print("Disk image populated with VNFS directory structure and user binaries successfully.")

if __name__ == '__main__':
    main()
