#include "shared_memory.h"
#include "../include/memory.h"
#include "../memory/paging.h"
#include "../include/serial.h"
#include "../include/string.h"
#include <stddef.h>

typedef struct {
    bool in_use;
    uint64_t phys_base;
    uint64_t page_count;
} shm_region_t;

static shm_region_t g_regions[SHM_MAX_COUNT];

shm_id_t shm_create(uint64_t size) {
    if (size == 0) return SHM_ID_INVALID;
    uint64_t pages = (size + PAGE_SIZE - 1) / PAGE_SIZE;

    for (int i = 0; i < SHM_MAX_COUNT; i++) {
        if (!g_regions[i].in_use) {
            void *phys = pfa_alloc_pages(pages);
            if (!phys) return SHM_ID_INVALID;
            memset(phys, 0, pages * PAGE_SIZE);
            g_regions[i].phys_base = (uint64_t)phys;
            g_regions[i].page_count = pages;
            g_regions[i].in_use = true;
            return (shm_id_t)i;
        }
    }
    return SHM_ID_INVALID;
}

bool shm_map(shm_id_t id, pcb_t *proc, uint64_t vaddr, bool writable) {
    if (id < 0 || id >= SHM_MAX_COUNT || !g_regions[id].in_use || !proc) return false;

    for (uint64_t i = 0; i < g_regions[id].page_count; i++) {
        int rc = process_map_user_page(proc, vaddr + i * PAGE_SIZE,
                                        g_regions[id].phys_base + i * PAGE_SIZE, writable);
        if (rc != 0) return false;
    }
    return true;
}

void shm_destroy(shm_id_t id) {
    if (id < 0 || id >= SHM_MAX_COUNT || !g_regions[id].in_use) return;
    pfa_free_pages((void*)g_regions[id].phys_base, g_regions[id].page_count);
    g_regions[id].in_use = false;
}

bool shared_memory_self_test(void) {
    shm_id_t id = shm_create(PAGE_SIZE);
    if (id == SHM_ID_INVALID) { serial_puts("[shm_test] gagal bikin region\n"); return false; }

    pcb_t *a = process_create("shm_test_a", 0, (void*)0x1);
    pcb_t *b = process_create("shm_test_b", 0, (void*)0x1);
    if (!a || !b) { serial_puts("[shm_test] gagal bikin proses uji\n"); return false; }

    uint64_t vaddr_a = 0x0000009400000000ULL;
    uint64_t vaddr_b = 0x0000009500000000ULL; /* alamat virtual BEDA, fisik harus SAMA */

    if (!shm_map(id, a, vaddr_a, true) || !shm_map(id, b, vaddr_b, true)) {
        serial_puts("[shm_test] gagal map ke salah satu proses\n"); return false;
    }

    uint64_t phys_a = paging_translate(a->page_table_physical, vaddr_a);
    uint64_t phys_b = paging_translate(b->page_table_physical, vaddr_b);

    if (phys_a == 0 || phys_a != phys_b) {
        serial_puts("[shm_test] alamat fisik dua proses BEDA, padahal harusnya sama\n");
        return false;
    }

    /* Tulis lewat pointer fisik langsung (kernel bisa akses karena
     * identity map 0-4GB) -- membuktikan isi region beneran satu-satunya
     * salinan, dibaca lewat 'alamat' proses A maupun proses B. */
    *(volatile uint64_t*)phys_a = 0xDEADBEEFCAFEULL;
    if (*(volatile uint64_t*)phys_b != 0xDEADBEEFCAFEULL) {
        serial_puts("[shm_test] tulisan lewat proses A gak keliatan dari proses B\n");
        return false;
    }

    process_terminate(a->pid);
    process_terminate(b->pid);
    shm_destroy(id);

    serial_puts("[shm_test] lolos: dua proses berbagi halaman fisik yang sama.\n");
    return true;
}
