#include "tty.h"
#include "../drivers/keyboard/keyboard.h"
#include "../console/console.h"
#include "../include/serial.h"
#include "../include/string.h"

#define TTY_LINE_MAX 256

static char g_line[TTY_LINE_MAX];
static uint32_t g_len = 0;
static volatile bool g_ready = false;

void tty_init(void) {
    keyboard_init();
    g_len = 0;
    g_ready = false;
}

static void echo(char c) {
    console_putchar(c);
    serial_putc(c); // gandakan ke serial supaya bisa diverifikasi/dipakai headless
}

void tty_poll(void) {
    while (keyboard_has_data()) {
        char c = keyboard_getchar();
        if (c == '\n') {
            echo('\n');
            g_line[g_len] = '\0';
            g_ready = true;
        } else if (c == '\b') {
            if (g_len > 0) { g_len--; echo('\b'); }
        } else {
            if (g_len < TTY_LINE_MAX - 1) {
                g_line[g_len++] = c;
                echo(c);
            }
        }
    }
}

bool tty_line_ready(void) { return g_ready; }

void tty_read_line(char *out, uint32_t max_len) {
    if (!out || max_len == 0) return;
    strncpy(out, g_line, max_len - 1);
    out[max_len - 1] = '\0';
    g_len = 0;
    g_ready = false;
}
