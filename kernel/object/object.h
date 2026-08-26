/* TRINITY-X — kernel/object/object.h
 *
 * Object Manager minimal, gaya Windows OBJECT_HEADER / Linux kobject:
 * satu struct dasar (object_t) di-EMBED sebagai FIELD PERTAMA di setiap
 * struct kernel yang butuh lifecycle standar (refcount + destroy) —
 * Process (pcb_t), Thread, File (vfs_file_t), Socket, Driver nantinya.
 *
 * Karena object_t adalah field PERTAMA, pointer ke struct pembungkus
 * (mis. pcb_t*) valid juga di-cast langsung ke object_t* (dan sebaliknya)
 * — pola "poor man's inheritance" standar C, sama seperti Linux kobject.
 *
 * JUJUR: belum ada namespace hierarkis gaya Windows Object Manager
 * (\Device\, \??\, dst) atau handle table per-proses — object_registry
 * di sini baru pencarian linear datar berdasarkan nama, untuk
 * debug/introspeksi ("apa saja object yang hidup sekarang"), BUKAN
 * mekanisme keamanan/izin akses. Integrasi ke pcb_t/vfs_file_t sebagai
 * field pertama juga BELUM dilakukan (assign_pcb_t/vfs_file_t tetap
 * seperti sebelumnya) — itu perubahan struct yang lebih luas, dicatat
 * sebagai langkah lanjutan di ROADMAP.md, bukan diklaim selesai di sini.
 */
#ifndef TRINITYX_OBJECT_H
#define TRINITYX_OBJECT_H

#include <stdint.h>
#include <stdbool.h>

#define OBJECT_NAME_MAX 32

typedef enum {
    OBJECT_TYPE_GENERIC = 0,
    OBJECT_TYPE_PROCESS,
    OBJECT_TYPE_THREAD,
    OBJECT_TYPE_FILE,
    OBJECT_TYPE_SOCKET,
    OBJECT_TYPE_DRIVER,
} object_type_t;

struct object;

/* Dipanggil TEPAT SEKALI saat refcount object mencapai 0 (lihat
 * object_release()). Boleh NULL jika object tidak butuh cleanup khusus
 * (mis. kmalloc/kfree pada object_t itu sendiri sudah cukup — lihat
 * object_destroy_default() di object.c). Callback TIDAK boleh
 * mem-kfree(object) itu sendiri jika object dialokasikan sebagai bagian
 * dari struct yang lebih besar (embedded) — hanya lepaskan resource
 * TAMBAHAN yang dipegang object itu (mis. buffer file, koneksi socket). */
typedef void (*object_destroy_fn)(struct object *obj);

typedef struct object {
    object_type_t type;
    char name[OBJECT_NAME_MAX]; /* boleh string kosong -- lihat object_registry hanya mencatat yang diberi nama */
    volatile int32_t refcount;   /* mulai dari 1 saat object_init() (pemilik pertama) */
    object_destroy_fn destroy;   /* dipanggil sekali saat refcount -> 0, boleh NULL */
    struct object *registry_next; /* internal: linked-list object_registry, jangan disentuh pemanggil */
} object_t;

/* Inisialisasi object_t YANG SUDAH DIALOKASIKAN (biasanya sebagai field
 * pertama struct lain, mis. `pcb_t` nanti) -- TIDAK mengalokasikan
 * apapun sendiri. refcount diset ke 1. 'name' boleh NULL (disamakan
 * dengan string kosong, tidak masuk object_registry lewat pencarian
 * nama, tapi tetap ada di listing lewat object_registry_count()). */
void object_init(object_t *obj, object_type_t type, const char *name, object_destroy_fn destroy);

/* Naikkan refcount (pemilik baru ikut memegang object ini). */
void object_retain(object_t *obj);

/* Turunkan refcount. Saat mencapai 0: panggil obj->destroy(obj) (jika
 * ada) lalu lepaskan dari object_registry. TIDAK mem-kfree(obj) sendiri
 * -- itu tanggung jawab destroy() callback ATAU pemanggil, tergantung
 * apakah object_t dialokasikan sendiri atau embedded di struct lain
 * (lihat catatan di object_destroy_fn). */
void object_release(object_t *obj);

/* Daftarkan object ke object_registry global supaya bisa dicari lewat
 * object_find_by_name() / dihitung lewat object_registry_count(). Boleh
 * dipanggil sekali saja per object (dipanggil terpisah dari
 * object_init() karena tidak semua object perlu terlihat secara
 * global). */
void object_register(object_t *obj);

/* Cari object yang PERSIS namanya 'name' di object_registry. NULL jika
 * tidak ada. TIDAK menaikkan refcount (pemanggil yang ingin memegangnya
 * harus object_retain() sendiri). */
object_t *object_find_by_name(const char *name);

/* Jumlah object yang SAAT INI terdaftar di object_registry (setelah
 * object_register(), sebelum refcount-nya mencapai 0). */
uint64_t object_registry_count(void);

/* Self-test: buat beberapa object, retain/release, verifikasi destroy()
 * terpanggil tepat sekali di titik yang benar, verifikasi lookup nama,
 * dan verifikasi registry_count kembali ke baseline setelah semua
 * dilepas. Return true jika lolos; mencetak "Object Manager Stable" ke
 * serial saat lolos. */
bool object_self_test(void);

#endif
