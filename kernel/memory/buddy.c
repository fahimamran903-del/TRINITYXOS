#include "buddy.h"
#include "../include/spinlock.h"
#include "../include/memory.h"
#include <stddef.h>

#define BUDDY_MAX_ORDER 20U

typedef struct buddy_node { struct buddy_node *next; } buddy_node_t;
struct buddy {
    uint8_t *base;
    uint64_t pages;
    uint32_t max_order;
    buddy_node_t *free[BUDDY_MAX_ORDER + 1];
    uint8_t *state;
    spinlock_t lock;
    uint64_t free_count;
};

static uint64_t pow2_pages(uint32_t order) { return 1ULL << order; }
static uint32_t floor_order(uint64_t n) {
    uint32_t o = 0; while ((1ULL << (o + 1)) <= n && o < BUDDY_MAX_ORDER) o++; return o;
}
static void push(buddy_t *b, uint32_t o, uint64_t idx) {
    buddy_node_t *n = (buddy_node_t *)(b->base + idx * PAGE_SIZE);
    n->next = b->free[o]; b->free[o] = n;
    b->state[idx] = (uint8_t)(o + 1);
}
static buddy_node_t *pop(buddy_t *b, uint32_t o, uint64_t *idx_out) {
    buddy_node_t *n = b->free[o]; if (!n) return NULL;
    b->free[o] = n->next;
    *idx_out = (uint64_t)((uint8_t *)n - b->base) / PAGE_SIZE;
    return n;
}
static bool remove_index(buddy_t *b, uint32_t o, uint64_t idx) {
    buddy_node_t *prev = NULL, *cur = b->free[o];
    while (cur) {
        uint64_t ci = (uint64_t)((uint8_t *)cur - b->base) / PAGE_SIZE;
        if (ci == idx) { if (prev) prev->next = cur->next; else b->free[o] = cur->next; return true; }
        prev = cur; cur = cur->next;
    }
    return false;
}

bool buddy_init(buddy_t *b, void *base, uint64_t page_count, void *metadata, uint64_t metadata_size) {
    if (!b || !base || !metadata || page_count == 0 || metadata_size < page_count) return false;
    b->base = (uint8_t *)base; b->pages = page_count; b->state = (uint8_t *)metadata;
    b->max_order = floor_order(page_count); b->lock.lock = 0; b->free_count = 0;
    for (uint32_t o = 0; o <= BUDDY_MAX_ORDER; o++) b->free[o] = NULL;
    for (uint64_t i = 0; i < page_count; i++) b->state[i] = 0;

    uint64_t idx = 0, remain = page_count;
    while (remain) {
        uint32_t o = floor_order(remain);
        while (o > 0 && (idx & (pow2_pages(o) - 1)) != 0) o--;
        push(b, o, idx); idx += pow2_pages(o); remain -= pow2_pages(o); b->free_count += pow2_pages(o);
    }
    return true;
}

void *buddy_alloc(buddy_t *b, uint32_t order) {
    if (!b || order > b->max_order) return NULL;
    uint64_t flags = spin_lock_irqsave(&b->lock);
    uint32_t o = order; while (o <= b->max_order && !b->free[o]) o++;
    if (o > b->max_order) { spin_unlock_irqrestore(&b->lock, flags); return NULL; }
    uint64_t idx; (void)pop(b, o, &idx);
    while (o > order) { o--; uint64_t buddy = idx + pow2_pages(o); push(b, o, buddy); }
    b->state[idx] = 0; b->free_count -= pow2_pages(order);
    spin_unlock_irqrestore(&b->lock, flags);
    return b->base + idx * PAGE_SIZE;
}

void buddy_free(buddy_t *b, void *addr, uint32_t order) {
    if (!b || !addr || order > b->max_order) return;
    uint64_t off = (uint64_t)((uint8_t *)addr - b->base);
    if (off % PAGE_SIZE) return;
    uint64_t idx = off / PAGE_SIZE; uint64_t block = pow2_pages(order);
    if (idx + block > b->pages || (idx & (block - 1)) != 0) return;
    uint64_t flags = spin_lock_irqsave(&b->lock);
    uint32_t o = order;
    while (o < b->max_order) {
        uint64_t buddy = idx ^ pow2_pages(o);
        if (buddy >= b->pages || b->state[buddy] != (uint8_t)(o + 1) || !remove_index(b, o, buddy)) break;
        if (buddy < idx) idx = buddy;
        o++;
    }
    push(b, o, idx); b->free_count += pow2_pages(order);
    spin_unlock_irqrestore(&b->lock, flags);
}

uint64_t buddy_free_pages(const buddy_t *b) { return b ? b->free_count : 0; }
uint32_t buddy_max_order(const buddy_t *b) { return b ? b->max_order : 0; }

bool buddy_self_test(void) {
    static uint8_t arena[128 * PAGE_SIZE] __attribute__((aligned(PAGE_SIZE)));
    static uint8_t meta[128];
    buddy_t b;
    if (!buddy_init(&b, arena, 128, meta, sizeof(meta))) return false;
    void *a = buddy_alloc(&b, 2), *c = buddy_alloc(&b, 3);
    if (!a || !c || a == c) return false;
    uint64_t before = buddy_free_pages(&b);
    buddy_free(&b, a, 2); buddy_free(&b, c, 3);
    return buddy_free_pages(&b) == 128 && before < 128;
}
