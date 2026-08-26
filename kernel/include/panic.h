/*
 * TRINITY-X KERNEL PROJECT
 * kernel/include/panic.h
 *
 * PERBAIKAN (Rapikan header, Hari 1): panic() diimplementasikan di
 * kernel/lib/panic.c tapi sebelumnya tidak punya header sendiri —
 * kernel/process/process.c mendeklarasikannya sendiri secara lokal lewat
 * `extern void panic(const char*);` di dalam file .c-nya. Itu bekerja,
 * tapi berarti setiap file baru yang ingin memanggil panic() (seperti
 * kernel_main.c untuk self-test Memory Manager di Hari 2) harus mengulang
 * deklarasi extern yang sama. Header bersama ini menggantikan pola itu.
 */

#ifndef TRINITYX_PANIC_H
#define TRINITYX_PANIC_H

/* Cetak 'message' ke serial lalu hentikan CPU secara permanen (tidak pernah
 * kembali). Dipanggil saat kernel mendeteksi kondisi fatal yang tidak
 * aman untuk dilanjutkan (mis. self-test Memory Manager gagal, PID habis). */
void panic(const char *message) __attribute__((noreturn));

#endif /* TRINITYX_PANIC_H */
