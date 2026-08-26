/*
 * TRINITY-X KERNEL PROJECT
 * kernel/include/kprint.h
 *
 * TAMBAHAN (Rapikan Hari 1/2): kernel_main.c sebelumnya punya kode inline
 * untuk mengubah uint64_t jadi string desimal (dipakai heartbeat print),
 * dan kernel/memory/mmu.c butuh fungsi yang persis sama untuk mencetak
 * statistik memori. Daripada menduplikasi logika konversi angka di dua
 * tempat, helper kecil ini dipusatkan di sini dan dipakai bersama.
 * Kernel ini belum punya printf/vsnprintf freestanding, jadi helper
 * minimal seperti ini adalah cara paling sederhana untuk mencetak angka
 * lewat serial_puts().
 */

#ifndef TRINITYX_KPRINT_H
#define TRINITYX_KPRINT_H

#include <stdint.h>

/* Cetak 'value' dalam basis 10 ke port serial (tanpa newline). */
void serial_put_uint64(uint64_t value);

#endif /* TRINITYX_KPRINT_H */
