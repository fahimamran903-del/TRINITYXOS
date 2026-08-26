/*
 * TRINITY-X KERNEL PROJECT
 * kernel/include/serial.h
 *
 * SEBELUMNYA TIDAK ADA: kernel/arch/idt.c meng-include "../drivers/serial.c"
 * secara langsung (menyalin source, bukan meng-header-kannya). Karena
 * boot/Makefile juga mengompilasi drivers/serial.c sebagai unit terpisah,
 * hasilnya adalah symbol ganda (serial_init/serial_putc/serial_puts) saat
 * linking. Header deklarasi ini menggantikan include langsung tsb.
 */

#ifndef TRINITYX_SERIAL_H
#define TRINITYX_SERIAL_H

#include <stdint.h>

void serial_init(void);
void serial_putc(char c);
void serial_puts(const char *s);
void serial_put_uint64(uint64_t v);

#endif /* TRINITYX_SERIAL_H */
