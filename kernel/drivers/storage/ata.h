#ifndef TRINITYX_ATA_H
#define TRINITYX_ATA_H
#include <stdint.h>
#include <stdbool.h>

bool ata_init(void); // deteksi disk primary master, return true kalau ada
int ata_read_sectors(uint32_t lba, uint8_t count, void *buf);
int ata_write_sectors(uint32_t lba, uint8_t count, const void *buf);

#endif
