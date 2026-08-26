/* Local APIC: dasar buat SMP nanti (IPI lewat sini). BELUM dipake buat
 * routing interrupt utama (timer/keyboard masih lewat PIC yang udah
 * teruji jalan) — ini baru fondasi, biar aman gak ganggu yang udah stabil. */
#include "lapic.h"
#include "../include/serial.h"
#include <stddef.h>

#define IA32_APIC_BASE_MSR 0x1B
#define LAPIC_REG_ID          0x020
#define LAPIC_REG_SPURIOUS    0x0F0
#define LAPIC_REG_EOI         0x0B0

static volatile uint32_t *g_lapic = NULL;

static inline void cpuid(uint32_t leaf, uint32_t *a, uint32_t *b, uint32_t *c, uint32_t *d) {
    __asm__ __volatile__("cpuid" : "=a"(*a), "=b"(*b), "=c"(*c), "=d"(*d) : "a"(leaf));
}

static uint32_t lapic_read(uint32_t reg) { return g_lapic[reg / 4]; }
static void lapic_write(uint32_t reg, uint32_t val) { g_lapic[reg / 4] = val; }

bool lapic_init(void) {
    uint32_t a, b, c, d;
    cpuid(1, &a, &b, &c, &d);
    if (!(d & (1 << 9))) { serial_puts("[lapic] CPU gak dukung APIC\n"); return false; }

    uint32_t lo, hi;
    __asm__ __volatile__("rdmsr" : "=a"(lo), "=d"(hi) : "c"(IA32_APIC_BASE_MSR));
    uint64_t base = ((uint64_t)hi << 32) | (lo & 0xFFFFF000);

    // pastiin enable bit (bit 11) nyala
    lo |= (1 << 11);
    __asm__ __volatile__("wrmsr" :: "a"(lo), "d"(hi), "c"(IA32_APIC_BASE_MSR));

    g_lapic = (volatile uint32_t *)base; // dalem identity map 0-4GB, langsung kepake

    // spurious interrupt vector register: bit 8 = software enable
    lapic_write(LAPIC_REG_SPURIOUS, lapic_read(LAPIC_REG_SPURIOUS) | 0x1FF);

    serial_puts("[lapic] aktif, base="); serial_put_uint64(base);
    serial_puts(" id="); serial_put_uint64(lapic_get_id()); serial_puts("\n");
    return true;
}

uint32_t lapic_get_id(void) { return g_lapic ? (lapic_read(LAPIC_REG_ID) >> 24) : 0; }
void lapic_send_eoi(void) { if (g_lapic) lapic_write(LAPIC_REG_EOI, 0); }
