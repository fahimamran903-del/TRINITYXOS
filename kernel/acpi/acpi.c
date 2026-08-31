/* ACPI minimal: parse RSDP -> RSDT/XSDT -> FADT, cari nilai SLP_TYP buat
 * S5 (shutdown) dengan nyari pola "_S5_" langsung di bytecode DSDT (gak
 * ada AML interpreter beneran — cukup buat shutdown/reboot). */
#include "acpi.h"
#include "../include/serial.h"
#include <stddef.h>

typedef struct {
    char sig[8];
    uint8_t checksum;
    char oem_id[6];
    uint8_t revision;
    uint32_t rsdt_addr;
    uint32_t length;
    uint64_t xsdt_addr;
    uint8_t ext_checksum;
    uint8_t reserved[3];
} __attribute__((packed)) rsdp_t;

typedef struct {
    char sig[4];
    uint32_t length;
    uint8_t revision;
    uint8_t checksum;
    char oem_id[6];
    char oem_table_id[8];
    uint32_t oem_revision;
    uint32_t creator_id;
    uint32_t creator_revision;
} __attribute__((packed)) sdt_header_t;

static inline void outw(uint16_t p, uint16_t v) { __asm__ __volatile__("outw %0,%1"::"a"(v),"Nd"(p)); }
static inline void outb(uint16_t p, uint8_t v) { __asm__ __volatile__("outb %0,%1"::"a"(v),"Nd"(p)); }

static uint32_t g_pm1a_cnt = 0, g_pm1b_cnt = 0;
static uint16_t g_slp_typa = 0, g_slp_typb = 0;
static bool g_ready = false;
static uint64_t g_root_sdt = 0;
static bool g_root_is_xsdt = false;
static const uint8_t *g_dsdt_body = NULL;
static uint32_t g_dsdt_len = 0;

#define SLP_EN (1 << 13)

static bool find_sleep_type(const uint8_t *dsdt, uint32_t len, const char *name, uint16_t *out_a, uint16_t *out_b) {
    for (uint32_t i = 0; i + 8 < len; i++) {
        if (dsdt[i] == (uint8_t)name[0] && dsdt[i+1] == (uint8_t)name[1] &&
            dsdt[i+2] == (uint8_t)name[2] && dsdt[i+3] == (uint8_t)name[3]) {
            uint32_t p = i + 4;
            if (dsdt[p] != 0x12) continue; // harusnya PackageOp
            p++;
            uint8_t lead = dsdt[p];
            int extra = (lead >> 6) & 0x3;
            p += 1 + extra;
            p++; // numelements

            uint16_t vals[2] = {0, 0};
            int found = 0;
            for (int k = 0; k < 2 && p < len; k++) {
                if (dsdt[p] == 0x0A) { p++; vals[k] = dsdt[p]; p++; }
                else if (dsdt[p] <= 1) { vals[k] = dsdt[p]; p++; }
                else break;
                found++;
            }
            if (found == 2) {
                *out_a = vals[0]; *out_b = vals[1];
                return true;
            }
        }
    }
    return false;
}

static sdt_header_t *find_table(uint64_t rsdt_or_xsdt, bool is_xsdt, const char *sig) {
    sdt_header_t *hdr = (sdt_header_t*)rsdt_or_xsdt;
    uint32_t entries = (hdr->length - sizeof(sdt_header_t)) / (is_xsdt ? 8 : 4);
    uint8_t *p = (uint8_t*)(hdr + 1);

    for (uint32_t i = 0; i < entries; i++) {
        uint64_t addr = is_xsdt ? ((uint64_t*)p)[i] : ((uint32_t*)p)[i];
        sdt_header_t *t = (sdt_header_t*)addr;
        if (t->sig[0]==sig[0] && t->sig[1]==sig[1] && t->sig[2]==sig[2] && t->sig[3]==sig[3]) return t;
    }
    return NULL;
}

bool acpi_init(uint64_t rsdp_addr) {
    if (!rsdp_addr) { serial_puts("[acpi] gak ada RSDP dari bootloader\n"); return false; }
    rsdp_t *rsdp = (rsdp_t*)rsdp_addr;

    bool use_xsdt = rsdp->revision >= 2 && rsdp->xsdt_addr;
    g_root_sdt = use_xsdt ? rsdp->xsdt_addr : rsdp->rsdt_addr;
    g_root_is_xsdt = use_xsdt;

    sdt_header_t *fadt = find_table(g_root_sdt, use_xsdt, "FACP");
    if (!fadt) { serial_puts("[acpi] FADT gak ketemu\n"); return false; }

    // Offset field FADT (ACPI spec): PM1aControlBlock @ 64, PM1bControlBlock @ 68, DSDT @ 40
    uint8_t *f = (uint8_t*)fadt;
    uint32_t dsdt_addr = *(uint32_t*)(f + 40);
    g_pm1a_cnt = *(uint32_t*)(f + 64);
    g_pm1b_cnt = *(uint32_t*)(f + 68);

    if (dsdt_addr) {
        sdt_header_t *dsdt = (sdt_header_t*)(uint64_t)dsdt_addr;
        g_dsdt_body = (uint8_t*)(dsdt + 1);
        g_dsdt_len = dsdt->length - sizeof(sdt_header_t);
        if (!find_sleep_type(g_dsdt_body, g_dsdt_len, "_S5_", &g_slp_typa, &g_slp_typb)) {
            serial_puts("[acpi] pola _S5_ gak ketemu di DSDT, shutdown mungkin gak jalan\n");
        }
    }

    serial_puts("[acpi] FADT ketemu, pm1a_cnt="); serial_put_uint64(g_pm1a_cnt);
    serial_puts(" slp_typa="); serial_put_uint64(g_slp_typa); serial_puts("\n");

    g_ready = true;
    return true;
}


