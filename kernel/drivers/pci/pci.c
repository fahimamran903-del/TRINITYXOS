#include "pci.h"
#include "../../include/serial.h"
#include <stddef.h>

#define PCI_CONFIG_ADDR 0xCF8
#define PCI_CONFIG_DATA 0xCFC
#define PCI_MAX_DEVICES 64

static inline void outl(uint16_t port, uint32_t val) {
    __asm__ __volatile__("outl %0,%1" : : "a"(val), "Nd"(port));
}
static inline uint32_t inl(uint16_t port) {
    uint32_t r; __asm__ __volatile__("inl %1,%0" : "=a"(r) : "Nd"(port));
    return r;
}

static uint32_t pci_read32(uint8_t bus, uint8_t slot, uint8_t func, uint8_t off) {
    uint32_t addr = (1u << 31) | ((uint32_t)bus << 16) | ((uint32_t)slot << 11)
                   | ((uint32_t)func << 8) | (off & 0xFC);
    outl(PCI_CONFIG_ADDR, addr);
    return inl(PCI_CONFIG_DATA);
}

static pci_device_t g_devices[PCI_MAX_DEVICES];
static int g_count = 0;

static void probe(uint8_t bus, uint8_t slot, uint8_t func) {
    uint32_t id = pci_read32(bus, slot, func, 0);
    uint16_t vendor = id & 0xFFFF;
    if (vendor == 0xFFFF) return; // tidak ada device

    if (g_count >= PCI_MAX_DEVICES) return;
    pci_device_t *d = &g_devices[g_count++];
    d->bus = bus; d->slot = slot; d->func = func;
    d->vendor_id = vendor;
    d->device_id = (id >> 16) & 0xFFFF;

    uint32_t classreg = pci_read32(bus, slot, func, 0x08);
    d->prog_if = (classreg >> 8) & 0xFF;
    d->subclass = (classreg >> 16) & 0xFF;
    d->class_code = (classreg >> 24) & 0xFF;

    for (int i = 0; i < 6; i++) d->bar[i] = pci_read32(bus, slot, func, 0x10 + i * 4);

    serial_puts("[pci] "); serial_put_uint64(bus); serial_puts(":");
    serial_put_uint64(slot); serial_puts(":"); serial_put_uint64(func);
    serial_puts(" vendor="); serial_put_uint64(d->vendor_id);
    serial_puts(" device="); serial_put_uint64(d->device_id);
    serial_puts(" class="); serial_put_uint64(d->class_code);
    serial_puts(" sub="); serial_put_uint64(d->subclass);
    serial_puts("\n");
}

void pci_scan(void) {
    g_count = 0;
    for (uint16_t bus = 0; bus < 256; bus++) {
        for (uint8_t slot = 0; slot < 32; slot++) {
            uint32_t id = pci_read32((uint8_t)bus, slot, 0, 0);
            if ((id & 0xFFFF) == 0xFFFF) continue;
            uint32_t hdr = pci_read32((uint8_t)bus, slot, 0, 0x0C);
            uint8_t multi = (hdr >> 16) & 0x80;
            uint8_t max_func = multi ? 8 : 1;
            for (uint8_t func = 0; func < max_func; func++) probe((uint8_t)bus, slot, func);
        }
    }
    serial_puts("[pci] total device ditemukan: "); serial_put_uint64((uint64_t)g_count); serial_puts("\n");
}

int pci_device_count(void) { return g_count; }
pci_device_t *pci_get_device(int idx) { return (idx >= 0 && idx < g_count) ? &g_devices[idx] : NULL; }

pci_device_t *pci_find(uint8_t class_code, uint8_t subclass) {
    for (int i = 0; i < g_count; i++) {
        if (g_devices[i].class_code == class_code && g_devices[i].subclass == subclass) return &g_devices[i];
    }
    return NULL;
}
