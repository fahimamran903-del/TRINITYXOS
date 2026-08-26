#include <stdint.h>
#include "../include/serial.h"

#define COM1 0x3F8

/* Fungsi I/O Port Dasar */
static inline void outb(uint16_t port, uint8_t val) {
    __asm__ __volatile__ ("outb %0, %1" : : "a"(val), "Nd"(port));
}

static inline uint8_t inb(uint16_t port) {
    uint8_t ret;
    __asm__ __volatile__ ("inb %1, %0" : "=a"(ret) : "Nd"(port));
    return ret;
}

/* Inisialisasi UART 16550 */
void serial_init(void) {
    outb(COM1 + 1, 0x00); // Disable interrupts
    outb(COM1 + 3, 0x80); // Enable DLAB (set divisor mode)
    outb(COM1 + 0, 0x03); // Set divisor to 3 (38400 baud)
    outb(COM1 + 1, 0x00);
    outb(COM1 + 3, 0x03); // 8 bits, no parity, one stop bit
    outb(COM1 + 2, 0xC7); // Enable FIFO, clear them
    outb(COM1 + 4, 0x0B); // IRQs enabled, RTS/DSR set
}

/* Fungsi untuk menulis karakter ke Serial */
void serial_putc(char c) {
    while ((inb(COM1 + 5) & 0x20) == 0); // Tunggu sampai transmitter kosong
    outb(COM1, c);
}

void serial_puts(const char* s) {
    while (*s) {
        serial_putc(*s++);
    }
}