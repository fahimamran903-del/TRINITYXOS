#include "paging.h"
#include "physical_memory.h"
#include "../include/memory.h"
#include "../include/string.h"

int paging_map(uint64_t pml4_phys, uint64_t vaddr, uint64_t paddr, uint64_t flags) {
    if (!pml4_phys) return -1;
    uint64_t *pml4 = (uint64_t*)pml4_phys;
    uint64_t i4 = (vaddr >> 39) & 0x1FF, i3 = (vaddr >> 30) & 0x1FF;
    uint64_t i2 = (vaddr >> 21) & 0x1FF, i1 = (vaddr >> 12) & 0x1FF;

    uint64_t *tbl = pml4;
    for (int lvl = 0; lvl < 3; lvl++) {
        uint64_t idx = (lvl == 0) ? i4 : (lvl == 1) ? i3 : i2;
        if (!(tbl[idx] & PAGE_PRESENT_FLAG)) {
            void *newtbl = pfa_alloc_page();
            if (!newtbl) return -1;
            memset(newtbl, 0, PAGE_SIZE);
            tbl[idx] = (uint64_t)newtbl | PAGE_PRESENT_FLAG | PAGE_RW_FLAG | PAGE_USER_FLAG;
        } else if (flags & PAGE_USER_FLAG) {
            tbl[idx] |= PAGE_USER_FLAG; // semua level di jalur harus USER biar leaf-nya kepake dari ring3
        }
        tbl = (uint64_t*)(tbl[idx] & PAGE_ADDRESS_MASK);
    }
    tbl[i1] = (paddr & PAGE_ADDRESS_MASK) | PAGE_PRESENT_FLAG | flags;
    __asm__ __volatile__("invlpg (%0)" :: "r"(vaddr) : "memory");
    return 0;
}

uint64_t paging_unmap(uint64_t pml4_phys, uint64_t vaddr) {
    if (!pml4_phys) return 0;
    uint64_t *pml4 = (uint64_t*)pml4_phys;
    uint64_t i4 = (vaddr >> 39) & 0x1FF, i3 = (vaddr >> 30) & 0x1FF;
    uint64_t i2 = (vaddr >> 21) & 0x1FF, i1 = (vaddr >> 12) & 0x1FF;

    uint64_t *tbl = pml4;
    for (int lvl = 0; lvl < 3; lvl++) {
        uint64_t idx = (lvl == 0) ? i4 : (lvl == 1) ? i3 : i2;
        if (!(tbl[idx] & PAGE_PRESENT_FLAG)) return 0;
        tbl = (uint64_t*)(tbl[idx] & PAGE_ADDRESS_MASK);
    }
    if (!(tbl[i1] & PAGE_PRESENT_FLAG)) return 0;

    uint64_t phys = tbl[i1] & PAGE_ADDRESS_MASK;
    tbl[i1] = 0;
    __asm__ __volatile__("invlpg (%0)" :: "r"(vaddr) : "memory");
    return phys;
}

uint64_t paging_translate(uint64_t pml4_phys, uint64_t vaddr) {
    if (!pml4_phys) return 0;
    uint64_t *pml4 = (uint64_t*)pml4_phys;
    uint64_t i4 = (vaddr >> 39) & 0x1FF, i3 = (vaddr >> 30) & 0x1FF;
    uint64_t i2 = (vaddr >> 21) & 0x1FF, i1 = (vaddr >> 12) & 0x1FF;

    uint64_t *tbl = pml4;
    for (int lvl = 0; lvl < 3; lvl++) {
        uint64_t idx = (lvl == 0) ? i4 : (lvl == 1) ? i3 : i2;
        if (!(tbl[idx] & PAGE_PRESENT_FLAG)) return 0;
        tbl = (uint64_t*)(tbl[idx] & PAGE_ADDRESS_MASK);
    }
    if (!(tbl[i1] & PAGE_PRESENT_FLAG)) return 0;
    return (tbl[i1] & PAGE_ADDRESS_MASK) | (vaddr & 0xFFF);
}
