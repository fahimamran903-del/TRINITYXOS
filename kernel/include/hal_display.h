/* TRINITY-X — kernel/include/hal_display.h
 * HAL Display: bungkus output "layar". JUJUR (lihat kernel/tty/tty.h):
 * belum ada driver VGA/framebuffer, backend saat ini adalah PORT SERIAL.
 * Titik abstraksi ini ada supaya kernel/tty/ dan pemanggil lain tidak
 * memanggil serial_puts() langsung — begitu driver VGA/framebuffer nyata
 * ada, hanya kernel/hal/display/hal_display.c yang berubah.
 */
#ifndef TRINITYX_HAL_DISPLAY_H
#define TRINITYX_HAL_DISPLAY_H

void hal_display_putc(char c);
void hal_display_puts(const char *s);

#endif
