/* TRINITY-X — kernel/include/hal_memory.h
 * HAL Memory: bungkus PMM (bitmap PFA di kernel/memory/mmu.c) + heap
 * (kmalloc/kfree) di balik nama yang tidak menyebut "PFA"/implementasi
 * spesifik. JUJUR: ini FORWARD ke fungsi yang SUDAH ADA di memory.h
 * (tidak reimplementasi apapun) — nilainya murni menyediakan titik
 * abstraksi tunggal untuk driver/backend lain yang nanti butuh alokasi
 * memori tanpa harus tahu bitmap PFA/heap linked-list ada di baliknya.
 */
#ifndef TRINITYX_HAL_MEMORY_H
#define TRINITYX_HAL_MEMORY_H

#include <stdint.h>

void  *hal_mem_alloc_page(void);          /* -> pfa_alloc_page() */
void   hal_mem_free_page(void *phys_addr); /* -> pfa_free_page() */
void  *hal_mem_alloc(uint64_t size);       /* -> kmalloc() */
void   hal_mem_free(void *ptr);            /* -> kfree() */

#endif
