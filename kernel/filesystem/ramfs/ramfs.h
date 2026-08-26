/*
 * TRINITY-X KERNEL PROJECT
 * kernel/filesystem/ramfs/ramfs.h
 *
 * RAMFS adalah filesystem backend PERTAMA yang mengisi vfs_node_ops_t dari
 * kernel/filesystem/vfs/vfs.h. Semua isinya hidup di kernel heap (kmalloc/
 * kfree) — hilang saat reboot, tidak ada backing storage.
 *
 * REVISI (Hari 3, hasil review):
 *  - ramfs_op_create()/ramfs_op_unlink() sekarang mengisi vfs_node_ops_t
 *    (mkdir/create sudah ada sebelumnya sebagai mkdir; unlink BARU) —
 *    sehingga vfs_mkdir()/vfs_create()/vfs_unlink() generic di vfs.c bisa
 *    dipakai tanpa VFS perlu tahu ini RAMFS.
 *  - unlink() benar-benar membebaskan (kfree) ramfs_node_t, vfs_node_t, dan
 *    buffer data file (jika ada) — pasangan create()/destroy() (review
 *    poin #4, sebelumnya TIDAK ADA cara membebaskan node RAMFS sama sekali,
 *    kebocoran memori struktural untuk siapapun yang bikin lalu hapus file
 *    berulang kali).
 *  - Seluruh mutasi/pembacaan struktur pohon RAMFS sekarang dilindungi
 *    g_ramfs_rwlock (kernel/include/rwlock.h): baca (finddir/readdir/read)
 *    pakai read-lock (boleh bersamaan), tulis (mkdir/create/unlink/write)
 *    pakai write-lock (eksklusif).
 */

#ifndef TRINITYX_RAMFS_H
#define TRINITYX_RAMFS_H

#include "../vfs/vfs.h"

/* Buat root filesystem RAMFS baru (satu direktori root kosong) dan
 * kembalikan node-nya sebagai vfs_node_t* generic, siap didaftarkan lewat
 * vfs_mount("/", root). Dipanggil sekali saat boot. */
vfs_node_t *ramfs_init(void);

/* Buat sub-direktori baru bernama 'name' langsung di bawah 'parent'.
 * 'parent' harus berupa direktori RAMFS (hasil ramfs_init() atau
 * ramfs_mkdir() sebelumnya). Return node direktori baru, atau NULL jika
 * 'parent' bukan direktori, nama sudah dipakai, atau kmalloc gagal.
 *
 * Fungsi convenience ini dipertahankan untuk dipanggil langsung dari
 * kernel space (self-test, driver awal) TANPA lewat resolusi path VFS;
 * juga dipasang sebagai vfs_node_ops_t::mkdir untuk dipanggil generic
 * lewat vfs_mkdir(). */
vfs_node_t *ramfs_mkdir(vfs_node_t *parent, const char *name);

/* Buat file kosong baru bernama 'name' langsung di bawah direktori
 * 'parent'. Return node file baru, atau NULL dengan kondisi gagal yang
 * sama seperti ramfs_mkdir(). Dipasang sebagai vfs_node_ops_t::create. */
vfs_node_t *ramfs_touch(vfs_node_t *parent, const char *name);

/* TAMBAHAN (Hari 3): hapus child bernama 'name' dari direktori 'parent'
 * (file ATAU direktori KOSONG), membebaskan seluruh memori terkait node
 * tsb (ramfs_node_t, vfs_node_t, buffer data file jika ada). Return 0
 * sukses, -ENOENT tidak ditemukan, -ENOTEMPTY direktori tidak kosong,
 * -ENOTDIR 'parent' bukan direktori. Dipasang sebagai
 * vfs_node_ops_t::unlink. */
int ramfs_unlink(vfs_node_t *parent, const char *name);

/* Cetak isi direktori 'dir' ke serial, satu entry per baris, menandai
 * direktori dengan '/' di akhir nama (mirip "ls -F" ringkas). Tidak
 * melakukan apapun (selain pesan error) jika 'dir' bukan direktori. */
void ramfs_ls(vfs_node_t *dir);

/* Cetak seluruh isi file 'file' ke serial apa adanya (tanpa newline
 * tambahan di akhir). Tidak melakukan apapun (selain pesan error) jika
 * 'file' bukan file biasa. */
void ramfs_cat(vfs_node_t *file);

/* Self-test: bangun root RAMFS lepas (tidak lewat vfs_mount, supaya tidak
 * bentrok dengan root yang sudah dipasang vfs_self_test()), buat struktur
 * kecil "/docs/readme.txt" langsung lewat pointer vfs_node_t (bukan lewat
 * VFS path), isi filenya, lalu panggil ramfs_ls()/ramfs_cat() untuk
 * membuktikan keduanya benar-benar membaca struktur in-memory yang sama.
 * Juga menguji ramfs_unlink() (review poin memory-leak). Return true jika
 * lolos; mencetak "RAMFS Stable" ke serial saat lolos. */
bool ramfs_self_test(void);

#endif /* TRINITYX_RAMFS_H */
