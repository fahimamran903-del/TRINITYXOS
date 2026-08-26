/* FAT32 read-only. Baca boot sector, susun 8.3 nama file, jalan lewat
 * cluster chain di FAT table. Tidak dukung Long File Name, tidak dukung
 * tulis — cukup buat baca file dari disk nyata. */
#include "fat32.h"
#include "../../drivers/storage/ata.h"
#include "../../include/memory.h"
#include "../../include/string.h"
#include "../../include/serial.h"
#include "../../include/errno.h"

#define SECTOR_SIZE 512

typedef struct {
    uint32_t reserved_sectors;
    uint32_t sectors_per_fat;
    uint32_t num_fats;
    uint32_t sectors_per_cluster;
    uint32_t root_cluster;
    uint32_t fat_start_lba;
    uint32_t data_start_lba;
    uint32_t bytes_per_cluster;
} fat32_fs_t;

typedef struct {
    uint32_t cluster;
    uint32_t size;
    bool is_dir;
} fat32_node_t;

static fat32_fs_t g_fs;
static bool g_mounted = false;

static int64_t fat32_op_read(vfs_node_t *node, uint64_t offset, uint64_t size, uint8_t *buffer);
static vfs_node_t *fat32_op_readdir(vfs_node_t *node, uint64_t index);
static vfs_node_t *fat32_op_finddir(vfs_node_t *node, const char *name);

static vfs_node_ops_t g_fat32_ops = {
    .read = fat32_op_read,
    .readdir = fat32_op_readdir,
    .finddir = fat32_op_finddir,
    .release = fat32_free_node,
};

static uint32_t fat_next_cluster(uint32_t cluster) {
    uint32_t fat_offset = cluster * 4;
    uint32_t sector = g_fs.fat_start_lba + (fat_offset / SECTOR_SIZE);
    uint32_t off = fat_offset % SECTOR_SIZE;

    uint8_t buf[SECTOR_SIZE];
    if (ata_read_sectors(sector, 1, buf) != 0) return 0x0FFFFFFF;
    uint32_t val = *(uint32_t*)(buf + off) & 0x0FFFFFFF;
    return val;
}

static uint32_t cluster_to_lba(uint32_t cluster) {
    return g_fs.data_start_lba + (cluster - 2) * g_fs.sectors_per_cluster;
}

/* Salin nama 8.3 (11 byte, spasi-padded) jadi string biasa "NAME.EXT". */
static void format_83_name(const uint8_t *raw, char *out) {
    int p = 0;
    for (int i = 0; i < 8 && raw[i] != ' '; i++) {
        out[p++] = (char)((i == 0 && raw[i] == 0x05) ? 0xE5 : raw[i]);
    }
    if (raw[8] != ' ') {
        out[p++] = '.';
        for (int i = 8; i < 11 && raw[i] != ' '; i++) out[p++] = (char)raw[i];
    }
    out[p] = '\0';
}

static vfs_node_t *make_node(const char *name, uint32_t cluster, uint32_t size, bool is_dir, vfs_node_t *parent) {
    fat32_node_t *fn = (fat32_node_t*)kmalloc(sizeof(fat32_node_t));
    if (!fn) return NULL;
    fn->cluster = cluster; fn->size = size; fn->is_dir = is_dir;

    vfs_node_t *vn = (vfs_node_t*)kmalloc(sizeof(vfs_node_t));
    if (!vn) { kfree(fn); return NULL; }
    memset(vn, 0, sizeof(vfs_node_t));
    strncpy(vn->name, name, VFS_MAX_NAME - 1);
    vn->type = is_dir ? VFS_TYPE_DIRECTORY : VFS_TYPE_FILE;
    vn->length = size;
    vn->ops = &g_fat32_ops;
    vn->fs_data = fn;
    vn->parent = parent;
    vn->transient = true;
    return vn;
}

/* B12 FIX: counterpart dari make_node() — bebaskan kedua alokasi.
 * Lihat deklarasi di fat32.h. */
void fat32_free_node(vfs_node_t *node) {
    if (!node) return;
    /* Bebasin fs_data (fat32_node_t*) dulu, baru node-nya.
     * Aman kalau fs_data NULL — kfree menangani NULL. */
    if (node->fs_data) {
        kfree(node->fs_data);
        node->fs_data = NULL;
    }
    kfree(node);
}

static int ci_strcmp(const char *a, const char *b) {
    while (*a && *b) {
        char ca = (*a >= 'a' && *a <= 'z') ? (char)(*a - 32) : *a;
        char cb = (*b >= 'a' && *b <= 'z') ? (char)(*b - 32) : *b;
        if (ca != cb) return ca - cb;
        a++; b++;
    }
    return *a - *b;
}

/* Cari entry ke-'want_index' (utk readdir) ATAU entry bernama 'want_name'
 * (utk finddir) di dalam direktori 'dir_node'. Salah satu mode: kalau
 * want_name != NULL dipakai mode cari-nama, kalau tidak dipakai mode index. */
