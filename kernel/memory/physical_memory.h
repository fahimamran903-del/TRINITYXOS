#ifndef TRINITYX_PMM_H
#define TRINITYX_PMM_H
#include <stdint.h>

extern uint8_t  *g_memory_bitmap;
extern uint64_t  g_total_pages;
extern uint64_t  g_free_pages;
extern uint64_t  g_kernel_pml4_physical;

void *pfa_alloc_page(void);
void  pfa_free_page(void *physical_addr);

/* Alokasi 'count' halaman fisik yang DIJAMIN KONTIGU (cari satu rentang
 * kosong di bitmap, bukan manggil pfa_alloc_page() berkali-kali). */
void *pfa_alloc_pages(uint64_t count);
void  pfa_free_pages(void *physical_addr, uint64_t count);

uint64_t get_cr3(void);

#endif
