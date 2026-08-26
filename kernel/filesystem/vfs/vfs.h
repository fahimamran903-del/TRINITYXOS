/*
 * TRINITY-X KERNEL PROJECT
 * kernel/filesystem/vfs/vfs.h
 *
 * Lapisan abstraksi filesystem: sebuah "generic node" (vfs_node_t) dengan
 * tabel fungsi (vfs_node_ops_t) yang bisa diimplementasikan oleh filesystem
 * backend apapun (RAMFS sekarang, FAT32/EXT2 nanti) tanpa VFS ataupun
 * pemanggilnya perlu tahu detail masing-masing backend — TIDAK ADA DAN
 * TIDAK BOLEH ADA percabangan gaya "if (fs == FAT32)" di manapun; semua
 * dispatch lewat node->ops->(fungsi).
 *
 * REVISI (Hari 3, hasil review):
 *  1. VFS modular: mkdir()/unlink() sekarang bagian dari vfs_node_ops_t
 *     (sebelumnya cuma read/write/open/close/readdir/finddir — mkdir/touch
 *     RAMFS dipanggil langsung, melewati VFS). stat() TIDAK perlu jadi op
 *     backend karena vfs_node_t sudah generic menyimpan type & length.
 *  2. File descriptor sekarang PER-PROSES (lihat kernel/process/process.h:
 *     pcb_t::fd_table), bukan tabel global. vfs_open/close/read/write
 *     sekarang menerima pcb_t* eksplisit sebagai pemilik fd — tidak ada
 *     state proses tersembunyi. Untuk kode yang berjalan langsung dari
 *     kernel_main.c (belum ada proses user sungguhan yang di-schedule),
 *     pakai process_get_kernel_task() sebagai pemiliknya.
 *  3. Locking: g_vfs_lock (mutex_t) melindungi mount table & resolusi path.
 *  4. Error code: SEMUA fungsi di sini sekarang mengembalikan 0 atau
 *     positif untuk sukses, dan NEGATIF -errno (lihat kernel/include/errno.h)
 *     untuk gagal — BUKAN -1 generik lagi. Pemanggil bisa membedakan
 *     ENOENT vs ENOMEM vs EINVAL, dst.
 *  5. Path parser sekarang menangani "." (tetap di tempat), ".." (naik ke
 *     parent; di root, ".." tetap di root), dan "//" ganda (dilewati).
 *  6. Mount table: lihat vfs_bootstrap_standard_dirs() — membuat struktur
 *     direktori standar (/boot /home /dev /proc /sys /mnt) di root.
 *
 * BELUM ADA (jujur): symlink, permission/ACL, hard link, mount filesystem
 * BERBEDA pada titik selain "/" (struktur list vfs_mount_t sudah disiapkan
 * tapi resolve_path saat ini masih hanya benar-benar memakai satu root).
 */

#ifndef TRINITYX_VFS_H
#define TRINITYX_VFS_H

#include <stdint.h>
#include <stdbool.h>

struct process_control_block; /* forward decl pcb_t, hindari include process.h di sini */
typedef struct process_control_block pcb_t;

#define VFS_MAX_NAME        64
#define VFS_MAX_PATH        256

/* Tipe node generic. Filesystem backend memetakan tipe nativenya ke sini. */
typedef enum {
    VFS_TYPE_FILE = 1,
    VFS_TYPE_DIRECTORY = 2
} vfs_node_type_t;

struct vfs_node;

/*
 * Tabel operasi yang diisi oleh filesystem backend. Semua pointer boleh
 * NULL jika operasi tsb tidak didukung backend tsb (mis. write pada
 * filesystem read-only seperti FAT32 minimal nanti) — vfs_* akan
 * mengembalikan -ENOSYS alih-alih crash saat memanggil pointer NULL.
 */
