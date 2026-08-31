/*
 * PS/2 keyboard, scancode set 1. Dipasang sebagai handler IRQ1 lewat
 * irq_register_handler() (kernel/interrupt/irq.c) — dipanggil dari dalam
 * irq_dispatch() SETELAH EOI dikirim, jadi aman baca port 0x60 di sini.
 */
#include "keyboard.h"
#include "../../include/irq.h"
#include "../../include/pic.h"

#define KBD_DATA_PORT 0x60
#define KBD_BUF_SIZE 256

static inline uint8_t inb(uint16_t port) {
    uint8_t r; __asm__ __volatile__("inb %1,%0":"=a"(r):"Nd"(port)); return r;
}

/* Scancode set 1 -> ASCII, layout US, hanya tombol yang belum ditekan Shift. */
static const char g_scancode_ascii[128] = {
    0,27,'1','2','3','4','5','6','7','8','9','0','-','=','\b',
    '\t','q','w','e','r','t','y','u','i','o','p','[',']','\n',
    0,'a','s','d','f','g','h','j','k','l',';','\'','`',
    0,'\\','z','x','c','v','b','n','m',',','.','/',0,
    '*',0,' ',0,
};
static const char g_scancode_ascii_shift[128] = {
    0,27,'!','@','#','$','%','^','&','*','(',')','_','+','\b',
    '\t','Q','W','E','R','T','Y','U','I','O','P','{','}','\n',
    0,'A','S','D','F','G','H','J','K','L',':','"','~',
    0,'|','Z','X','C','V','B','N','M','<','>','?',0,
    '*',0,' ',0,
};

static char g_buf[KBD_BUF_SIZE];
static volatile uint32_t g_head = 0, g_tail = 0;
static bool g_shift = false;
static bool g_extended = false;
static keyboard_event_handler_t g_handler = 0;
static bool g_tty_enabled = true;

static void buf_push(char c) {
    uint32_t next = (g_head + 1) % KBD_BUF_SIZE;
    if (next == g_tail) return; // buffer penuh, buang karakter (drop)
    g_buf[g_head] = c;
    g_head = next;
}

bool keyboard_has_data(void) { return g_head != g_tail; }

char keyboard_getchar(void) {
    if (g_head == g_tail) return 0;
    char c = g_buf[g_tail];
    g_tail = (g_tail + 1) % KBD_BUF_SIZE;
    return c;
}

static void keyboard_irq_handler(void) {
    uint8_t sc = inb(KBD_DATA_PORT);

    if (sc == 0xE0) { g_extended = true; return; }
    if (sc == 0x2A || sc == 0x36) { g_shift = true; return; }        // Shift down
    if (sc == 0xAA || sc == 0xB6) { g_shift = false; return; }       // Shift up
    if (sc & 0x80) { g_extended = false; return; } // key release lainnya, abaikan

    if (sc < 128) {
        char c = g_shift ? g_scancode_ascii_shift[sc] : g_scancode_ascii[sc];
        if (c && g_tty_enabled) buf_push(c);
        if (g_handler) {
            uint16_t code = g_extended ? (uint16_t)(0x100 | sc) : (uint16_t)sc;
            g_handler(code, c);
        }
        g_extended = false;
    }
}

void keyboard_set_event_handler(keyboard_event_handler_t handler) { g_handler = handler; }
void keyboard_set_tty_enabled(bool enabled) { g_tty_enabled = enabled; }

void keyboard_init(void) {
    g_head = g_tail = 0;
    g_shift = false;
    g_extended = false;
    irq_register_handler(1, keyboard_irq_handler); // IRQ1 = keyboard
    pic_unmask_irq(1);
}
