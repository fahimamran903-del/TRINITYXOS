/*
 * TRINITY-X KERNEL PROJECT
 * kernel/include/timer.h
 *
 * Status: hanya PIT (Programmable Interval Timer, chip 8253/8254) yang
 * diimplementasikan. HPET dan APIC Timer BELUM ada (lihat ROADMAP.md).
 */

#ifndef TRINITYX_TIMER_H
#define TRINITYX_TIMER_H

#include <stdint.h>

/* Konfigurasi PIT channel 0 agar menghasilkan interrupt (IRQ0) pada
 * frekuensi 'hz' kali per detik, lalu unmask IRQ0 di PIC. */
void pit_init(uint32_t hz);

/* Dipanggil oleh irq_dispatch() setiap kali IRQ0 terjadi. */
void timer_tick(void);

/* Jumlah tick sejak pit_init() dipanggil. */
uint64_t timer_get_ticks(void);

#endif /* TRINITYX_TIMER_H */
