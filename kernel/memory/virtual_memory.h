#ifndef TRINITYX_VMM_H
#define TRINITYX_VMM_H
#include <stdint.h>
#include <stdbool.h>

uint64_t mmu_create_address_space(void);
void     mmu_destroy_address_space(uint64_t pml4_physical);

/* Bebasin semua pemetaan user space (entry 1-255) TANPA bebasin PML4-nya
 * sendiri — pemakai (proses) masih hidup, cuma isi memori user-nya
 * dikosongkan. Dipake exec(). */
void mmu_clear_user_space(uint64_t pml4_physical);

/* Duplikasi PENUH (bukan copy-on-write) semua halaman user dari src ke
 * dst. dst harus PML4 baru yang masih kosong di area user. Dipake fork(). */
bool mmu_clone_user_space(uint64_t dst_pml4_phys, uint64_t src_pml4_phys);
bool mmu_user_range_ok(uint64_t pml4_phys, uint64_t vaddr, uint64_t len, bool write);

#define MMU_PAGE_RW    0x02
#define MMU_PAGE_USER  0x04
#define MMU_PAGE_NX    0x8000000000000000ULL
int mmu_map_page(uint64_t pml4_phys, uint64_t vaddr, uint64_t paddr, uint64_t flags);
uint64_t mmu_unmap_page(uint64_t pml4_phys, uint64_t vaddr);

bool mmu_enable_protection(void); // nyalain CR0.WP + EFER.NXE bila CPU mendukung NX

#endif
