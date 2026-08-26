#ifndef TRINITYX_KEYBOARD_H
#define TRINITYX_KEYBOARD_H
#include <stdint.h>
#include <stdbool.h>

void keyboard_init(void);
/* Ambil satu karakter dari ring buffer keyboard (0 jika kosong). Non-blocking. */
char keyboard_getchar(void);
bool keyboard_has_data(void);

#endif
