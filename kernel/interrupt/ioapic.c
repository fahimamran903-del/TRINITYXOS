/* IOAPIC: parse MADT (APIC table) buat nemu alamat IOAPIC + jumlah LAPIC
 * (kepake nanti kalo mau SMP). Belum bikin redirection table / gantiin
 * PIC — itu langkah berikutnya kalo timer/keyboard mau dipindah ke sini. */
#include "ioapic.h"
#include "../acpi/acpi.h"
#include "../include/serial.h"
#include <stdint.h>
#include <stddef.h>

typedef struct {
    char sig[4]; uint32_t length; uint8_t revision; uint8_t checksum;
    char oem_id[6]; char oem_table_id[8]; uint32_t oem_revision;
    uint32_t creator_id; uint32_t creator_revision;
} __attribute__((packed)) sdt_header_t;

typedef struct {
    sdt_header_t hdr;
    uint32_t lapic_addr;
    uint32_t flags;
} __attribute__((packed)) madt_t;

typedef struct { uint8_t type; uint8_t length; } __attribute__((packed)) madt_entry_t;

typedef struct {
    madt_entry_t e;
    uint8_t ioapic_id;
    uint8_t reserved;
    uint32_t ioapic_addr;
    uint32_t gsi_base;
} __attribute__((packed)) madt_ioapic_t;

static volatile uint32_t *g_ioapic = NULL;
static int g_cpu_count = 0;

bool ioapic_init(void) {
    madt_t *madt = (madt_t*)acpi_find_table("APIC");
    if (!madt) { serial_puts("[ioapic] MADT gak ketemu\n"); return false; }

    uint8_t *p = (uint8_t*)(madt + 1);
    uint8_t *end = (uint8_t*)madt + madt->hdr.length;

    while (p < end) {
        madt_entry_t *e = (madt_entry_t*)p;
        if (e->length == 0) break;

        if (e->type == 0) { // Processor Local APIC
            g_cpu_count++;
        } else if (e->type == 1) { // IO APIC
            madt_ioapic_t *io = (madt_ioapic_t*)p;
            g_ioapic = (volatile uint32_t*)(uint64_t)io->ioapic_addr;
            serial_puts("[ioapic] ketemu di alamat="); serial_put_uint64(io->ioapic_addr); serial_puts("\n");
        }
        p += e->length;
    }

    serial_puts("[ioapic] jumlah CPU/core kedeteksi di MADT: "); serial_put_uint64((uint64_t)g_cpu_count); serial_puts("\n");
    return g_ioapic != NULL;
}
