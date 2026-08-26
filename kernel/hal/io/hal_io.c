/* TRINITY-X — kernel/hal/io/hal_io.c
 * Implementasi langsung (bukan forward ke io.h -- checkpoint ini belum
 * punya io.h bersama; kernel/drivers/keyboard/keyboard.c & pic.c masih
 * punya inb/outb privat masing-masing, sengaja TIDAK disentuh di sini). */
#include "../../include/hal_io.h"

void hal_io_outb(uint16_t port, uint8_t val) {
    __asm__ __volatile__("outb %0, %1" : : "a"(val), "Nd"(port));
}

uint8_t hal_io_inb(uint16_t port) {
    uint8_t ret;
    __asm__ __volatile__("inb %1, %0" : "=a"(ret) : "Nd"(port));
    return ret;
}
