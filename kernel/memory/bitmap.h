#ifndef TRINITYX_BITMAP_H
#define TRINITYX_BITMAP_H
#include <stdint.h>

/* Bitmap generik, dipakai PMM buat nandain halaman fisik yang lagi
 * kepake. 1 bit = 1 unit (halaman). */
void bitmap_set(uint8_t *bitmap, uint64_t bit);
void bitmap_clear(uint8_t *bitmap, uint64_t bit);
int  bitmap_test(const uint8_t *bitmap, uint64_t bit);

#endif
