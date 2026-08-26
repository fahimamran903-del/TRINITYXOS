/* Kernel Heap: first-fit allocator di atas PMM. kmalloc/kfree/kcalloc/
 * krealloc. Alokasi >1 halaman sekarang minta rentang KONTIGU dari
 * pfa_alloc_pages() — versi lama manggil pfa_alloc_page() berkali-
 * kali dan nganggep hasilnya nyambung, gak dijamin sama sekali kalo memori
 * udah kefragmentasi. */
#include "allocator.h"
#include "physical_memory.h"
#include "../include/spinlock.h"
#include "../include/memory.h"
#include "../include/serial.h"
#include "../include/string.h"
#include <stddef.h>

typedef struct heap_block {
    uint64_t size;
    uint32_t is_free;
    uint32_t magic;
    struct heap_block *next;
} heap_block_t;

#define HEAP_MAGIC 0xC001CAFE
#define HEAP_MIN_SPLIT 32

static heap_block_t *g_heap_head = NULL;
static spinlock_t g_heap_lock = {0};

/* G.7: wrapper irqsave untuk g_heap_lock */
#define HEAP_LOCK()   spin_lock_irqsave(&g_heap_lock)
#define HEAP_UNLOCK(f) spin_unlock_irqrestore(&g_heap_lock, f)

static uint64_t g_heap_pages_from_pfa = 0;
static uint64_t g_heap_alloc_count = 0;
static uint64_t g_heap_total_allocations = 0;
static uint64_t g_heap_total_frees = 0;

void *kmalloc(uint64_t size) {
    if (size == 0) return NULL;
    uint64_t aligned = (size + 7) & ~7ULL;

    uint64_t flags = HEAP_LOCK();

    heap_block_t *cur = g_heap_head, *last = NULL;
    while (cur) {
        if (cur->is_free && cur->size >= aligned) {
            if (cur->size >= aligned + sizeof(heap_block_t) + HEAP_MIN_SPLIT) {
                heap_block_t *rest = (heap_block_t*)((uint8_t*)cur + sizeof(heap_block_t) + aligned);
                rest->size = cur->size - aligned - sizeof(heap_block_t);
                rest->is_free = 1; rest->magic = HEAP_MAGIC; rest->next = cur->next;
                cur->size = aligned; cur->next = rest;
            }
            cur->is_free = 0;
            g_heap_alloc_count++; g_heap_total_allocations++;
            HEAP_UNLOCK(flags);
            return (void*)((uint8_t*)cur + sizeof(heap_block_t));
        }
        last = cur; cur = cur->next;
    }

    // gak ada blok cocok -> minta halaman baru KONTIGU dari PMM
    uint64_t needed = aligned + sizeof(heap_block_t);
    uint64_t pages = (needed + PAGE_SIZE - 1) / PAGE_SIZE;

    heap_block_t *fresh = (heap_block_t*)pfa_alloc_pages(pages);
    if (!fresh) { HEAP_UNLOCK(flags); return NULL; }

    g_heap_pages_from_pfa += pages;
    fresh->size = pages * PAGE_SIZE - sizeof(heap_block_t);
    fresh->is_free = 0; fresh->magic = HEAP_MAGIC; fresh->next = NULL;

    if (fresh->size >= aligned + sizeof(heap_block_t) + HEAP_MIN_SPLIT) {
        heap_block_t *leftover = (heap_block_t*)((uint8_t*)fresh + sizeof(heap_block_t) + aligned);
        leftover->size = fresh->size - aligned - sizeof(heap_block_t);
        leftover->is_free = 1; leftover->magic = HEAP_MAGIC; leftover->next = NULL;
        fresh->size = aligned; fresh->next = leftover;
    }

    if (last) last->next = fresh; else g_heap_head = fresh;

    g_heap_alloc_count++; g_heap_total_allocations++;
    HEAP_UNLOCK(flags);
    return (void*)((uint8_t*)fresh + sizeof(heap_block_t));
}

void *kcalloc(uint64_t n, uint64_t size) {
    uint64_t total = n * size;
    if (n != 0 && total / n != size) return NULL; // overflow guard
    void *p = kmalloc(total);
    if (p) memset(p, 0, total);
    return p;
}

void *krealloc(void *ptr, uint64_t new_size) {
    if (!ptr) return kmalloc(new_size);
    if (new_size == 0) { kfree(ptr); return NULL; }

    heap_block_t *block = (heap_block_t*)((uint8_t*)ptr - sizeof(heap_block_t));
    if (block->magic != HEAP_MAGIC) return NULL; // pointer gak valid

    if (block->size >= new_size) return ptr; // udah cukup, gak usah pindah

    void *new_ptr = kmalloc(new_size);
    if (!new_ptr) return NULL;
    memcpy(new_ptr, ptr, block->size);
    kfree(ptr);
    return new_ptr;
}

void kfree(void *ptr) {
    if (!ptr) return;
    uint64_t flags = HEAP_LOCK();

    heap_block_t *block = (heap_block_t*)((uint8_t*)ptr - sizeof(heap_block_t));
    if (block->magic != HEAP_MAGIC) { HEAP_UNLOCK(flags); return; }

    if (block->is_free) {
        serial_puts("[kfree] double-free ketauan, diabaikan.\n");
        HEAP_UNLOCK(flags);
        return;
    }

    block->is_free = 1;
    g_heap_alloc_count--; g_heap_total_frees++;

    heap_block_t *cur = g_heap_head;
    while (cur) {
        if (cur->is_free && cur->next && cur->next->is_free) {
            cur->size += sizeof(heap_block_t) + cur->next->size;
            cur->next = cur->next->next;
        } else {
            cur = cur->next;
        }
    }
    HEAP_UNLOCK(flags);
}

