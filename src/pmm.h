#ifndef PMM_H
#define PMM_H

#include "klib.h"

#define PAGE_SIZE 4096

void pmm_init(void);
uint32_t pmm_alloc_frame(void);
uint32_t pmm_alloc_contiguous(size_t count);
void pmm_free_frame(uint32_t physical_addr);

#endif