static vfs_node_t *scan_dir(vfs_node_t *dir_node, const char *want_name, uint64_t want_index) {
    fat32_node_t *dn = (fat32_node_t*)dir_node->fs_data;
    uint32_t cluster = dn->cluster;
    uint8_t buf[SECTOR_SIZE];
    uint64_t seen = 0;

    while (cluster < 0x0FFFFFF8 && cluster >= 2) {
        uint32_t lba = cluster_to_lba(cluster);
        for (uint32_t s = 0; s < g_fs.sectors_per_cluster; s++) {
            if (ata_read_sectors(lba + s, 1, buf) != 0) return NULL;
            for (int e = 0; e < SECTOR_SIZE / 32; e++) {
                uint8_t *ent = buf + e * 32;
                if (ent[0] == 0x00) return NULL;         // akhir direktori
                if (ent[0] == 0xE5) continue;              // dihapus
                if (ent[11] == 0x0F) continue;              // LFN entry, skip
                if (ent[11] & 0x08) continue;               // volume label
                if (ent[11] & 0xC0) continue;               // bit atribut reserved

                char name[13];
                format_83_name(ent, name);
                if (name[0] == '\0') continue;

                uint32_t clus = ((uint32_t)(ent[20] | (ent[21] << 8)) << 16) |
                                (ent[26] | (ent[27] << 8));
                clus &= 0x0FFFFFFF;
                uint32_t size = *(uint32_t*)(ent + 28);
                bool is_dir = (ent[11] & 0x10) != 0;
                if ((is_dir || size != 0) &&
                    (clus < 2 || clus >= 0x0FFFFFF8)) continue;

                if (want_name) {
                    if (ci_strcmp(name, want_name) != 0) continue;
                } else {
                    if (seen++ != want_index) continue;
                }

                return make_node(name, clus, size, is_dir, dir_node);
            }
        }
        cluster = fat_next_cluster(cluster);
    }
    return NULL;
}

static vfs_node_t *fat32_op_finddir(vfs_node_t *node, const char *name) {
    if (!node || node->type != VFS_TYPE_DIRECTORY) return NULL;
    return scan_dir(node, name, 0);
}

static vfs_node_t *fat32_op_readdir(vfs_node_t *node, uint64_t index) {
    if (!node || node->type != VFS_TYPE_DIRECTORY) return NULL;
    return scan_dir(node, NULL, index);
}

static int64_t fat32_op_read(vfs_node_t *node, uint64_t offset, uint64_t size, uint8_t *buffer) {
    if (!node || node->type != VFS_TYPE_FILE) return -EINVAL;
    fat32_node_t *fn = (fat32_node_t*)node->fs_data;
    if (offset >= fn->size) return 0;

    uint64_t to_read = size;
    if (offset + to_read > fn->size) to_read = fn->size - offset;

    uint64_t cluster_index = offset / g_fs.bytes_per_cluster;
    uint64_t cluster_offset = offset % g_fs.bytes_per_cluster;

    uint32_t cluster = fn->cluster;
    for (uint64_t i = 0; i < cluster_index; i++) cluster = fat_next_cluster(cluster);

    uint64_t done = 0;
    uint8_t sector_buf[SECTOR_SIZE];
    while (done < to_read && cluster < 0x0FFFFFF8 && cluster >= 2) {
        uint32_t lba = cluster_to_lba(cluster);
        for (uint32_t s = 0; s < g_fs.sectors_per_cluster && done < to_read; s++) {
            if (ata_read_sectors(lba + s, 1, sector_buf) != 0) return (int64_t)done;
            uint64_t sector_off = (s * SECTOR_SIZE >= cluster_offset) ? 0 : cluster_offset - s * SECTOR_SIZE;
            for (uint64_t b = sector_off; b < SECTOR_SIZE && done < to_read; b++) {
                buffer[done++] = sector_buf[b];
            }
        }
        cluster_offset = 0;
        cluster = fat_next_cluster(cluster);
    }
    return (int64_t)done;
}

vfs_node_t *fat32_mount(void) {
    if (!ata_init()) { serial_puts("[fat32] tidak ada disk\n"); return NULL; }

    uint8_t boot[SECTOR_SIZE];
    if (ata_read_sectors(0, 1, boot) != 0) { serial_puts("[fat32] gagal baca boot sector\n"); return NULL; }

    if (boot[510] != 0x55 || boot[511] != 0xAA) { serial_puts("[fat32] signature boot sector salah\n"); return NULL; }

    uint16_t bytes_per_sector = *(uint16_t*)(boot + 11);
    if (bytes_per_sector != SECTOR_SIZE) { serial_puts("[fat32] ukuran sektor bukan 512, tidak didukung\n"); return NULL; }

    g_fs.sectors_per_cluster = boot[13];
    g_fs.reserved_sectors = *(uint16_t*)(boot + 14);
    g_fs.num_fats = boot[16];
    uint32_t sectors_per_fat16 = *(uint16_t*)(boot + 22);
    g_fs.sectors_per_fat = sectors_per_fat16 ? sectors_per_fat16 : *(uint32_t*)(boot + 36);
    g_fs.root_cluster = *(uint32_t*)(boot + 44) & 0x0FFFFFFF;

    if (g_fs.sectors_per_cluster == 0 ||
        (g_fs.sectors_per_cluster & (g_fs.sectors_per_cluster - 1)) != 0 ||
        g_fs.sectors_per_cluster > 128 ||
        g_fs.reserved_sectors == 0 ||
        g_fs.num_fats == 0 ||
        g_fs.sectors_per_fat == 0 ||
        g_fs.root_cluster < 2 ||
        g_fs.root_cluster >= 0x0FFFFFF8) {
        serial_puts("[fat32] BPB tidak valid (kemungkinan FAT12/16, bukan FAT32)\n");
        return NULL;
    }

    g_fs.fat_start_lba = g_fs.reserved_sectors;
    g_fs.data_start_lba = g_fs.reserved_sectors + g_fs.num_fats * g_fs.sectors_per_fat;
    g_fs.bytes_per_cluster = g_fs.sectors_per_cluster * SECTOR_SIZE;
    g_mounted = true;

    serial_puts("[fat32] mount ok, root_cluster="); serial_put_uint64(g_fs.root_cluster);
    serial_puts(" sectors_per_cluster="); serial_put_uint64(g_fs.sectors_per_cluster);
    serial_puts("\n");

    vfs_node_t *root = make_node("/", g_fs.root_cluster, 0, true, NULL);
    if (root) root->transient = false;
    return root;
}