uint32_t acpi_get_lapic_ids(uint32_t *ids, uint32_t capacity) {
    if (!ids || capacity == 0 || !g_root_sdt) return 0;
    sdt_header_t *madt = find_table(g_root_sdt, g_root_is_xsdt, "APIC");
    if (!madt || madt->length < sizeof(sdt_header_t) + 8) return 0;

    uint8_t *p = (uint8_t *)madt + sizeof(sdt_header_t) + 8; /* LAPIC addr + flags */
    uint8_t *end = (uint8_t *)madt + madt->length;
    uint32_t count = 0;
    while (p + 2 <= end) {
        uint8_t type = p[0], len = p[1];
        if (len < 2 || p + len > end) break;
        if (type == 0 && len >= 8) { /* Processor Local APIC */
            uint8_t id = p[3];
            uint32_t flags = *(uint32_t *)(p + 4);
            if ((flags & 1U) && count < capacity) ids[count++] = id;
        } else if (type == 9 && len >= 16) { /* Processor Local x2APIC */
            uint32_t id = *(uint32_t *)(p + 4);
            uint32_t flags = *(uint32_t *)(p + 8);
            if ((flags & 1U) && count < capacity) ids[count++] = id;
        }
        p += len;
    }
    return count;
}

void *acpi_find_table(const char *sig) {
    if (!g_root_sdt) return NULL;
    return find_table(g_root_sdt, g_root_is_xsdt, sig);
}

/*
 * acpi_enter_sleep_state: cari SLP_TYP buat state ACPI "_S3_"/"_S4_"/dst
 * di DSDT, lalu tulis ke PM1a/PM1b control block (mekanisme SAMA persis
 * kayak acpi_shutdown() buat S5, cuma beda nilai SLP_TYP & nama objek yang
 * dicari). Dipake kernel/power/power.c buat sleep (S3) dan hibernate (S4).
 *
 * Return false kalo pola "_Sx_" gak ketemu di DSDT (state itu gak
 * didukung firmware) — TIDAK memaksa nulis ke PM1 control dengan nilai
 * sembarangan, karena SLP_TYP yang salah bisa bikin sistem nyangkut.
 */
/*
 * acpi_check_sleep_state: cuma NGECEK apakah state "_S3_"/"_S4_"/dst
 * didukung firmware (scan DSDT doang), TANPA nulis apapun ke PM1 control.
 * Aman dipanggil kapan aja, termasuk dari self-test, karena tidak memicu
 * transisi hardware yang sesungguhnya.
 */
bool acpi_check_sleep_state(const char *state_name) {
    if (!g_ready || !g_dsdt_body) return false;
    uint16_t typa = 0, typb = 0;
    return find_sleep_type(g_dsdt_body, g_dsdt_len, state_name, &typa, &typb);
}

bool acpi_enter_sleep_state(const char *state_name) {
    if (!g_ready || !g_dsdt_body || !g_pm1a_cnt) {
        serial_puts("[acpi] ACPI belum siap / gak ada DSDT\n");
        return false;
    }

    uint16_t typa = 0, typb = 0;
    if (!find_sleep_type(g_dsdt_body, g_dsdt_len, state_name, &typa, &typb)) {
        serial_puts("[acpi] state gak didukung firmware (pola gak ketemu di DSDT): ");
        serial_puts(state_name); serial_puts("\n");
        return false;
    }

    serial_puts("[acpi] masuk state "); serial_puts(state_name);
    serial_puts(" slp_typa="); serial_put_uint64(typa); serial_puts("\n");

    /* PERINGATAN: baris di bawah ini BENERAN memicu transisi hardware
     * (CPU akan berhenti sampai event wake terjadi, mis. tombol power).
     * JANGAN dipanggil dari self-test/boot otomatis — cuma dari perintah
     * eksplisit pengguna (shell "sleep"/"hibernate"). */
    outw((uint16_t)g_pm1a_cnt, (uint16_t)(typa | SLP_EN));
    if (g_pm1b_cnt) outw((uint16_t)g_pm1b_cnt, (uint16_t)(typb | SLP_EN));

    return true;
}

void acpi_shutdown(void) {
    if (g_ready && g_pm1a_cnt) {
        outw((uint16_t)g_pm1a_cnt, (uint16_t)(g_slp_typa | SLP_EN));
        if (g_pm1b_cnt) outw((uint16_t)g_pm1b_cnt, (uint16_t)(g_slp_typb | SLP_EN));
    }
    // fallback: port QEMU khusus (isa-debug-exit / oldstyle) kalo ACPI gak jalan
    outw(0x604, 0x2000);
    outw(0xB004, 0x2000);
    serial_puts("[acpi] shutdown gagal total, halt manual\n");
    __asm__ __volatile__("cli; hlt");
}

void acpi_reboot(void) {
    outb(0x64, 0xFE); // reset lewat keyboard controller (8042), universal
    __asm__ __volatile__("cli; hlt");
}
