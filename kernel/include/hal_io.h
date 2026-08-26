/* TRINITY-X — kernel/include/hal_io.h
 * HAL I/O: re-export inb/outb (kernel/include/io.h) dengan nama HAL,
 * dipakai driver baru (mis. hal/cpu port I/O selain PIC/keyboard yang
 * sudah punya io.h sendiri). Forward murni, tidak ada logika baru.
 */
#ifndef TRINITYX_HAL_IO_H
#define TRINITYX_HAL_IO_H

#include <stdint.h>

void    hal_io_outb(uint16_t port, uint8_t val);
uint8_t hal_io_inb(uint16_t port);

#endif
