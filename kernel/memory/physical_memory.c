/* Physical Memory Manager: bitmap 1 bit per halaman 4KB. */
#include "physical_memory.h"
#include "bitmap.h"
#include "../include/spinlock.h"
#include "../include/memory.h"
#include <stddef.h>

uint8_t  *g_memory_bitmap = NULL;
uint64_t  g_total_pages = 0;
uint64_t  g_free_pages = 0;
uint64_t  g_kernel_pml4_physical = 0;

static uint64_t g_last_scanned_page = 0;
/* G.7: g_pfa_lock — spinlock dengan irqsave di setiap pemanggilan.
 * Ini mencegah self-deadlock jika IRQ handler memanggil PFA
 * (misalnya lewat kmalloc dari dalam interrupt). */
static spinlock_t g_pfa_lock = {0};

uint64_t get_cr3(void) {
    uint64_t value;
    __asm__ __volatile__("mov %%cr3, %0" : "=r"(value));
    return value;
}

void *pfa_alloc_page(void) {
    /* G.7: irqsave — aman dipanggil dari IRQ handler */
    uint64_t flags = spin_lock_irqsave(&g_pfa_lock);

    if (!g_memory_bitmap || g_total_pages == 0 || g_free_pages == 0) {
        spin_unlock_irqrestore(&g_pfa_lock, flags);
        return NULL;
    }

    uint64_t page = g_last_scanned_page;
    while (bitmap_test(g_memory_bitmap, page)) {
        page++;
        if (page >= g_total_pages) page = 0;
        if (page == g_last_scanned_page) { spin_unlock_irqrestore(&g_pfa_lock, flags); return NULL; }
    }

    bitmap_set(g_memory_bitmap, page);
    g_free_pages--;
    g_last_scanned_page = page;

    spin_unlock_irqrestore(&g_pfa_lock, flags);
    return (void*)(page * PAGE_SIZE);
}

void pfa_free_page(void *physical_addr) {
    /* B8 defense-in-depth: jangan biarkan NULL (page 0 fisik) diterima
     * sebagai alamat yang bisa di-free. Page 0 fisik di x86_64 adalah
     * BIOS IVT / low memory yang TIDAK boleh masuk ke daftar free page,
     * karena pfa_alloc_page() bisa saja return page 0 (= NULL pointer),
     * yang sulit dideteksi sebagai "alokasi gagal" di kode user. */
    if (!physical_addr) return;

    uint64_t addr = (uint64_t)physical_addr;
    if (addr % PAGE_SIZE != 0) return;
    uint64_t bit = addr / PAGE_SIZE;

    /* G.7: irqsave */
    uint64_t flags = spin_lock_irqsave(&g_pfa_lock);
    if (!g_memory_bitmap || bit >= g_total_pages) { spin_unlock_irqrestore(&g_pfa_lock, flags); return; }
    if (bitmap_test(g_memory_bitmap, bit)) {
        bitmap_clear(g_memory_bitmap, bit);
        g_free_pages++;
    }
    spin_unlock_irqrestore(&g_pfa_lock, flags);
}

/*
 * pfa_alloc_pages: cari rentang 'count' halaman yang BENERAN nyambung.
 */
void *pfa_alloc_pages(uint64_t count) {
    if (count == 0) return NULL;
    if (count == 1) return pfa_alloc_page();

    /* G.7: irqsave */
    uint64_t flags = spin_lock_irqsave(&g_pfa_lock);
    if (!g_memory_bitmap || g_free_pages < count) { spin_unlock_irqrestore(&g_pfa_lock, flags); return NULL; }

    uint64_t run_start = 0, run_len = 0;
    for (uint64_t p = 0; p < g_total_pages; p++) {
        if (!bitmap_test(g_memory_bitmap, p)) {
            if (run_len == 0) run_start = p;
            run_len++;
            if (run_len == count) {
                for (uint64_t i = run_start; i < run_start + count; i++) bitmap_set(g_memory_bitmap, i);
                g_free_pages -= count;
                g_last_scanned_page = run_start + count;
                if (g_last_scanned_page >= g_total_pages) g_last_scanned_page = 0;
                spin_unlock_irqrestore(&g_pfa_lock, flags);
                return (void*)(run_start * PAGE_SIZE);
            }
        } else {
            run_len = 0;
        }
    }
    spin_unlock_irqrestore(&g_pfa_lock, flags);
    return NULL;
}

void pfa_free_pages(void *physical_addr, uint64_t count) {
    if (!physical_addr || count == 0) return;
    uint64_t start = (uint64_t)physical_addr / PAGE_SIZE;

    /* G.7: irqsave */
    uint64_t flags = spin_lock_irqsave(&g_pfa_lock);
    if (!g_memory_bitmap || start + count > g_total_pages) { spin_unlock_irqrestore(&g_pfa_lock, flags); return; }
    for (uint64_t p = start; p < start + count; p++) {
        if (bitmap_test(g_memory_bitmap, p)) { bitmap_clear(g_memory_bitmap, p); g_free_pages++; }
    }
    spin_unlock_irqrestore(&g_pfa_lock, flags);
}
