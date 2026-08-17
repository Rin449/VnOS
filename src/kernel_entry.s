[bits 32]
global _start
global irq0_handler_asm
global irq1_handler_asm
global irq2_handler_asm
global irq3_handler_asm
global irq4_handler_asm
global irq5_handler_asm
global irq6_handler_asm
global irq7_handler_asm
global irq8_handler_asm
global irq9_handler_asm
global irq10_handler_asm
global irq11_handler_asm
global irq12_handler_asm
global irq13_handler_asm
global irq14_handler_asm
global irq15_handler_asm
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
extern irq_common_handler_c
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

    mov ax, [esp + 44]      ; Check saved CS selector
    cmp ax, 0x08
    je .sys_kernel_seg
    mov ax, 0x23
    jmp .sys_set_seg
.sys_kernel_seg:
    mov ax, 0x10
.sys_set_seg:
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
    or eax, 0x3200           ; Enable interrupts (0x200) + IOPL 3 (0x3000)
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
    mov ecx, [edx + 36]     ; ecx = next->cr3 (offset 36 in pcb_t)
    mov cr3, ecx

    mov ecx, [edx + 12]     ; ecx = next->kstack_top (offset 12 in pcb_t)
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
    mov ax, [esp + 44]      ; Check saved CS selector
    cmp ax, 0x08
    je .kernel_segments
    mov ax, 0x23
    jmp .set_segments
.kernel_segments:
    mov ax, 0x10
.set_segments:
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
    mov fs, ax
    mov gs, ax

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
    mov fs, ax
    mov gs, ax

    call irq1_handler_c

    pop gs
    pop fs
    pop es
    pop ds
    popa
    iretd

%macro IRQ_STUB 1
irq%1_handler_asm:
    pusha
    push ds
    push es
    push fs
    push gs

    mov ax, 0x10
    mov ds, ax
    mov es, ax
    mov fs, ax
    mov gs, ax

    push %1
    call irq_common_handler_c
    add esp, 4

    pop gs
    pop fs
    pop es
    pop ds
    popa
    iretd
%endmacro

IRQ_STUB 2
IRQ_STUB 3
IRQ_STUB 4
IRQ_STUB 5
IRQ_STUB 6
IRQ_STUB 7
IRQ_STUB 8
IRQ_STUB 9
IRQ_STUB 10
IRQ_STUB 11
IRQ_STUB 12
IRQ_STUB 13
IRQ_STUB 14
IRQ_STUB 15