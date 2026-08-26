#include "../../include/hal_display.h"
#include "../../include/serial.h"

void hal_display_putc(char c)        { serial_putc(c); }
void hal_display_puts(const char *s) { serial_puts(s); }
