#ifndef TRINITYX_CONSOLE_H
#define TRINITYX_CONSOLE_H
#include <stdint.h>
#include "../include/boot_params.h"

void console_init(TRINITYX_BOOT_PARAMETERS *bp);
void console_putchar(char c);
void console_write(const char *s);
void console_clear(void);
void console_setcolor(uint32_t fg, uint32_t bg);
void console_scroll(void);
void console_backspace(void);

#endif
