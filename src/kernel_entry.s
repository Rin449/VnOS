[bits 32]
global _start
global irq0_handler_asm
global irq1_handler_asm
global isr0_handler_asm
global isr6_handler_asm
global isr13_handler_asm
global isr14_handler_asm
global syscall_handler_asm      
global idt_load
global gdt_flush                
global tss_flush                
global switch_to_user_mode      
global switch_to
global fork_child_restore

extern exception_handler_c
extern kernel_main
extern irq0_handler_c
extern irq1_handler_c
extern syscall_handler_c       
extern user_mode_entry 
extern set_tss_stack 

_start:
    call kernel_main
    jmp $

idt_load:
    mov eax, [esp + 4]
    lidt [eax]
    sti
    ret

gdt_flush:
    mov eax, [esp + 4]
    lgdt [eax]                  
    mov ax, 0x10                
    mov ds, ax
    mov es, ax
    mov fs, ax
    mov gs, ax
    mov ss, ax
    jmp 0x08:.flush_cs          
.flush_cs:
    ret

tss_flush:
    mov ax, 0x2B                
    ltr ax                      
    ret

syscall_handler_asm:
    push 0
    push 128
    pusha

    mov ax, 0x10
    mov ds, ax
    mov es, ax
    mov fs, ax
    mov gs, ax

    sti
    push esp
    call syscall_handler_c
    add esp, 4
    cli                     ; Tat ngat khi chuan bi restore + iretd

    mov ax, 0x23
    mov ds, ax
    mov es, ax
    mov fs, ax
    mov gs, ax

    popa
    add esp, 8
    iretd                  

switch_to_user_mode:
    cli
    mov ebx, [esp + 4]      ; ebx = user_stack
    mov ecx, [esp + 8]      ; ecx = entry_point

    mov ax, 0x23
    mov ds, ax
    mov es, ax
    mov fs, ax
    mov gs, ax

    push 0x23
    push ebx

    pushf
    pop eax
    or eax, 0x200           ; Enable interrupts
    push eax

    push 0x1B
    push ecx                ; Jump to entry_point
    iretd

switch_to:
    push ebp
    push ebx
    push esi
    push edi

    mov eax, [esp + 20]     ; eax = prev PCB
    mov edx, [esp + 24]     ; edx = next PCB

    mov [eax + 4], esp

    mov esp, [edx + 4]

    ; Switch page directory
    mov ecx, [edx + 68]     ; ecx = next->cr3
    mov cr3, ecx

    mov ecx, [edx + 12]     ; ecx = next->kstack_top
    push ecx
    call set_tss_stack
    add esp, 4

    ; Restore callee-saved registers
    pop edi
    pop esi
    pop ebx
    pop ebp
    ret

fork_child_restore:
    cli
    mov ax, 0x23
    mov ds, ax
    mov es, ax
    mov fs, ax
    mov gs, ax

    popa
    add esp, 8
    iretd

isr0_handler_asm:
    push 0
    push 0
    jmp exception_common

isr6_handler_asm:
    push 0
    push 6
    jmp exception_common

isr13_handler_asm:
    push 13 
    jmp exception_common

isr14_handler_asm:
    push 14
    jmp exception_common

exception_common:
    pusha
    mov ax, 0x10
    mov ds, ax
    mov es, ax
    
    push esp
    call exception_handler_c
    add esp, 4
    
    popa
    add esp, 8
    iretd

irq0_handler_asm:
    pusha
    push ds
    push es
    push fs
    push gs

    mov ax, 0x10        ; Kernel Data Segment
    mov ds, ax
    mov es, ax

    call irq0_handler_c

    pop gs
    pop fs
    pop es
    pop ds
    popa
    iretd

irq1_handler_asm:
    pusha
    push ds
    push es
    push fs
    push gs

    mov ax, 0x10        ; Kernel Data Segment
    mov ds, ax
    mov es, ax

    call irq1_handler_c

    pop gs
    pop fs
    pop es
    pop ds
    popa
    iretd