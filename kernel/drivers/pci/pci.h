#ifndef TRINITYX_PCI_H
#define TRINITYX_PCI_H
#include <stdint.h>

typedef struct {
    uint8_t bus, slot, func;
    uint16_t vendor_id, device_id;
    uint8_t class_code, subclass, prog_if;
    uint32_t bar[6];
} pci_device_t;

void pci_scan(void);
int pci_device_count(void);
pci_device_t *pci_get_device(int idx);
pci_device_t *pci_find(uint8_t class_code, uint8_t subclass);

#endif
