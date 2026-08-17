#include "pmm.h"
#include "vga_driver.h"

#define PAGE_SIZE 4096
#define MAX_MEM_MB 128
#define TOTAL_FRAMES ((MAX_MEM_MB * 1024 * 1024) / PAGE_SIZE)
#define BITMAP_SIZE (TOTAL_FRAMES / 32)

uint32_t pmm_bitmap[BITMAP_SIZE];

static inline void bitmap_set(uint32_t frame) {
    pmm_bitmap[frame / 32] |= (1 << (frame % 32));
}

static inline void bitmap_clear(uint32_t frame) {
    pmm_bitmap[frame / 32] &= ~(1 << (frame % 32));
}

static inline int bitmap_test(uint32_t frame) {
    return (pmm_bitmap[frame / 32] & (1 << (frame % 32))) != 0;
}

void pmm_init(void) {
    for (int i = 0; i < BITMAP_SIZE; i++) {
        pmm_bitmap[i] = 0xFFFFFFFF;
    }

    uint32_t start_frame = 0x200000 / PAGE_SIZE; // 512
    uint32_t end_frame = TOTAL_FRAMES; // 32768
    
    for (uint32_t frame = start_frame; frame < end_frame; frame++) {
        bitmap_clear(frame);
    }
    
    print_string("PMM: Physical Memory Manager initialized (126MB free memory).\r\n");
}

int pmm_find_first_free(void) {
    for (int i = 0; i < BITMAP_SIZE; i++) {
        if (pmm_bitmap[i] != 0xFFFFFFFF) {
            for (int bit = 0; bit < 32; bit++) {
                if (!(pmm_bitmap[i] & (1 << bit))) {
                    return i * 32 + bit;
                }
            }
        }
    }
    return -1;
}

uint32_t pmm_alloc_frame(void) {
    int frame = pmm_find_first_free();
    if (frame == -1) {
        print_string("PMM: OUT OF PHYSICAL MEMORY!\r\n");
        return 0;
    }
    bitmap_set(frame);
    return (uint32_t)(frame * PAGE_SIZE);
}

uint32_t pmm_alloc_contiguous(size_t count) {
    if (count == 0) return 0;
    if (count == 1) return pmm_alloc_frame();

    size_t consecutive = 0;
    int start_frame = -1;

    for (uint32_t f = 0; f < TOTAL_FRAMES; f++) {
        if (!bitmap_test(f)) {
            if (consecutive == 0) start_frame = f;
            consecutive++;
            if (consecutive == count) {
                for (size_t i = 0; i < count; i++) {
                    bitmap_set(start_frame + i);
                }
                return (uint32_t)(start_frame * PAGE_SIZE);
            }
        } else {
            consecutive = 0;
            start_frame = -1;
        }
    }
    print_string("PMM: OUT OF CONTIGUOUS PHYSICAL MEMORY!\r\n");
    return 0;
}

void pmm_free_frame(uint32_t physical_addr) {
    uint32_t frame = physical_addr / PAGE_SIZE;
    if (frame < TOTAL_FRAMES) {
        bitmap_clear(frame);
    }
}