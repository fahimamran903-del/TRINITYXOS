/*
 * TRINITY-X KERNEL PROJECT
 * kernel/include/irq.h
 */

#ifndef TRINITYX_IRQ_H
#define TRINITYX_IRQ_H

#include <stdint.h>

typedef void (*irq_handler_fn)(void);

/* Daftarkan handler C sederhana (tanpa akses ke frame register) untuk satu
 * jalur IRQ (0-15). Dipanggil dari irq_dispatch() setelah housekeeping
 * (timer tick, EOI) selesai. */
void irq_register_handler(uint8_t irq, irq_handler_fn handler);

/* Dipanggil dari kernel/interrupt/irq_stubs.asm untuk setiap IRQ0-15.
 * 'frame' menunjuk ke process_stack_frame_t yang baru saja disimpan di
 * stack proses yang sedang berjalan (dipakai scheduler untuk context
 * switch bila irq == 0). */
void irq_dispatch(uint64_t irq, uint64_t *frame);

/* Memasang gate IDT untuk vektor 0x20-0x2F (IRQ0-15) ke stub assembly yang
 * bersangkutan. Dipanggil oleh idt_init(). */
void irq_install_gates(void);

#endif /* TRINITYX_IRQ_H */
