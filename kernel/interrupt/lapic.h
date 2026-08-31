#ifndef TRINITYX_LAPIC_H
#define TRINITYX_LAPIC_H
#include <stdint.h>
#include <stdbool.h>

bool lapic_init(void);
uint32_t lapic_get_id(void);
void lapic_send_eoi(void);
bool lapic_send_init(uint32_t apic_id);
bool lapic_send_sipi(uint32_t apic_id, uint8_t vector);

#endif
