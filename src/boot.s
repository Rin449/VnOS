[org 0x7C00]
[bits 16]

start:
    cli
    cld

    mov [boot_drive], dl
    xor ax, ax
    mov ds, ax
    mov es, ax
    mov ss, ax
    mov sp, 0x7BFF
    mov si, msg
    call print_string

    xor ah, ah
    mov dl, [boot_drive]
    int 0x13
    jc disk_error

    mov si, dap1
    mov ah, 0x42
    mov dl, [boot_drive]
    int 0x13
    jnc .read_part2

    mov ah, 0x02
    mov al, 120
    mov ch, 0
    mov cl, 2
    mov dh, 0
    mov dl, [boot_drive]
    mov bx, 0x9000
    int 0x13
    jc disk_error
    jmp .enable_a20

.read_part2:
    mov si, dap2
    mov ah, 0x42
    mov dl, [boot_drive]
    int 0x13
    jc disk_error

.enable_a20:
    in al, 0x92
    or al, 00000010b
    out 0x92, al
    lgdt [gdt_descriptor]
    mov eax, cr0
    or eax, 1
    mov cr0, eax

    jmp 0x08:pm_entry

disk_error:
    mov si, err
    call print_string
    jmp $

print_string:
.loop:
    lodsb
    test al, al
    jz .done
    mov ah, 0x0E
    int 0x10
    jmp .loop
.done:
    ret

boot_drive db 0
msg db "Loading VnOS kernel...", 13, 10, 0
err db "Disk read error!", 13, 10, 0

dap1:
    db 0x10
    db 0x00
    dw 120
    dw 0x9000
    dw 0x0000
    dq 1

dap2:
    db 0x10
    db 0x00
    dw 60
    dw 0x8000
    dw 0x1000
    dq 121

gdt_start:
    dq 0x0000000000000000

gdt_code:
    dw 0xFFFF
    dw 0x0000
    db 0x00
    db 10011010b
    db 11001111b
    db 0x00

gdt_data:
    dw 0xFFFF
    dw 0x0000
    db 0x00
    db 10010010b
    db 11001111b
    db 0x00

gdt_end:

gdt_descriptor:
    dw gdt_end - gdt_start - 1
    dd gdt_start

[bits 32]

pm_entry:
    mov ax, 0x10
    mov ds, ax
    mov es, ax
    mov fs, ax
    mov gs, ax
    mov ss, ax

    mov esp, 0x80000
    mov ebp, esp

    cli

    jmp 0x9000

times 510-($-$$) db 0
dw 0xAA55