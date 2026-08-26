#ifndef TRINITYX_IOAPIC_H
#define TRINITYX_IOAPIC_H
#include <stdbool.h>

/* Parse MADT, cari IOAPIC. Belum dipake gantiin PIC (masih infrastruktur
 * dasar) — biar gak ganggu jalur interrupt yang udah teruji jalan. */
bool ioapic_init(void);

#endif
