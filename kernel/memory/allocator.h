#ifndef TRINITYX_HEAP_H
#define TRINITYX_HEAP_H
#include <stdint.h>
#include <stdbool.h>

void *kmalloc(uint64_t size);
void *kcalloc(uint64_t n, uint64_t size);
void *krealloc(void *ptr, uint64_t new_size);
void  kfree(void *ptr);

typedef struct {
    uint64_t total_pages, free_pages, used_pages;
    uint64_t heap_pages_from_pfa;
    uint64_t heap_bytes_total, heap_bytes_used, heap_bytes_free;
    uint64_t heap_alloc_count, heap_total_allocations, heap_total_frees;
} memory_stats_t;

void memory_get_stats(memory_stats_t *out);
void memory_print_stats(void);
uint64_t kheap_check_leaks(void);
bool memory_manager_self_test(void);

#endif
