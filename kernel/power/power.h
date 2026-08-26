#ifndef TRINITYX_POWER_H
#define TRINITYX_POWER_H
#include <stdint.h>
#include <stdbool.h>

typedef enum {
    POWER_BATTERY_NOT_PRESENT = 0, /* gak ada device baterai kedeteksi */
    POWER_BATTERY_DISCHARGING,
    POWER_BATTERY_CHARGING,
    POWER_BATTERY_FULL
} power_battery_state_t;

typedef struct {
    power_battery_state_t state;
    uint32_t percent; /* 0-100, gak berarti kalo state == POWER_BATTERY_NOT_PRESENT */
} power_battery_status_t;

void power_init(uint64_t acpi_rsdp);

/* S5 — gak return kalo sukses. */
void power_shutdown(void);

/* Reset lewat 8042 (universal, gak butuh ACPI). */
void power_restart(void);

/* S3 (suspend-to-RAM). Return false kalo firmware gak dukung S3 (dites
 * lewat DSDT scan) — TIDAK memaksa masuk state yang gak jelas. */
bool power_sleep(void);

/* S4 (suspend-to-disk). Sama seperti power_sleep() tapi buat S4. TRINITY
 * belum punya swap/hibernation image writer, jadi ini cuma memicu
 * transisi hardware-nya; state proses TIDAK disimpan ke disk (jujur:
 * kalo firmware beneran masuk S4, isi RAM ilang begitu power benar-benar
 * dicabut — baru berguna penuh setelah ada image writer). */
bool power_hibernate(void);

/* Baca status baterai (lewat ACPI Control Method Battery kalo ada).
 * QEMU default TIDAK menyediakan device baterai, jadi di lingkungan
 * pengujian ini akan selalu melaporkan POWER_BATTERY_NOT_PRESENT — itu
 * hasil yang BENAR dan SUDAH DIUJI untuk lingkungan tanpa baterai, bukan
 * kegagalan. */
power_battery_status_t power_get_battery_status(void);

bool power_self_test(void);

#endif
