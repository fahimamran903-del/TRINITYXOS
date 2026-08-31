#include "../include/cpu.h"
#include "../include/serial.h"

static cpu_features_t g_cpu;

static void cpuid(uint32_t leaf, uint32_t subleaf, uint32_t *a, uint32_t *b,
                  uint32_t *c, uint32_t *d) {
    __asm__ __volatile__("cpuid" : "=a"(*a), "=b"(*b), "=c"(*c), "=d"(*d)
                         : "a"(leaf), "c"(subleaf));
}

void cpu_init(void) {
    uint32_t a, b, c, d;
    cpuid(0, 0, &a, &b, &c, &d);
    g_cpu.max_basic_leaf = a;
    cpuid(0x80000000U, 0, &a, &b, &c, &d);
    g_cpu.max_extended_leaf = a;

    if (g_cpu.max_basic_leaf >= 1) {
        cpuid(1, 0, &a, &b, &c, &d);
        g_cpu.apic_id = (b >> 24) & 0xFF;
        g_cpu.logical_cpus = (b >> 16) & 0xFF;
        if (g_cpu.logical_cpus == 0) g_cpu.logical_cpus = 1;
        g_cpu.apic = (d & (1U << 9)) != 0;
        g_cpu.x2apic = (c & (1U << 21)) != 0;
        g_cpu.sse2 = (d & (1U << 26)) != 0;
        g_cpu.avx = (c & (1U << 28)) != 0 && (c & (1U << 27)) != 0;
    } else {
        g_cpu.logical_cpus = 1;
    }

    if (g_cpu.max_basic_leaf >= 0xB) {
        cpuid(0xB, 0, &a, &b, &c, &d);
        if (b != 0) {
            uint32_t threads = b & 0xFFFF;
            if (threads > g_cpu.logical_cpus) g_cpu.logical_cpus = threads;
        }
    }

    if (g_cpu.max_extended_leaf >= 0x80000001U) {
        cpuid(0x80000001U, 0, &a, &b, &c, &d);
        g_cpu.nx = (d & (1U << 20)) != 0;
        g_cpu.syscall = (d & (1U << 11)) != 0;
        g_cpu.page1g = (d & (1U << 26)) != 0;
    }

    if (g_cpu.max_extended_leaf >= 0x80000007U) {
        cpuid(0x80000007U, 0, &a, &b, &c, &d);
        g_cpu.invariant_tsc = (d & (1U << 8)) != 0;
    }
}

const cpu_features_t *cpu_features(void) { return &g_cpu; }

void cpu_print_features(void) {
    serial_puts("[cpu] APIC="); serial_put_uint64(g_cpu.apic);
    serial_puts(" x2APIC="); serial_put_uint64(g_cpu.x2apic);
    serial_puts(" NX="); serial_put_uint64(g_cpu.nx);
    serial_puts(" 1GPage="); serial_put_uint64(g_cpu.page1g);
    serial_puts(" SYSCALL="); serial_put_uint64(g_cpu.syscall);
    serial_puts(" logical_cpus="); serial_put_uint64(g_cpu.logical_cpus);
    serial_puts(" apic_id="); serial_put_uint64(g_cpu.apic_id);
    serial_puts("\n");
}
