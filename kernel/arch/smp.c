#include "../include/smp.h"
#include "../include/cpu.h"
#include "../include/serial.h"
#include "../include/boot_params.h"
#include "../memory/physical_memory.h"
#include "../memory/bitmap.h"
#include "../acpi/acpi.h"
#include "../interrupt/lapic.h"
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

#define SMP_MAX_CPUS 64U
#define AP_STACK_SIZE 16384U
#define AP_TRAMPOLINE_DEFAULT_PHYS 0x8000ULL
#define AP_TRAMPOLINE_MAX 4096U

#define MARK_CR3   0x33524354U
#define MARK_APID  0x44495041U
#define MARK_STACK 0x4B43415453525854ULL
#define MARK_ENTRY 0x5952544E45545254ULL
#define MARK_GDT   0x47544442U
#define MARK_GDTP  0x47545042U

extern unsigned char _binary_kernel_arch_ap_trampoline_bin_start[];
extern unsigned char _binary_kernel_arch_ap_trampoline_bin_end[];

static smp_info_t g_smp;
static uint32_t g_apic_ids[SMP_MAX_CPUS];
static volatile uint32_t g_ap_online[SMP_MAX_CPUS];
static uint8_t g_ap_stacks[SMP_MAX_CPUS][AP_STACK_SIZE] __attribute__((aligned(16)));
static uint64_t g_ap_trampoline_phys;

static bool marker32(unsigned char *p, size_t n, uint32_t marker, uint32_t *where) {
    for (size_t i = 0; i + 4 <= n; ++i) {
        uint32_t v = (uint32_t)p[i] | ((uint32_t)p[i+1] << 8) |
                     ((uint32_t)p[i+2] << 16) | ((uint32_t)p[i+3] << 24);
        if (v == marker) { *where = (uint32_t)i; return true; }
    }
    return false;
}

static bool marker64(unsigned char *p, size_t n, uint64_t marker, uint32_t *where) {
    for (size_t i = 0; i + 8 <= n; ++i) {
        uint64_t v = 0;
        for (unsigned j = 0; j < 8; ++j) v |= ((uint64_t)p[i+j]) << (8U*j);
        if (v == marker) { *where = (uint32_t)i; return true; }
    }
    return false;
}

static bool reserve_low_page(uint64_t phys) {
    if (!g_memory_bitmap || phys >= g_total_pages * PAGE_SIZE) return false;
    uint64_t page = phys / PAGE_SIZE;
    if (!bitmap_test(g_memory_bitmap, page)) {
        bitmap_set(g_memory_bitmap, page);
        if (g_free_pages) g_free_pages--;
    }
    return true;
}

static bool choose_trampoline(const TRINITYX_BOOT_PARAMETERS *bp) {
    if (!bp || !bp->MMap || !bp->MMapDescriptorSize) return false;
    uint64_t entries = bp->MMapSize / bp->MMapDescriptorSize;
    for (uint64_t i = 0; i < entries; ++i) {
        EFI_MEMORY_DESCRIPTOR *d = (EFI_MEMORY_DESCRIPTOR *)
            ((uint8_t *)bp->MMap + i * bp->MMapDescriptorSize);
        if (d->Type != EFI_CONVENTIONAL_MEMORY || d->NumberOfPages == 0) continue;
        uint64_t start = d->PhysicalStart;
        uint64_t end = start + d->NumberOfPages * PAGE_SIZE;
        if (start < 0x100000ULL && end > AP_TRAMPOLINE_DEFAULT_PHYS + PAGE_SIZE) {
            uint64_t candidate = AP_TRAMPOLINE_DEFAULT_PHYS;
            if (candidate < start) candidate = (start + PAGE_SIZE - 1) & ~(PAGE_SIZE - 1);
            if (candidate + PAGE_SIZE <= end && candidate < 0x100000ULL) {
                if (candidate != AP_TRAMPOLINE_DEFAULT_PHYS) return false;
                g_ap_trampoline_phys = candidate;
                g_smp.trampoline_phys = candidate;
                return reserve_low_page(candidate);
            }
        }
    }
    return false;
}

static bool install_trampoline(uint64_t cr3, uint32_t apid, uint64_t stack_top,
                               uint64_t entry64) {
    unsigned char *src = _binary_kernel_arch_ap_trampoline_bin_start;
    size_t len = (size_t)(_binary_kernel_arch_ap_trampoline_bin_end -
                          _binary_kernel_arch_ap_trampoline_bin_start);
    if (len == 0 || len > AP_TRAMPOLINE_MAX || g_ap_trampoline_phys == 0) return false;

    unsigned char *dst = (unsigned char *)(uintptr_t)g_ap_trampoline_phys;
    for (size_t i = 0; i < len; ++i) dst[i] = src[i];

    uint32_t off32;
    uint32_t off_apid;
    uint32_t off_stack;
    uint32_t off_entry;
    uint32_t off_gdt;
    uint32_t off_gdtp;
    if (!marker32(dst, len, MARK_CR3, &off32) ||
        !marker32(dst, len, MARK_APID, &off_apid) ||
        !marker64(dst, len, MARK_STACK, &off_stack) ||
        !marker64(dst, len, MARK_ENTRY, &off_entry) ||
        !marker32(dst, len, MARK_GDT, &off_gdt) ||
        !marker32(dst, len, MARK_GDTP, &off_gdtp)) return false;

    if (cr3 > 0xFFFFFFFFULL) return false; /* 32-bit CR3 field in early trampoline */
    *(uint32_t *)(dst + off32) = (uint32_t)cr3;
    *(uint32_t *)(dst + off_apid) = apid;
    *(uint64_t *)(dst + off_stack) = stack_top;
    *(uint64_t *)(dst + off_entry) = entry64;
    *(uint32_t *)(dst + off_gdtp) = (uint32_t)(g_ap_trampoline_phys + off_gdt + 4U);
    return true;
}

