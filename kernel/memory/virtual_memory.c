/* Virtual Memory Manager: kelola address space per proses (bikin/hancur
 * PML4), plus proteksi memori dasar (WP/NX). */
#include "virtual_memory.h"
#include "physical_memory.h"
#include "paging.h"
#include "../include/memory.h"
#include "../include/serial.h"
#include "../include/cpu.h"

int mmu_map_page(uint64_t pml4_phys, uint64_t vaddr, uint64_t paddr, uint64_t flags) {
    return paging_map(pml4_phys, vaddr, paddr, flags);
}

uint64_t mmu_unmap_page(uint64_t pml4_phys, uint64_t vaddr) {
    return paging_unmap(pml4_phys, vaddr);
}

bool mmu_enable_protection(void) {
    const cpu_features_t *f = cpu_features();
    if (!f || !f->nx) {
        serial_puts("[mmu] CPU tidak mendukung NX; W^X tidak dapat dijamin\n");
        return false;
    }
    uint64_t cr0; __asm__ __volatile__("mov %%cr0, %0" : "=r"(cr0));
    cr0 |= (1ULL << 16); // WP: CPU gak bisa nulis page read-only walau ring0
    __asm__ __volatile__("mov %0, %%cr0" :: "r"(cr0));

    uint32_t lo, hi;
    __asm__ __volatile__("rdmsr" : "=a"(lo), "=d"(hi) : "c"(0xC0000080)); // EFER
    lo |= (1 << 11); // NXE
    __asm__ __volatile__("wrmsr" :: "a"(lo), "d"(hi), "c"(0xC0000080));
    return true;
}

/*
 * G.4 FIX: free_user_space_tables sekarang membebaskan leaf physical pages
 * (halaman data user yang dipetakan oleh PTE), BUKAN hanya page table
 * hierarchy.
 *
 * Sebelumnya fungsi ini hanya membebaskan PDPT/PD/PT pages sendiri tanpa
 * menyentuh physical pages yang dipetakan oleh leaf PTE. Akibatnya:
 * setiap process exit/exec menyebabkan physical memory leak yang signifikan.
 *
 * Alur sekarang:
 *   PML4 -> walk PDPT -> walk PD -> walk PT -> free leaf physical page
 *                                             -> free PT page
 *                                   -> free PD page
 *                         -> free PDPT page
 *
 * Keamanan:
 *   - Hanya membebaskan entry 1-255 (user space)
 *   - TIDAK menyentuh entry 0 (identity map, shared dengan kernel)
 *   - TIDAK menyentuh entry 256-511 (kernel space)
 *   - Skip pages yang tidak punya PAGE_USER_FLAG (kernel pages yang
 *     mungkin ke-slip ke area user — pertahanan defense-in-depth)
 *   - PTE yang tidak PRESENT dilewati
 */
static void free_user_space_tables(uint64_t *pml4) {
    for (int i = 1; i < 256; i++) {
        if (!(pml4[i] & PAGE_PRESENT_FLAG)) continue;
        uint64_t *pdpt = (uint64_t*)(pml4[i] & PAGE_ADDRESS_MASK);

        for (int j = 0; j < 512; j++) {
            if (!(pdpt[j] & PAGE_PRESENT_FLAG)) continue;
            uint64_t *pd = (uint64_t*)(pdpt[j] & PAGE_ADDRESS_MASK);

            for (int k = 0; k < 512; k++) {
                if (!(pd[k] & PAGE_PRESENT_FLAG)) continue;
                uint64_t *pt = (uint64_t*)(pd[k] & PAGE_ADDRESS_MASK);

                /* G.4: walk semua 512 entry di Page Table (leaf level) */
                for (int l = 0; l < 512; l++) {
                    if (!(pt[l] & PAGE_PRESENT_FLAG)) continue;

                    uint64_t pte = pt[l];
                    uint64_t phys = pte & PAGE_ADDRESS_MASK;

                    /* Hanya bebaskan jika ini adalah halaman USER.
                     * Jangan bebaskan halaman kernel yang mungkin ke-slip
                     * ke area user (defense-in-depth). */
                    if (pte & PAGE_USER_FLAG) {
                        pfa_free_page((void*)phys);
                    }
                    pt[l] = 0;
                }

                /* Bebaskan Page Table page itu sendiri */
                pfa_free_page((void*)pt);
                pd[k] = 0;
            }
            pfa_free_page((void*)pd);
            pdpt[j] = 0;
        }
        pfa_free_page((void*)pdpt);
        pml4[i] = 0;
    }
}

void mmu_clear_user_space(uint64_t pml4_physical) {
    if (!pml4_physical) return;
    free_user_space_tables((uint64_t*)pml4_physical);
}

/*
 * mmu_clone_user_space: dupliksi PENUH (bukan copy-on-write) semua
 * halaman user (entry 1-255) dari src ke dst — dst harus sudah punya PML4
 * sendiri (dari mmu_create_address_space()) dan kosong di area user.
 * Dipake sys_fork().
 */