typedef struct vfs_node_ops {
    /* Baca 'size' byte mulai dari 'offset' ke 'buffer'. Return jumlah byte
     * yang benar-benar terbaca (>=0), atau -errno saat gagal. */
    int64_t (*read)(struct vfs_node *node, uint64_t offset, uint64_t size, uint8_t *buffer);

    /* Tulis 'size' byte dari 'buffer' mulai 'offset'. Return jumlah byte
     * yang benar-benar tertulis (>=0), atau -errno saat gagal / read-only. */
    int64_t (*write)(struct vfs_node *node, uint64_t offset, uint64_t size, const uint8_t *buffer);

    /* Dipanggil saat vfs_open() berhasil menemukan node ini. Opsional. */
    int (*open)(struct vfs_node *node);

    /* Dipanggil saat vfs_close(). Opsional. */
    int (*close)(struct vfs_node *node);

    /* Kembalikan entry ke-'index' di dalam direktori 'node' (0-based),
     * atau NULL jika index di luar jumlah entry. Hanya berlaku untuk
     * node bertipe VFS_TYPE_DIRECTORY. */
    struct vfs_node *(*readdir)(struct vfs_node *node, uint64_t index);

    /* Cari child bernama 'name' langsung di bawah direktori 'node'.
     * NULL jika tidak ditemukan. Dipakai internal oleh resolusi path. */
    struct vfs_node *(*finddir)(struct vfs_node *node, const char *name);

    /* TAMBAHAN (Hari 3): buat sub-direktori baru bernama 'name' di bawah
     * 'parent'. Return node baru, atau NULL jika gagal (nama dipakai,
     * parent bukan direktori, kmalloc gagal, dst — lihat vfs_mkdir()
     * untuk error code spesifiknya). */
    struct vfs_node *(*mkdir)(struct vfs_node *parent, const char *name);

    /* TAMBAHAN (Hari 3): buat file kosong baru bernama 'name'. Sama seperti
     * mkdir tapi untuk VFS_TYPE_FILE. */
    struct vfs_node *(*create)(struct vfs_node *parent, const char *name);

    /* TAMBAHAN (Hari 3): hapus child bernama 'name' dari 'parent'
     * (file ATAU direktori kosong). Return 0 sukses, -errno saat gagal
     * (mis. -ENOENT tidak ada, -ENOTEMPTY direktori tidak kosong). */
    int (*unlink)(struct vfs_node *parent, const char *name);

    /* Lepaskan node transient yang dibuat backend saat finddir/readdir. */
    void (*release)(struct vfs_node *node);
} vfs_node_ops_t;

/* Representasi generic satu file/direktori, terlepas dari filesystem
 * backend-nya. 'fs_data' adalah pointer opaque milik backend (mis.
 * ramfs_node_t*) yang dipakai sendiri oleh implementasi ops di atas. */
typedef struct vfs_node {
    char name[VFS_MAX_NAME];
    vfs_node_type_t type;
    uint64_t length;           /* ukuran file dalam byte (0 untuk direktori) */
    vfs_node_ops_t *ops;
    void *fs_data;
    struct vfs_node *parent;
    bool transient;
    bool owns_parent;
} vfs_node_t;

/* Hasil vfs_stat(): metadata generic sebuah node, tidak butuh op backend
 * khusus karena semua informasinya sudah ada di vfs_node_t itu sendiri. */
typedef struct {
    vfs_node_type_t type;
    uint64_t size;
} vfs_stat_t;

/* Titik mount. Saat ini VFS hanya benar-benar memakai satu root aktif
 * (g_vfs_root, diisi oleh mount pada path "/"), tapi struktur list ini
 * sengaja disiapkan agar penambahan multi-mount nanti tidak perlu
 * mengubah tanda tangan fungsi publik. */
typedef struct vfs_mount {
    char mount_point[VFS_MAX_NAME];
    vfs_node_t *root;
    struct vfs_mount *next;
} vfs_mount_t;

/* =========================================================================
 * API Publik — semua fungsi mengembalikan 0/positif = sukses, -errno = gagal
 * (lihat kernel/include/errno.h), KECUALI yang secara eksplisit dicatat
 * mengembalikan pointer (NULL = gagal).
 * ========================================================================= */

