#ifndef PAGING_H
#define PAGING_H

#include "klib.h"

#define PAGE_SIZE 4096
#define PAGE_DIR_ENTRIES 1024
#define PAGE_TABLE_ENTRIES 1024

#define PDE_PRESENT  0x1
#define PDE_WRITABLE 0x2
#define PDE_USER     0x4
#define PTE_PRESENT  0x1
#define PTE_WRITABLE 0x2
#define PTE_USER     0x4

#define KERNEL_PT_COUNT 32 // Maps 128MB (32 * 4MB)

extern uint32_t master_page_directory[PAGE_DIR_ENTRIES];

void paging_init(void);
uint32_t* paging_create_directory(int is_shell);
uint32_t* paging_clone_directory(uint32_t* parent_pd, int is_shell);
void paging_destroy_directory(uint32_t* pd);
void paging_clear_user_space(uint32_t* pd);
void paging_map_page(uint32_t* pd, uint32_t virt, uint32_t phys, uint32_t flags);
void paging_switch_to(uint32_t* pd);
int  paging_unmap_page(uint32_t* pd, uint32_t virt);
void paging_set_flags(uint32_t* pd, uint32_t virt, uint32_t flags);

#endif