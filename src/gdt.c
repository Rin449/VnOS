#include "gdt.h"

gdt_entry_t gdt_entries[6];
gdt_ptr_t   gdt_ptr;
tss_entry_t tss_entry;

extern void gdt_flush(uint32_t gdt_ptr_addr);
extern void tss_flush(void);

static void gdt_set_gate(int num, uint32_t base, uint32_t limit, uint8_t access, uint8_t gran) {
    gdt_entries[num].base_low    = (base & 0xFFFF);
    gdt_entries[num].base_middle = (base >> 16) & 0xFF;
    gdt_entries[num].base_high   = (base >> 24) & 0xFF;
    gdt_entries[num].limit_low   = (limit & 0xFFFF);
    gdt_entries[num].granularity = (limit >> 16) & 0x0F;
    gdt_entries[num].granularity |= gran & 0xF0;
    gdt_entries[num].access      = access;
}

void init_gdt(void) {
    gdt_ptr.limit = (sizeof(gdt_entry_t) * 6) - 1;
    gdt_ptr.base  = (uint32_t)&gdt_entries;

    gdt_set_gate(0, 0, 0, 0, 0);                // Null
    gdt_set_gate(1, 0, 0xFFFFFFFF, 0x9A, 0xCF); // Kernel Code 0x08
    gdt_set_gate(2, 0, 0xFFFFFFFF, 0x92, 0xCF); // Kernel Data 0x10
    gdt_set_gate(3, 0, 0xFFFFFFFF, 0xFA, 0xCF); // User Code 0x1B (Ring 3)
    gdt_set_gate(4, 0, 0xFFFFFFFF, 0xF2, 0xCF); // User Data 0x23 (Ring 3)

    uint32_t tss_base = (uint32_t)&tss_entry;
    uint32_t tss_limit = sizeof(tss_entry) - 1;
    
    for (size_t i = 0; i < sizeof(tss_entry); i++) {
        ((char*)&tss_entry)[i] = 0;
    }
    
    tss_entry.ss0  = 0x10;
    tss_entry.iomap_base = sizeof(tss_entry);

    gdt_set_gate(5, tss_base, tss_limit, 0x89, 0x00); // TSS 0x2B

    gdt_flush((uint32_t)&gdt_ptr);
    tss_flush();
}

void set_tss_stack(uint32_t stack_addr) {
    tss_entry.esp0 = stack_addr;
}