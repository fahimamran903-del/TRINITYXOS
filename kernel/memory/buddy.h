#ifndef TRINITYX_BUDDY_H
#define TRINITYX_BUDDY_H
#include <stdint.h>
#include <stdbool.h>

typedef struct buddy buddy_t;

bool buddy_init(buddy_t *b, void *base, uint64_t page_count, void *metadata, uint64_t metadata_size);
void *buddy_alloc(buddy_t *b, uint32_t order);
void buddy_free(buddy_t *b, void *addr, uint32_t order);
uint64_t buddy_free_pages(const buddy_t *b);
uint32_t buddy_max_order(const buddy_t *b);
bool buddy_self_test(void);

#endif
