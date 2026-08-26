/*
 * TRINITY-X KERNEL PROJECT
 * kernel/include/idt.h
 *
 * SEBELUMNYA TIDAK ADA: idt_init() tidak punya deklarasi header sama
 * sekali sehingga tidak bisa dipanggil dari kernel_main.c.
 */

#ifndef TRINITYX_IDT_H
#define TRINITYX_IDT_H

#include <stdint.h>

void idt_init(void);

/* Dipakai juga oleh kernel/interrupt/irq.c untuk memasang gate IRQ0-15. */
void idt_set_gate(int vector, void *handler, uint8_t type_attr);

#endif /* TRINITYX_IDT_H */
