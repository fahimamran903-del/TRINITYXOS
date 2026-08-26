#ifndef TRINITYX_PAGING_H
#define TRINITYX_PAGING_H
#include <stdint.h>

#define PAGE_PRESENT_FLAG 0x01
#define PAGE_RW_FLAG       0x02
#define PAGE_USER_FLAG     0x04
#define PAGE_NX_FLAG       0x8000000000000000ULL  /* G.3: No-Execute bit (bit 63) */
#define PAGE_ADDRESS_MASK 0x000FFFFFFFFFF000ULL

/* Jalan 4-level page table dari 'pml4_phys', alokasiin tabel antara kalo
 * belum ada, petain vaddr->paddr pake 'flags' (kombinasi PAGE_*). */
int paging_map(uint64_t pml4_phys, uint64_t vaddr, uint64_t paddr, uint64_t flags);

/* Tarjemahin vaddr -> physical address yang lagi dipetain di 'pml4_phys'.
 * Return 0 kalo gak dipetain sama sekali. */
uint64_t paging_translate(uint64_t pml4_phys, uint64_t vaddr);

#endif
