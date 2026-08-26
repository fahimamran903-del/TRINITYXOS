#ifndef TRINITYX_GDT_H
#define TRINITYX_GDT_H
#include <stdint.h>

#define GDT_KERNEL_CODE 0x08
#define GDT_KERNEL_DATA 0x10
#define GDT_USER_CODE   (0x18 | 3) /* RPL=3 */
#define GDT_USER_DATA   (0x20 | 3)
#define GDT_TSS         0x28

void gdt_init(void);
void tss_set_rsp0(uint64_t rsp0);

#endif
