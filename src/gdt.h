#ifndef GDT_H
#define GDT_H

#include "klib.h"

struct gdt_entry_struct {
    uint16_t limit_low;
    uint16_t base_low;
    uint8_t  base_middle;
    uint8_t  access;
    uint8_t  granularity;
    uint8_t  base_high;
} __attribute__((packed));
typedef struct gdt_entry_struct gdt_entry_t;

struct gdt_ptr_struct {
    uint16_t limit;
    uint32_t base;
} __attribute__((packed));
typedef struct gdt_ptr_struct gdt_ptr_t;

struct tss_entry_struct {
    uint32_t prev_tss;   
    uint32_t esp0;       // Stack Kernel khi Ring 3 Syscall về Ring 0
    uint32_t ss0;        // Kernel Data Segment (0x10)
    uint32_t esp1, ss1, esp2, ss2, cr3, eip, eflags, eax, ecx, edx, ebx, esp, ebp, esi, edi;
    uint32_t es, cs, ss, ds, fs, gs;
    uint32_t ldt;
    uint16_t trap, iomap_base;
} __attribute__((packed));
typedef struct tss_entry_struct tss_entry_t;

void init_gdt(void);
void set_tss_stack(uint32_t stack_addr);

#endif