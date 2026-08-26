#ifndef TRINITYX_LAPIC_H
#define TRINITYX_LAPIC_H
#include <stdint.h>
#include <stdbool.h>

bool lapic_init(void);
uint32_t lapic_get_id(void);
void lapic_send_eoi(void);

#endif
