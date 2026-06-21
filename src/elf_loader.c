#include "elf.h"
#include "vfs.h"
#include "kheap.h"
#include "vga_driver.h"
#include "task.h"
#include "paging.h"
#include "pmm.h"

static int elf_validate(Elf32_Ehdr* hdr) {
    if (hdr->e_ident[0] != ELFMAG0 || hdr->e_ident[1] != ELFMAG1 || hdr->e_ident[2] != ELFMAG2 || hdr->e_ident[3] != ELFMAG3) {
        print_string("ELF: Invalid magic number!\r\n");
        return -1;
    }
    if (hdr->e_ident[4] != 1 || hdr->e_ident[5] != 1) {
        print_string("ELF: Only 32-bit little endian supported!\r\n");
        return -1;
    }
    if (hdr->e_type != 2) {
        print_string("ELF: Not an executable file!\r\n");
        return -1;
    }
    return 0;
}

int elf_load(const char* filename, uint32_t* entry_point, uint32_t* pd) {
    char* file_buf = NULL;
    int ret = -1;
    int size = vfs_stat(filename);
    if (size <= 0) {
        print_string("ELF: file not found or empty\r\n");
        goto cleanup;
    }
    file_buf = (char*)kmalloc(size + 512);
    if (!file_buf) {
        print_string("ELF: Out of memory!\r\n");
        goto cleanup;
    }

    int bytes = vfs_read(filename, file_buf, size);
    if (bytes < size) {
        print_string("ELF: Read Failed!\r\n");
        goto cleanup;
    }
    Elf32_Ehdr* hdr = (Elf32_Ehdr*)file_buf;
    if (elf_validate(hdr) != 0) goto cleanup;

    *entry_point = hdr->e_entry;

    // Save the caller's active CR3
    uint32_t active_cr3;
    asm volatile("mov %%cr3, %0" : "=r"(active_cr3));

    // Switch to the target page directory so we can write to the virtual addresses
    paging_switch_to(pd);

    Elf32_Phdr* ph = (Elf32_Phdr*)(file_buf + hdr->e_phoff);
    for (int i = 0; i < hdr->e_phnum; i++) {
        if (ph[i].p_type == PT_LOAD) {
            uint32_t vaddr = ph[i].p_vaddr;
            uint32_t filesz = ph[i].p_filesz;
            uint32_t memsz = ph[i].p_memsz;

            // Align start to page boundary
            uint32_t page_start = vaddr & ~0xFFF;
            uint32_t page_end = (vaddr + memsz + 0xFFF) & ~0xFFF;

            // Map the virtual pages to newly allocated physical frames
            for (uint32_t page = page_start; page < page_end; page += PAGE_SIZE) {
                uint32_t phys = pmm_alloc_frame();
                if (!phys) {
                    print_string("ELF: Out of physical memory during mapping!\r\n");
                    // Restore caller's CR3 and abort
                    paging_switch_to((uint32_t*)active_cr3);
                    goto cleanup;
                }
                // Map as present, writable, and user-accessible (so we can copy to it)
                paging_map_page(pd, page, phys, PTE_PRESENT | PTE_WRITABLE | PTE_USER);
            }

            // Copy data from ELF file buffer to virtual address
            memcpy((void*)vaddr, file_buf + ph[i].p_offset, filesz);

            // Zero out any BSS memory (memsz > filesz)
            if (memsz > filesz) {
                memset((void*)(vaddr + filesz), 0, memsz - filesz);
            }

            // If the segment is not writable, configure correct read-only permissions
            if (!(ph[i].p_flags & PF_W)) {
                for (uint32_t page = page_start; page < page_end; page += PAGE_SIZE) {
                    paging_set_flags(pd, page, PTE_PRESENT | PTE_USER); // Remove PTE_WRITABLE
                }
            }
        }
    }

    // Restore caller's original CR3
    paging_switch_to((uint32_t*)active_cr3);

    print_string("ELF: Loaded successfully. Entry: 0x");
    print_uint(*entry_point);
    print_string("\r\n");

    ret = 0;

cleanup:
    if (file_buf) kfree(file_buf);
    return ret;
}