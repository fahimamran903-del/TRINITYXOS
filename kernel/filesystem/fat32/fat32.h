#ifndef TRINITYX_FAT32_H
#define TRINITYX_FAT32_H
#include "../vfs/vfs.h"

/* Baca boot sector dari disk (lewat ata_read_sectors), siapkan layout FAT32,
 * kembalikan vfs_node_t root direktori. NULL kalau bukan FAT32 valid atau
 * tidak ada disk. Read-only untuk sekarang. */
vfs_node_t *fat32_mount(void);

/* B12 FIX: Bebaskan node hasil fat32_mount()/scan_dir()/readdir()/finddir().
 *
 * Sebelumnya make_node() meng-allokasi dua struct (fat32_node_t untuk
 * fs_data, dan vfs_node_t untuk node generic) tapi tidak ada counterpart
 * free-nya. Akibatnya setiap readdir()/finddir() yang sukses, tapi node
 * tidak dipakai lagi (mis. caller hanya ambil metadata lalu buang node),
 * bocor 2 * kmalloc — bisa ratusan byte per file dalam satu listing
 * direktori besar.
 *
 * Penting: JANGAN panggil ini untuk node yang masih dipegang VFS sebagai
 * anak dari pohon path resolution (vfs_resolve_path meng-cache parent
 * sampai path selesai di-resolve). Hanya panggil untuk node transient
 * (mis. node hasil readdir yang langsung dipakai untuk stat() lalu
 * dibuang).
 *
 * Aman memanggil dengan NULL — return tanpa aksi. */
void fat32_free_node(vfs_node_t *node);

#endif
