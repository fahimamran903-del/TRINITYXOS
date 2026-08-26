#ifndef TRINITYX_PAGE_FAULT_H
#define TRINITYX_PAGE_FAULT_H
#include <stdint.h>

/* Handler exception #PF (vector 14). Dipasang ke IDT oleh kernel/arch/idt.c
 * lewat idt_set_gate(14, page_fault_handler, 0x8E). Belum ada demand
 * paging/swap, jadi page fault apapun saat ini masih fatal — tapi
 * diagnosticnya (CR2, present/write/user bit dari error code) dicetak
 * dulu sebelum halt, biar gampang di-debug. */
__attribute__((interrupt)) void page_fault_handler(void *frame, uint64_t error_code);

#endif
