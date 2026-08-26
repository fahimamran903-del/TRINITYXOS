/*
 * TRINITY-X KERNEL PROJECT
 * kernel/lib/kprint.c
 *
 * Lihat kernel/include/kprint.h untuk alasan file ini ada.
 */

#include "../include/kprint.h"
#include "../include/serial.h"

void serial_put_uint64(uint64_t value) {
    char buf[21]; /* uint64_t maksimum 20 digit desimal + '\0' */
    int i = 20;
    buf[i--] = '\0';

    if (value == 0) {
        buf[i--] = '0';
    }
    while (value > 0) {
        buf[i--] = (char)('0' + (value % 10));
        value /= 10;
    }

    serial_puts(&buf[i + 1]);
}