bool mmu_clone_user_space(uint64_t dst_pml4_phys, uint64_t src_pml4_phys) {
    if (!dst_pml4_phys || !src_pml4_phys) return false;
    uint64_t *src_pml4 = (uint64_t*)src_pml4_phys;

    for (uint64_t i4 = 1; i4 < 256; i4++) {
        if (!(src_pml4[i4] & PAGE_PRESENT_FLAG)) continue;
        uint64_t *src_pdpt = (uint64_t*)(src_pml4[i4] & PAGE_ADDRESS_MASK);

        for (uint64_t i3 = 0; i3 < 512; i3++) {
            if (!(src_pdpt[i3] & PAGE_PRESENT_FLAG)) continue;
            uint64_t *src_pd = (uint64_t*)(src_pdpt[i3] & PAGE_ADDRESS_MASK);

            for (uint64_t i2 = 0; i2 < 512; i2++) {
                if (!(src_pd[i2] & PAGE_PRESENT_FLAG)) continue;
                uint64_t *src_pt = (uint64_t*)(src_pd[i2] & PAGE_ADDRESS_MASK);

                for (uint64_t i1 = 0; i1 < 512; i1++) {
                    if (!(src_pt[i1] & PAGE_PRESENT_FLAG)) continue;

                    uint64_t vaddr = (i4 << 39) | (i3 << 30) | (i2 << 21) | (i1 << 12);
                    uint64_t src_phys = src_pt[i1] & PAGE_ADDRESS_MASK;
                    uint64_t flags = src_pt[i1] & (0xFFFULL | PAGE_NX_FLAG);

                    void *dst_phys = pfa_alloc_page();
                    if (!dst_phys) {
                        mmu_clear_user_space(dst_pml4_phys);
                        return false;
                    }

                    for (int b = 0; b < PAGE_SIZE / 8; b++) {
                        ((uint64_t*)dst_phys)[b] = ((uint64_t*)src_phys)[b];
                    }

                    if (paging_map(dst_pml4_phys, vaddr, (uint64_t)dst_phys, flags) != 0) {
                        pfa_free_page(dst_phys);
                        mmu_clear_user_space(dst_pml4_phys);
                        return false;
                    }
                }
            }
        }
    }
    return true;
}


static bool user_range_canonical(uint64_t addr, uint64_t len) {
    if (addr < 0x8000000000ULL || addr > 0x00007FFFFFFFFFFFULL) return false;
    if (len == 0) return true;
    if (len - 1 > 0x00007FFFFFFFFFFFULL - addr) return false;
    return true;
}

bool mmu_user_range_ok(uint64_t pml4_phys, uint64_t vaddr, uint64_t len, bool write) {
    if (!pml4_phys || !user_range_canonical(vaddr, len)) return false;
    if (len == 0) return true;
    uint64_t end = vaddr + len;
    for (uint64_t va = vaddr & ~0xFFFULL; va < end; va += PAGE_SIZE) {
        uint64_t *pml4 = (uint64_t*)pml4_phys;
        uint64_t i4=(va>>39)&0x1FF, i3=(va>>30)&0x1FF, i2=(va>>21)&0x1FF, i1=(va>>12)&0x1FF;
        uint64_t e=pml4[i4]; if (!(e&PAGE_PRESENT_FLAG) || !(e&PAGE_USER_FLAG)) return false;
        uint64_t *pdpt=(uint64_t*)(e&PAGE_ADDRESS_MASK); e=pdpt[i3];
        if (!(e&PAGE_PRESENT_FLAG) || !(e&PAGE_USER_FLAG)) return false;
        uint64_t *pd=(uint64_t*)(e&PAGE_ADDRESS_MASK); e=pd[i2];
        if (!(e&PAGE_PRESENT_FLAG) || !(e&PAGE_USER_FLAG)) return false;
        if (e & (1ULL<<7)) { if (write && !(e&PAGE_RW_FLAG)) return false; }
        else {
            uint64_t *pt=(uint64_t*)(e&PAGE_ADDRESS_MASK); e=pt[i1];
            if (!(e&PAGE_PRESENT_FLAG) || !(e&PAGE_USER_FLAG)) return false;
            if (write && !(e&PAGE_RW_FLAG)) return false;
        }
        if (va > UINT64_MAX - PAGE_SIZE) break;
    }
    return true;
}

uint64_t mmu_create_address_space(void) {
    uint64_t *new_pml4 = (uint64_t*)pfa_alloc_page();
    if (!new_pml4) return 0;

    for (int i = 0; i < 512; i++) new_pml4[i] = 0;

    uint64_t *kernel_pml4 = (uint64_t*)g_kernel_pml4_physical;
    for (int i = 256; i < 512; i++) new_pml4[i] = kernel_pml4[i];

    // Entry 0 (identity map 0-4GB bikinan bootloader) di-SHARE, bukan
    // dicopy isinya — kernel stack/heap tiap proses hidup di alamat
    // identity ini, kalo gak di-share bakal triple fault pas CR3 ganti.
    new_pml4[0] = kernel_pml4[0];

    return (uint64_t)new_pml4;
}

void mmu_destroy_address_space(uint64_t pml4_physical) {
    if (!pml4_physical || pml4_physical == g_kernel_pml4_physical) return;
    free_user_space_tables((uint64_t*)pml4_physical);
    pfa_free_page((void*)pml4_physical);
}
