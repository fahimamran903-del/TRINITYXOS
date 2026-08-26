/* ATA PIO, primary bus, master drive. Cukup buat baca/tulis disk lewat
 * polling — bukan DMA/AHCI, tapi kerja dan gampang di-debug. */
#include "ata.h"
#include "../../include/serial.h"
#include <stddef.h>

#define ATA_DATA        0x1F0
#define ATA_ERROR       0x1F1
#define ATA_SECCOUNT    0x1F2
#define ATA_LBA_LO      0x1F3
#define ATA_LBA_MID     0x1F4
#define ATA_LBA_HI      0x1F5
#define ATA_DRIVE       0x1F6
#define ATA_STATUS      0x1F7
#define ATA_COMMAND     0x1F7

#define ATA_CMD_READ    0x20
#define ATA_CMD_WRITE   0x30
#define ATA_CMD_IDENT   0xEC

#define ATA_SR_BSY  0x80
#define ATA_SR_DRQ  0x08
#define ATA_SR_ERR  0x01

static inline void outb(uint16_t p, uint8_t v) { __asm__ __volatile__("outb %0,%1"::"a"(v),"Nd"(p)); }
static inline uint8_t inb(uint16_t p) { uint8_t r; __asm__ __volatile__("inb %1,%0":"=a"(r):"Nd"(p)); return r; }
static inline uint16_t inw(uint16_t p) { uint16_t r; __asm__ __volatile__("inw %1,%0":"=a"(r):"Nd"(p)); return r; }
static inline void outw(uint16_t p, uint16_t v) { __asm__ __volatile__("outw %0,%1"::"a"(v),"Nd"(p)); }

static bool g_present = false;

static int wait_ready(void) {
    for (int i = 0; i < 100000; i++) {
        uint8_t st = inb(ATA_STATUS);
        if (st & ATA_SR_ERR) return -1;
        if (!(st & ATA_SR_BSY) && (st & ATA_SR_DRQ)) return 0;
    }
    return -1;
}

bool ata_init(void) {
    outb(ATA_DRIVE, 0xA0); // master
    outb(ATA_SECCOUNT, 0); outb(ATA_LBA_LO, 0); outb(ATA_LBA_MID, 0); outb(ATA_LBA_HI, 0);
    outb(ATA_COMMAND, ATA_CMD_IDENT);

    uint8_t st = inb(ATA_STATUS);
    if (st == 0) { serial_puts("[ata] tidak ada drive di primary master\n"); return false; }

    for (int i = 0; i < 100000; i++) {
        st = inb(ATA_STATUS);
        if (!(st & ATA_SR_BSY)) break;
    }
    if (inb(ATA_LBA_MID) || inb(ATA_LBA_HI)) { serial_puts("[ata] bukan ATA drive standar\n"); return false; }

    if (wait_ready() != 0) { serial_puts("[ata] identify gagal\n"); return false; }
    uint16_t ident[256];
    for (int i = 0; i < 256; i++) ident[i] = inw(ATA_DATA);

    g_present = true;
    serial_puts("[ata] drive terdeteksi, sektor total (lo32)="); 
    uint32_t sectors = ((uint32_t)ident[61] << 16) | ident[60];
    serial_put_uint64(sectors);
    serial_puts("\n");
    return true;
}

int ata_read_sectors(uint32_t lba, uint8_t count, void *buf) {
    if (!g_present) return -1;
    uint16_t *out = (uint16_t*)buf;

    outb(ATA_DRIVE, (uint8_t)(0xE0 | ((lba >> 24) & 0x0F)));
    outb(ATA_SECCOUNT, count);
    outb(ATA_LBA_LO, (uint8_t)(lba & 0xFF));
    outb(ATA_LBA_MID, (uint8_t)((lba >> 8) & 0xFF));
    outb(ATA_LBA_HI, (uint8_t)((lba >> 16) & 0xFF));
    outb(ATA_COMMAND, ATA_CMD_READ);

    for (int s = 0; s < count; s++) {
        if (wait_ready() != 0) return -1;
        for (int i = 0; i < 256; i++) out[s * 256 + i] = inw(ATA_DATA);
    }
    return 0;
}

int ata_write_sectors(uint32_t lba, uint8_t count, const void *buf) {
    if (!g_present) return -1;
    const uint16_t *in = (const uint16_t*)buf;

    outb(ATA_DRIVE, (uint8_t)(0xE0 | ((lba >> 24) & 0x0F)));
    outb(ATA_SECCOUNT, count);
    outb(ATA_LBA_LO, (uint8_t)(lba & 0xFF));
    outb(ATA_LBA_MID, (uint8_t)((lba >> 8) & 0xFF));
    outb(ATA_LBA_HI, (uint8_t)((lba >> 16) & 0xFF));
    outb(ATA_COMMAND, ATA_CMD_WRITE);

    for (int s = 0; s < count; s++) {
        if (wait_ready() != 0) return -1;
        for (int i = 0; i < 256; i++) outw(ATA_DATA, in[s * 256 + i]);
    }
    return 0;
}