/* Daftarkan 'root_node' sebagai root filesystem pada 'mount_point'.
 * Untuk sekarang hanya mount_point == "/" yang benar-benar dipakai untuk
 * resolusi path (lihat catatan di vfs.c). Return 0 sukses, -EINVAL
 * parameter tidak valid, -ENOSPC tabel mount penuh. */
int vfs_mount(const char *mount_point, vfs_node_t *root_node);

/* Buka 'path' (absolut, dipisah '/', mendukung "." ".." dan "//" ganda)
 * atas nama proses 'proc', return file descriptor (>= 0, LOKAL terhadap
 * 'proc' — lihat kernel/process/process.h) atau -errno saat gagal
 * (-ENOENT path tidak ada, -EMFILE tabel fd proses penuh). */
int vfs_open(pcb_t *proc, const char *path);

/* Tutup file descriptor 'fd' milik proses 'proc'. Return 0 sukses,
 * -EBADF jika fd tidak valid untuk proses tsb. */
int vfs_close(pcb_t *proc, int fd);

/* Baca sampai 'size' byte dari posisi baca saat ini (fd punya offset
 * internal per-proses yang otomatis maju). Return jumlah byte terbaca
 * (>=0, bisa < size jika mencapai akhir file), atau -errno saat gagal. */
int64_t vfs_read(pcb_t *proc, int fd, uint64_t size, uint8_t *buffer);

/* Tulis sampai 'size' byte ke posisi tulis saat ini. Return jumlah byte
 * tertulis (>=0), atau -errno saat gagal / backend read-only. */
int64_t vfs_write(pcb_t *proc, int fd, uint64_t size, const uint8_t *buffer);

/* Cari node (file ATAU direktori) pada 'path' tanpa membuka file
 * descriptor. Return NULL jika tidak ditemukan/path tidak valid. */
vfs_node_t *vfs_resolve_path(const char *path);

/* Lepaskan hasil resolve/readdir yang ditandai transient oleh backend. */
void vfs_release_node(vfs_node_t *node);

/* TAMBAHAN (Hari 3): buat direktori baru di 'path' (mis. "/home/user").
 * Parent dari komponen terakhir HARUS sudah ada. Return 0 sukses, -ENOENT
 * parent tidak ada, -ENOTDIR parent bukan direktori, -EEXIST nama sudah
 * dipakai, -ENOMEM alokasi gagal. */
int vfs_mkdir(const char *path);

/* TAMBAHAN (Hari 3): buat file kosong baru di 'path'. Kondisi error sama
 * seperti vfs_mkdir(). */
int vfs_create(const char *path);

/* TAMBAHAN (Hari 3): hapus file/direktori kosong di 'path'. Return 0
 * sukses, -ENOENT tidak ada, -ENOTEMPTY direktori tidak kosong. */
int vfs_unlink(const char *path);

/* TAMBAHAN (Hari 3): ambil metadata node di 'path' tanpa membukanya.
 * Return 0 sukses (out diisi), -ENOENT jika path tidak ditemukan. */
int vfs_stat(const char *path, vfs_stat_t *out);

/* TAMBAHAN (Hari 3): buat struktur direktori standar (/boot /home /dev
 * /proc /sys /mnt) di root yang sedang aktif. JUJUR: ini semua masih
 * direktori RAMFS biasa di bawah SATU root yang sama, BUKAN mount
 * filesystem terpisah (belum ada FAT32/EXT2/dll untuk benar-benar di-mount
 * di sana) — tapi tata letaknya sudah sesuai target akhir sehingga kode
 * yang bergantung pada path-path ini tidak perlu berubah nanti. Return 0
 * jika semua berhasil dibuat (atau sudah ada sebelumnya), -errno pertama
 * yang gagal. */
int vfs_bootstrap_standard_dirs(void);

/* Self-test: mount RAMFS, lalu latih vfs_open/read/write/close lewat file
 * kecil untuk membuktikan seluruh jalur VFS -> RAMFS benar-benar
 * tersambung end-to-end (bukan cuma dikompilasi). Return true jika lolos;
 * mencetak "VFS Stable" ke serial saat lolos, mirip pola
 * memory_manager_self_test(). */
bool vfs_self_test(void);

#endif /* TRINITYX_VFS_H */
