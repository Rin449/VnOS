#include "kheap.h"
#include "vga_driver.h"

typedef struct heap_chunk {
    size_t size;               
    char is_free;              
    struct heap_chunk* next; 
    struct heap_chunk* prev; 
} __attribute__((packed)) heap_chunk_t;

#define CHUNK_HEADER_SIZE sizeof(heap_chunk_t)
#define ALIGNMENT 8

static heap_chunk_t* heap_start = NULL;

static inline size_t align_up(size_t size) {
    return (size + (ALIGNMENT - 1)) & ~(ALIGNMENT - 1);
}

void kheap_init(unsigned int start_addr, unsigned int size) {
    unsigned int aligned_start = align_up(start_addr);
    unsigned int lost_bytes = aligned_start - start_addr;
    size = size - lost_bytes;

    heap_start = (heap_chunk_t*)aligned_start;
    heap_start->size = size - CHUNK_HEADER_SIZE;
    heap_start->is_free = 1;
    heap_start->next = NULL;
    heap_start->prev = NULL;

    print_string("Memory: Heap initialized at 0x");
    print_uint(aligned_start);
    print_string(" with usable size ");
    print_uint(heap_start->size);
    print_string(" bytes (8-byte aligned).\r\n");
}

void* kmalloc(size_t size) {
    if (size == 0) return NULL;

    size_t aligned_size = align_up(size);

    heap_chunk_t* current = heap_start;

    while (current != NULL) {
        if (current->is_free && current->size >= aligned_size) {
            
            size_t min_split_size = CHUNK_HEADER_SIZE + ALIGNMENT;
            
            if (current->size >= (aligned_size + min_split_size)) {
                heap_chunk_t* next_chunk = (heap_chunk_t*)((unsigned int)current + CHUNK_HEADER_SIZE + aligned_size);
                
                next_chunk->size = current->size - aligned_size - CHUNK_HEADER_SIZE;
                next_chunk->is_free = 1;
                
                next_chunk->next = current->next;
                next_chunk->prev = current;
                if (current->next != NULL) {
                    current->next->prev = next_chunk;
                }

                current->size = aligned_size;
                current->next = next_chunk;
            }

            current->is_free = 0;
            
            return (void*)((unsigned int)current + CHUNK_HEADER_SIZE);
        }
        current = current->next;
    }

    print_string("Memory: K_ERR OUT OF MEMORY!\r\n");
    return NULL;
}

void kfree(void* ptr) {
    if (ptr == NULL) return;

    heap_chunk_t* chunk = (heap_chunk_t*)((unsigned int)ptr - CHUNK_HEADER_SIZE);
    
    chunk->is_free = 1;
    
    if (chunk->next != NULL && chunk->next->is_free) {
        heap_chunk_t* next_chunk = chunk->next;
        
        chunk->size += CHUNK_HEADER_SIZE + next_chunk->size;
        
        chunk->next = next_chunk->next;
        if (next_chunk->next != NULL) {
            next_chunk->next->prev = chunk;
        }
    }

    if (chunk->prev != NULL && chunk->prev->is_free) {
        heap_chunk_t* prev_chunk = chunk->prev;
        
        prev_chunk->size += CHUNK_HEADER_SIZE + chunk->size;
        
        prev_chunk->next = chunk->next;
        if (chunk->next != NULL) {
            chunk->next->prev = prev_chunk;
        }
    }
}

void kheap_dump(void) {
    heap_chunk_t* current = heap_start;
    print_string("\r\n--- KHEAP REVISED DUMP ---\r\n");
    while (current != NULL) {
        print_string("Block [Addr: 0x");
        print_uint((unsigned int)current);
        print_string(" | Data Size: ");
        print_uint(current->size);
        print_string(" | Prev: 0x");
        print_uint((unsigned int)current->prev);
        print_string(" | Next: 0x");
        print_uint((unsigned int)current->next);
        print_string(current->is_free ? " | FREE]\r\n" : " | USED]\r\n");
        current = current->next;
    }
    print_string("--------------------------\r\n");
}