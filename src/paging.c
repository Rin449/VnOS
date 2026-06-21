#include "paging.h"
#include "pmm.h"
#include "vga_driver.h"

__attribute__((aligned(4096))) uint32_t master_page_directory[PAGE_DIR_ENTRIES];
__attribute__((aligned(4096))) static uint32_t master_page_tables[KERNEL_PT_COUNT][PAGE_TABLE_ENTRIES];

void paging_init(void) {
    for (int i = 0; i < PAGE_DIR_ENTRIES; i++) {
        master_page_directory[i] = 0; // Not present
    }

    for (int t = 0; t < KERNEL_PT_COUNT; t++) {
        for (int p = 0; p < PAGE_TABLE_ENTRIES; p++) {
            uint32_t physical_addr = (t * PAGE_TABLE_ENTRIES + p) * PAGE_SIZE;
            master_page_tables[t][p] = physical_addr | (PTE_PRESENT | PTE_WRITABLE | PTE_USER);
        }
        master_page_directory[t] = ((uint32_t)&master_page_tables[t]) | (PDE_PRESENT | PDE_WRITABLE);
    }

    paging_switch_to(master_page_directory);

    uint32_t cr0;
    asm volatile("mov %%cr0, %0" : "=r"(cr0));
    cr0 |= 0x80000000; // Enable PG bit
    asm volatile("mov %0, %%cr0" :: "r"(cr0));

    print_string("Paging: Master page directory initialized (128MB mapped).\r\n");
}

uint32_t* paging_create_directory(int is_shell) {
    uint32_t* pd = (uint32_t*)pmm_alloc_frame();
    if (!pd) return NULL;
    memset(pd, 0, PAGE_SIZE);

    for (int i = 0; i < KERNEL_PT_COUNT; i++) {
        if (master_page_directory[i] & PDE_PRESENT) {
            if (is_shell) {
                pd[i] = master_page_directory[i] | PDE_USER;
            } else {
                pd[i] = master_page_directory[i] & ~PDE_USER;
            }
        }
    }
    return pd;
}

uint32_t* paging_clone_directory(uint32_t* parent_pd, int is_shell) {
    uint32_t* child_pd = paging_create_directory(is_shell);
    if (!child_pd) return NULL;

    for (int i = KERNEL_PT_COUNT; i < PAGE_DIR_ENTRIES; i++) {
        if (parent_pd[i] & PDE_PRESENT) {
            uint32_t* parent_pt = (uint32_t*)(parent_pd[i] & ~0xFFF);
            uint32_t* child_pt = (uint32_t*)pmm_alloc_frame();
            if (!child_pt) {
                paging_destroy_directory(child_pd);
                return NULL;
            }
            memset(child_pt, 0, PAGE_SIZE);
            child_pd[i] = ((uint32_t)child_pt) | PDE_PRESENT | PDE_WRITABLE | PDE_USER;

            for (int p = 0; p < PAGE_TABLE_ENTRIES; p++) {
                if (parent_pt[p] & PTE_PRESENT) {
                    uint32_t parent_phys = parent_pt[p] & ~0xFFF;
                    uint32_t parent_flags = parent_pt[p] & 0xFFF;

                    uint32_t child_phys = pmm_alloc_frame();
                    if (!child_phys) {
                        paging_destroy_directory(child_pd);
                        return NULL;
                    }
                    paging_map_page(parent_pd, 0xFFFFF000, child_phys, PTE_PRESENT | PTE_WRITABLE);
                    uint32_t parent_virt = (i << 22) | (p << 12);
                    memcpy((void*)0xFFFFF000, (void*)parent_virt, PAGE_SIZE);

                    paging_unmap_page(parent_pd, 0xFFFFF000);

                    child_pt[p] = child_phys | parent_flags;
                }
            }
        }
    }
    return child_pd;
}

void paging_destroy_directory(uint32_t* pd) {
    if (!pd) return;
    // Free any user-allocated page tables first
    for (int i = KERNEL_PT_COUNT; i < PAGE_DIR_ENTRIES; i++) {
        if (pd[i] & PDE_PRESENT) {
            uint32_t* pt = (uint32_t*)(pd[i] & ~0xFFF);
            // Free any pages inside the page table
            for (int p = 0; p < PAGE_TABLE_ENTRIES; p++) {
                if (pt[p] & PTE_PRESENT) {
                    pmm_free_frame(pt[p] & ~0xFFF);
                }
            }
            // Free the page table itself
            pmm_free_frame((uint32_t)pt);
        }
    }
    // Free the page directory frame
    pmm_free_frame((uint32_t)pd);
}

void paging_clear_user_space(uint32_t* pd) {
    if (!pd) return;
    for (int i = KERNEL_PT_COUNT; i < PAGE_DIR_ENTRIES; i++) {
        if (pd[i] & PDE_PRESENT) {
            uint32_t* pt = (uint32_t*)(pd[i] & ~0xFFF);
            for (int p = 0; p < PAGE_TABLE_ENTRIES; p++) {
                if (pt[p] & PTE_PRESENT) {
                    pmm_free_frame(pt[p] & ~0xFFF);
                }
            }
            pmm_free_frame((uint32_t)pt);
            pd[i] = 0;
        }
    }
    asm volatile("mov %%cr3, %%eax; mov %%eax, %%cr3" ::: "eax", "memory");
}

void paging_switch_to(uint32_t* pd) {
    asm volatile("mov %0, %%cr3" :: "r"((uint32_t)pd));
}

void paging_map_page(uint32_t* pd, uint32_t virt, uint32_t phys, uint32_t flags) {
    uint32_t dir_idx = virt >> 22;
    uint32_t tbl_idx = (virt >> 12) & 0X3FF;

    if (!(pd[dir_idx] & PDE_PRESENT)) {
        uint32_t* pt = (uint32_t*)pmm_alloc_frame();
        if (!pt) return;
        memset(pt, 0, PAGE_SIZE);
        pd[dir_idx] = ((uint32_t)pt) | PDE_PRESENT | PDE_WRITABLE | PDE_USER;
    }
    uint32_t* pt = (uint32_t*)(pd[dir_idx] & ~0xFFF);
    pt[tbl_idx] = phys | flags;
    asm volatile("invlpg (%0)" :: "r"(virt) : "memory");
}

int paging_unmap_page(uint32_t* pd, uint32_t virt) {
    uint32_t dir_idx = virt >> 22;
    uint32_t tbl_idx = (virt >> 12) & 0X3FF;

    if (pd[dir_idx] & PDE_PRESENT) {
        uint32_t* pt = (uint32_t*)(pd[dir_idx] & ~0xFFF);
        if (pt[tbl_idx] & PTE_PRESENT) {
            pt[tbl_idx] = 0;
            asm volatile("invlpg (%0)" :: "r"(virt) : "memory");
            return 0;
        }
    }
    return -1;
}

void paging_set_flags(uint32_t* pd, uint32_t virt, uint32_t flags) {
    uint32_t dir_idx = virt >> 22;
    uint32_t tbl_idx = (virt >> 12) & 0X3FF;

    if (pd[dir_idx] & PDE_PRESENT) {
        uint32_t* pt = (uint32_t*)(pd[dir_idx] & ~0xFFF);
        if (pt[tbl_idx] & PTE_PRESENT) {
            uint32_t phys = pt[tbl_idx] & ~0xFFF;
            pt[tbl_idx] = phys | flags;
            asm volatile("invlpg (%0)" :: "r"(virt) : "memory");
        }
    }
}