static void ap_entry(uint32_t apic_id) __attribute__((noreturn));
static void ap_entry(uint32_t apic_id) {
    for (uint32_t i = 0; i < g_smp.discovered_cpus && i < SMP_MAX_CPUS; ++i) {
        if (g_apic_ids[i] == apic_id) {
            __sync_synchronize();
            g_ap_online[i] = 1;
            __sync_synchronize();
            break;
        }
    }
    /* AP has no per-CPU IDT/TSS yet. Keep interrupts disabled until the
     * scheduler/SMP phase installs those structures. It is nevertheless a
     * genuinely executing secondary processor, not a reported fake CPU. */
    for (;;) __asm__ __volatile__("cli; hlt");
}

void smp_init(const void *boot_params) {
    const cpu_features_t *f = cpu_features();
    const TRINITYX_BOOT_PARAMETERS *bp = (const TRINITYX_BOOT_PARAMETERS *)boot_params;
    g_smp.bsp_apic_id = f->apic_id;
    g_smp.apic_available = f->apic;
    g_smp.x2apic_available = f->x2apic;
    g_smp.discovered_cpus = acpi_get_lapic_ids(g_apic_ids, SMP_MAX_CPUS);
    if (g_smp.discovered_cpus == 0) {
        g_apic_ids[0] = g_smp.bsp_apic_id;
        g_smp.discovered_cpus = 1;
    }
    if (g_smp.discovered_cpus > SMP_MAX_CPUS) g_smp.discovered_cpus = SMP_MAX_CPUS;

    /* ACPI MADT is authoritative for AP topology; CPUID leaf 1's logical
     * thread count is package-local and must not be treated as total CPUs. */
    g_smp.multiprocessor_capable = f->apic && g_smp.discovered_cpus > 1;
    g_smp.secondary_cpus_online = false;
    g_smp.online_cpus = 1;
    g_ap_trampoline_phys = 0;
    g_smp.trampoline_phys = 0;
    for (uint32_t i = 0; i < SMP_MAX_CPUS; ++i) g_ap_online[i] = 0;
    g_ap_online[0] = 1;

    if (g_smp.multiprocessor_capable && bp) choose_trampoline(bp);
}

bool smp_boot_aps(void) {
    if (!g_smp.multiprocessor_capable || g_ap_trampoline_phys == 0) {
        serial_puts("[smp] AP startup tidak tersedia; BSP saja\n");
        return false;
    }

    uint64_t cr3 = get_cr3();
    uint64_t entry = (uint64_t)(uintptr_t)&ap_entry;
    uint32_t started = 0;
    bool all_ok = true;

    for (uint32_t i = 0; i < g_smp.discovered_cpus && i < SMP_MAX_CPUS; ++i) {
        uint32_t id = g_apic_ids[i];
        if (id == g_smp.bsp_apic_id) continue;

        uint64_t stack_top = (uint64_t)(uintptr_t)&g_ap_stacks[i][AP_STACK_SIZE - 16];
        if (!install_trampoline(cr3, id, stack_top, entry)) {
            all_ok = false;
            continue;
        }
        g_ap_online[i] = 0;
        uint32_t vector32 = (uint32_t)(g_ap_trampoline_phys >> 12);
        uint8_t vector = (uint8_t)vector32;
        if (vector32 == 0 || vector32 >= 0x100U || !lapic_send_init(id) ||
            !lapic_send_sipi(id, vector) || !lapic_send_sipi(id, vector)) {
            all_ok = false;
            continue;
        }

        bool online = false;
        for (uint32_t spin = 0; spin < 5000000U; ++spin) {
            if (g_ap_online[i]) { online = true; break; }
            __asm__ __volatile__("pause");
        }
        if (online) started++;
        else all_ok = false;
    }

    g_smp.online_cpus = 1 + started;
    g_smp.secondary_cpus_online = started != 0;
    serial_puts("[smp] AP online="); serial_put_uint64(started);
    serial_puts(" total_online="); serial_put_uint64(g_smp.online_cpus);
    serial_puts(" expected="); serial_put_uint64(g_smp.discovered_cpus);
    serial_puts("\n");
    return all_ok;
}

const smp_info_t *smp_info(void) { return &g_smp; }

void smp_print_info(void) {
    serial_puts("[smp] discovered_cpus="); serial_put_uint64(g_smp.discovered_cpus);
    serial_puts(" bsp_apic_id="); serial_put_uint64(g_smp.bsp_apic_id);
    serial_puts(" capable="); serial_put_uint64(g_smp.multiprocessor_capable);
    serial_puts(" online_cpus="); serial_put_uint64(g_smp.online_cpus);
    serial_puts(" trampoline="); serial_put_uint64(g_smp.trampoline_phys);
    serial_puts("\n");
}
