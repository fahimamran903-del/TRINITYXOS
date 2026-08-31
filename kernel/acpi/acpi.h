#ifndef TRINITYX_ACPI_H
#define TRINITYX_ACPI_H
#include <stdint.h>
#include <stdbool.h>

/* Parse RSDP -> RSDT/XSDT -> FADT. Return true kalo ketemu FADT valid. */
bool acpi_init(uint64_t rsdp_addr);
void *acpi_find_table(const char *sig); // NULL kalo gak ketemu

/* Enumerate enabled x86 local APIC IDs from MADT. Returns number written. */
uint32_t acpi_get_lapic_ids(uint32_t *ids, uint32_t capacity);

/* Cuma ngecek apakah state itu didukung firmware, TANPA memicu transisi
 * hardware. Aman dipanggil dari self-test. */
bool acpi_check_sleep_state(const char *state_name);

/* Coba masuk ACPI sleep state (mis "_S3_" buat sleep, "_S4_" buat
 * hibernate). Return false kalo firmware gak nyediain state itu di DSDT
 * (bukan error fatal — cuma berarti gak didukung). PERINGATAN: kalo
 * didukung, INI BENERAN MEMICU TRANSISI HARDWARE — jangan panggil dari
 * self-test/boot otomatis. */
bool acpi_enter_sleep_state(const char *state_name);

void acpi_shutdown(void); // gak return kalo sukses
void acpi_reboot(void);   // gak return kalo sukses

#endif
