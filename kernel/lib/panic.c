/*
 * TRINITY-X KERNEL PROJECT
 * kernel/lib/panic.c
 *
 * PERBAIKAN: kernel/process/process.c mendeklarasikan `extern void
 * panic(const char* message);` dan memanggilnya saat kondisi fatal
 * (misalnya kehabisan PID), tapi fungsi ini TIDAK PERNAH diimplementasikan
 * di manapun dalam proyek -> "undefined reference" saat linking. File ini
 * menyediakan implementasi minimal: cetak pesan lewat serial lalu hentikan
 * CPU secara permanen.
 */

#include "../include/serial.h"
#include "../include/panic.h"

void panic(const char *message) {
    serial_puts("\n[KERNEL PANIC] ");
    serial_puts(message ? message : "(tanpa pesan)");
    serial_puts("\nSistem dihentikan.\n");

    __asm__ __volatile__("cli");
    for (;;) {
        __asm__ __volatile__("hlt");
    }
}
