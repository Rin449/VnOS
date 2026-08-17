#!/bin/bash
echo "=== Building VnOS 32-bit OS ==="
rm -f *.bin *.o os.img

nasm -f bin ../src/boot.s -o boot.bin
nasm -f elf32 ../src/kernel_entry.s -o kernel_entry.o
gcc -m32 -mpreferred-stack-boundary=2 -g -fno-pie -ffreestanding -fno-stack-protector -c ../src/kernel.c -o kernel.o
gcc -m32 -mpreferred-stack-boundary=2 -g -fno-pie -ffreestanding -fno-stack-protector -c ../src/vga_driver.c -o vga_driver.o
gcc -m32 -mpreferred-stack-boundary=2 -g -fno-pie -ffreestanding -fno-stack-protector -c ../src/interrupt.c -o interrupt.o
gcc -m32 -mpreferred-stack-boundary=2 -g -fno-pie -ffreestanding -fno-stack-protector -c ../src/ata.c -o ata.o
gcc -m32 -mpreferred-stack-boundary=2 -g -fno-pie -ffreestanding -fno-stack-protector -c ../src/vfs.c -o vfs.o
gcc -m32 -mpreferred-stack-boundary=2 -g -fno-pie -ffreestanding -fno-stack-protector -c ../src/vnos_fs.c -o vnos_fs.o
gcc -m32 -mpreferred-stack-boundary=2 -g -fno-pie -ffreestanding -fno-stack-protector -c ../src/klib.c -o klib.o
gcc -m32 -mpreferred-stack-boundary=2 -g -fno-pie -ffreestanding -fno-stack-protector -c ../src/kheap.c -o kheap.o
gcc -m32 -mpreferred-stack-boundary=2 -g -fno-pie -ffreestanding -fno-stack-protector -c ../src/gdt.c -o gdt.o
gcc -m32 -mpreferred-stack-boundary=2 -g -fno-pie -ffreestanding -fno-stack-protector -c ../src/syscall.c -o syscall.o
gcc -m32 -mpreferred-stack-boundary=2 -g -fno-pie -ffreestanding -fno-stack-protector -c ../src/task.c -o task.o
gcc -m32 -mpreferred-stack-boundary=2 -g -fno-pie -ffreestanding -fno-stack-protector -c ../src/elf_loader.c -o elf_loader.o
gcc -m32 -mpreferred-stack-boundary=2 -g -fno-pie -ffreestanding -fno-stack-protector -c ../src/pmm.c -o pmm.o
gcc -m32 -mpreferred-stack-boundary=2 -g -fno-pie -ffreestanding -fno-stack-protector -c ../src/paging.c -o paging.o
gcc -m32 -mpreferred-stack-boundary=2 -g -fno-pie -ffreestanding -fno-stack-protector -c ../src/pci.c -o pci.o
gcc -m32 -mpreferred-stack-boundary=2 -g -fno-pie -ffreestanding -fno-stack-protector -c ../src/rtl8139.c -o rtl8139.o
gcc -m32 -mpreferred-stack-boundary=2 -g -fno-pie -ffreestanding -fno-stack-protector -c ../src/net.c -o net.o
gcc -m32 -mpreferred-stack-boundary=2 -g -fno-pie -ffreestanding -fno-stack-protector -c ../src/arp.c -o arp.o
gcc -m32 -mpreferred-stack-boundary=2 -g -fno-pie -ffreestanding -fno-stack-protector -c ../src/ip.c -o ip.o
gcc -m32 -mpreferred-stack-boundary=2 -g -fno-pie -ffreestanding -fno-stack-protector -c ../src/icmp.c -o icmp.o
gcc -m32 -mpreferred-stack-boundary=2 -g -fno-pie -ffreestanding -fno-stack-protector -c ../src/udp.c -o udp.o

ld -m elf_i386 -T linker.ld --no-warn-rwx-segments -o kernel.elf \
    kernel_entry.o kernel.o vga_driver.o interrupt.o ata.o vfs.o vnos_fs.o klib.o kheap.o gdt.o syscall.o task.o elf_loader.o pmm.o paging.o pci.o rtl8139.o net.o arp.o ip.o icmp.o udp.o

objcopy -O binary kernel.elf kernel.bin

KERNEL_SIZE=$(wc -c < kernel.bin)
KERNEL_SECTORS=$(( (KERNEL_SIZE + 511) / 512 ))
echo "Kernel size: ${KERNEL_SIZE} bytes = ${KERNEL_SECTORS} sectors"

if [ "$KERNEL_SECTORS" -gt 180 ]; then
    echo "CẢNH BÁO: Kernel quá lớn! Tăng số sector trong boot.s (hiện tại: 180)"
fi

cat boot.bin kernel.bin > os.img
truncate -s 2M os.img

echo "=== Building User Space Programs ==="
gcc -m32 -ffreestanding -fno-stack-protector -ffunction-sections -fdata-sections -c ../src/syscall.c -o syscall_user.o
gcc -m32 -ffreestanding -fno-stack-protector -ffunction-sections -fdata-sections -c ../src/libc.c -o libc_user.o
gcc -m32 -ffreestanding -fno-stack-protector -ffunction-sections -fdata-sections -c ../test/user_hello.c -o user-hello.o
gcc -m32 -ffreestanding -fno-stack-protector -ffunction-sections -fdata-sections -c ../test/user_test.c -o user-test.o

ld -m elf_i386 -n -e main --gc-sections user-hello.o syscall_user.o libc_user.o -o user-hello.elf
ld -m elf_i386 -n -e main --gc-sections user-test.o syscall_user.o libc_user.o -o user-test.elf
strip user-hello.elf
strip user-test.elf

echo "=== Injecting User Space Programs into Disk Image ==="
python3 inject_files.py os.img user-hello.elf user-test.elf

echo "Build thành công! os.img sẵn sàng."