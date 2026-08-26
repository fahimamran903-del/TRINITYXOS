/*
 * TRINITY-X KERNEL PROJECT
 * kernel/include/pic.h
 *
 * Driver untuk PIC 8259 (Programmable Interrupt Controller) ganda (master +
 * slave). Vektor default PIC (IRQ0-7 -> INT 0x08-0x0F, IRQ8-15 -> INT
 * 0x70-0x77) bertabrakan dengan vektor exception CPU (0-31), jadi PIC WAJIB
 * di-remap sebelum IRQ apapun diaktifkan, kalau tidak Divide-by-Zero (INT 0)
 * akan tertukar dengan IRQ Timer (yang defaultnya juga di vektor rendah).
 */

#ifndef TRINITYX_PIC_H
#define TRINITYX_PIC_H

#include <stdint.h>

#define PIC1_VECTOR_BASE 0x20 /* IRQ0-7  -> INT 0x20-0x27 */
#define PIC2_VECTOR_BASE 0x28 /* IRQ8-15 -> INT 0x28-0x2F */

/* Remap kedua PIC ke PIC1_VECTOR_BASE/PIC2_VECTOR_BASE, dan mask semua IRQ
 * (unmask satu-satu lewat pic_unmask_irq() sesuai driver yang siap). */
void pic_remap(void);

void pic_mask_irq(uint8_t irq);
void pic_unmask_irq(uint8_t irq);

/* Kirim End-Of-Interrupt ke PIC yang relevan (dan PIC master juga jika
 * irq berasal dari PIC slave, sesuai spesifikasi kaskade 8259). */
void pic_send_eoi(uint8_t irq);

#endif /* TRINITYX_PIC_H */
