/*
 * TRINITY-X KERNEL PROJECT
 * kernel/timer/pit.c
 */

#include "../include/timer.h"
#include "../include/pic.h"

#define PIT_CHANNEL0_DATA 0x40
#define PIT_COMMAND        0x43
#define PIT_BASE_FREQUENCY 1193182u /* Hz, frekuensi osilator PIT standar */

static volatile uint64_t g_ticks = 0;

static inline void outb(uint16_t port, uint8_t val) {
    __asm__ __volatile__("outb %0, %1" : : "a"(val), "Nd"(port));
}

void pit_init(uint32_t hz) {
    if (hz == 0) hz = 100;
    uint32_t divisor = PIT_BASE_FREQUENCY / hz;
    if (divisor == 0) divisor = 1;
    if (divisor > 0xFFFF) divisor = 0xFFFF; /* PIT divisor 16-bit */

    // Command byte: channel 0, akses lo+hi byte, mode 3 (square wave), biner
    outb(PIT_COMMAND, 0x36);
    outb(PIT_CHANNEL0_DATA, (uint8_t)(divisor & 0xFF));
    outb(PIT_CHANNEL0_DATA, (uint8_t)((divisor >> 8) & 0xFF));

    pic_unmask_irq(0); // IRQ0 = Timer
}

void timer_tick(void) {
    g_ticks++;
}

uint64_t timer_get_ticks(void) {
    return g_ticks;
}
