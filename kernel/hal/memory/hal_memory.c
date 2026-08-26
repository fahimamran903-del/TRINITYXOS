#include "../../include/hal_memory.h"
#include "../../include/memory.h"

void  *hal_mem_alloc_page(void)           { return pfa_alloc_page(); }
void   hal_mem_free_page(void *phys_addr) { pfa_free_page(phys_addr); }
void  *hal_mem_alloc(uint64_t size)       { return kmalloc(size); }
void   hal_mem_free(void *ptr)            { kfree(ptr); }
