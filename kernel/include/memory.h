#ifndef TRINITYX_MEMORY_H
#define TRINITYX_MEMORY_H

#ifndef PAGE_SIZE
#define PAGE_SIZE 4096
#endif

/* memory.h sekarang cuma header gabungan, biar semua file yang udah
 * include "../include/memory.h" gak perlu diubah. Isi aslinya kepisah di:
 *   kernel/memory/pmm.h    - Physical Memory Manager
 *   kernel/memory/vmm.h    - Virtual Memory Manager (address space, paging)
 *   kernel/memory/paging.h - primitif page table level rendah
 *   kernel/memory/bitmap.h - bitmap generik dipake PMM
 *   kernel/memory/heap.h   - kmalloc/kfree/kcalloc/krealloc + statistik
 *
 * B-LATENT-FIX: paging.h secara eksplisit di-include di sini karena
 * PAGE_USER_FLAG / PAGE_RW_FLAG / PAGE_NX_FLAG / PAGE_PRESENT_FLAG /
 * PAGE_ADDRESS_MASK dipakai oleh syscall.c, user/user_demo.c, dan
 * loader/elf.c — tetapi TIDAK ada di antara file-file tersebut yang
 * meng-include paging.h secara langsung. Tanpa ini, build gagal dengan
 * "PAGE_USER_FLAG undeclared". Sebelumnya ini mungkin "bekerja" hanya
 * karena tidak ada yang benar-benar mencoba membangun subset ini, atau
 * ada include transitive yang tidak konsisten. Sekarang paging.h selalu
 * tersedia lewat memory.h.
 */
#include "../memory/physical_memory.h"
#include "../memory/virtual_memory.h"
#include "../memory/paging.h"
#include "../memory/allocator.h"

#endif
