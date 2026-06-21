#ifndef KHEAP_H
#define KHEAP_H

#include "klib.h"

void kheap_init(unsigned int start_addr, unsigned int size);
void* kmalloc(size_t size);
void kfree(void* ptr);
void kheap_dump(void);

#endif