void memory_get_stats(memory_stats_t *out) {
    if (!out) return;
    out->total_pages = g_total_pages;
    out->free_pages = g_free_pages;
    out->used_pages = g_total_pages - g_free_pages;

    uint64_t total = 0, free_ = 0;
    uint64_t flags = HEAP_LOCK();
    for (heap_block_t *c = g_heap_head; c; c = c->next) {
        total += c->size;
        if (c->is_free) free_ += c->size;
    }
    out->heap_pages_from_pfa = g_heap_pages_from_pfa;
    out->heap_bytes_total = total;
    out->heap_bytes_free = free_;
    out->heap_bytes_used = total - free_;
    out->heap_alloc_count = g_heap_alloc_count;
    out->heap_total_allocations = g_heap_total_allocations;
    out->heap_total_frees = g_heap_total_frees;
    HEAP_UNLOCK(flags);
}

void memory_print_stats(void) {
    memory_stats_t s; memory_get_stats(&s);
    serial_puts("[PFA]  total_pages="); serial_put_uint64(s.total_pages);
    serial_puts(" free_pages="); serial_put_uint64(s.free_pages);
    serial_puts(" used_pages="); serial_put_uint64(s.used_pages); serial_puts("\n");
    serial_puts("[Heap] bytes_used="); serial_put_uint64(s.heap_bytes_used);
    serial_puts(" bytes_free="); serial_put_uint64(s.heap_bytes_free);
    serial_puts(" active_allocs="); serial_put_uint64(s.heap_alloc_count); serial_puts("\n");
}

uint64_t kheap_check_leaks(void) {
    uint64_t leaks = 0;
    uint64_t flags = HEAP_LOCK();
    for (heap_block_t *c = g_heap_head; c; c = c->next) {
        if (!c->is_free) {
            leaks++;
            serial_puts("[leak-check] blok bocor: alamat=");
            serial_put_uint64((uint64_t)c + sizeof(heap_block_t));
            serial_puts(" ukuran="); serial_put_uint64(c->size); serial_puts("\n");
        }
    }
    HEAP_UNLOCK(flags);
    if (leaks == 0) serial_puts("[leak-check] bersih.\n");
    return leaks;
}

static void fill_pattern(uint8_t *buf, uint64_t len, uint8_t seed) {
    for (uint64_t i = 0; i < len; i++) buf[i] = (uint8_t)(seed + i);
}
static bool verify_pattern(const uint8_t *buf, uint64_t len, uint8_t seed) {
    for (uint64_t i = 0; i < len; i++) if (buf[i] != (uint8_t)(seed + i)) return false;
    return true;
}

bool memory_manager_self_test(void) {
    serial_puts("[memtest] jalanin self-test memory manager...\n");
    memory_stats_t baseline; memory_get_stats(&baseline);

    #define N 5
    static const uint64_t sizes[N] = {16, 128, 64, 4096 * 3 + 50, 32};
    void *ptrs[N];

    for (int i = 0; i < N; i++) {
        ptrs[i] = kmalloc(sizes[i]);
        if (!ptrs[i]) { serial_puts("[memtest] GAGAL: kmalloc balikin NULL.\n"); return false; }
        fill_pattern((uint8_t*)ptrs[i], sizes[i], (uint8_t)(0x10 + i));
    }
    for (int i = 0; i < N; i++) {
        if (!verify_pattern((uint8_t*)ptrs[i], sizes[i], (uint8_t)(0x10 + i))) {
            serial_puts("[memtest] GAGAL: blok saling ketimpa (overlap).\n"); return false;
        }
    }

    void *r = krealloc(ptrs[1], 512);
    if (!r) { serial_puts("[memtest] GAGAL: krealloc balikin NULL.\n"); return false; }
    ptrs[1] = r;
    if (!verify_pattern((uint8_t*)ptrs[1], 128, 0x11)) { serial_puts("[memtest] GAGAL: krealloc gak jaga isi lama.\n"); return false; }

    void *c = kcalloc(10, 8);
    if (!c) { serial_puts("[memtest] GAGAL: kcalloc balikin NULL.\n"); return false; }
    for (int i = 0; i < 80; i++) if (((uint8_t*)c)[i] != 0) { serial_puts("[memtest] GAGAL: kcalloc gak nol-in.\n"); return false; }
    kfree(c);

    kfree(ptrs[0]);
    kfree(ptrs[0]); // sengaja double-free, harus ke-handle aman

    for (int i = 1; i < N; i++) kfree(ptrs[i]);

    if (kheap_check_leaks() != 0) { serial_puts("[memtest] GAGAL: ada yang bocor.\n"); return false; }

    memory_stats_t after; memory_get_stats(&after);
    if (after.heap_alloc_count != baseline.heap_alloc_count) {
        serial_puts("[memtest] GAGAL: alloc_count gak balik ke baseline.\n"); return false;
    }

    serial_puts("[memtest] semua lolos (alloc/free, kcalloc, krealloc, overlap, double-free, leak).\n");
    memory_print_stats();
    serial_puts("Memory Manager Stable\n");
    return true;
}
