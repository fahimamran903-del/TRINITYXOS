/*
 * TRINITY-X KERNEL PROJECT
 * kernel/filesystem/ramfs/ramfs.c
 *
 * Implementasi kernel/filesystem/ramfs/ramfs.h. Lihat header untuk
 * gambaran umum & revisi Hari 3.
 *
 * Setiap ramfs_node_t punya vfs_node_t pasangannya sendiri (dibuat
 * bersamaan di ramfs_alloc_pair()) — vnode->fs_data menunjuk balik ke
 * ramfs_node_t, dan ramfs_node_t->vnode menunjuk ke vfs_node_t-nya. Semua
 * dialokasikan lewat kmalloc(); ramfs_unlink() (BARU, Hari 3) adalah
 * pasangan destroy()-nya — lihat catatan panjang di sana soal urutan
 * pembebasan yang aman.
 *
 * BELUM ADA (jujur): rename, hard link, batas kuota memori, direktori
 * dengan child dalam jumlah sangat besar (linked list linear -> O(n) per
 * lookup, cukup untuk root filesystem kecil).
 */

#include "ramfs.h"
#include "../../include/memory.h"
#include "../../include/string.h"
#include "../../include/serial.h"
#include "../../include/rwlock.h"
#include "../../include/errno.h"

typedef struct ramfs_node {
    char name[VFS_MAX_NAME];
    vfs_node_type_t type;

    /* Hanya dipakai untuk VFS_TYPE_FILE. */
    uint8_t *data;
    uint64_t size;
    uint64_t capacity;

    /* Hanya dipakai untuk VFS_TYPE_DIRECTORY: head linked-list child. */
    struct ramfs_node *children;

    /* Linkage sebagai sibling di dalam parent->children. */
    struct ramfs_node *next;

    vfs_node_t *vnode;
} ramfs_node_t;

/* TAMBAHAN (Hari 3, review poin #3 - locking): melindungi seluruh struktur
 * pohon RAMFS (children linked-list, data file). Baca (finddir/readdir/
 * read) pakai read-lock; tulis (mkdir/create/unlink/write) pakai
 * write-lock. RAMFS dipilih rwlock (bukan mutex polos) karena operasi baca
 * (lookup path, baca isi file) jauh lebih sering daripada tulis. */
static rwlock_t g_ramfs_rwlock = RWLOCK_INIT;

/* Forward declarations tabel operasi (didefinisikan di bawah). */
static int64_t ramfs_op_read(vfs_node_t *node, uint64_t offset, uint64_t size, uint8_t *buffer);
static int64_t ramfs_op_write(vfs_node_t *node, uint64_t offset, uint64_t size, const uint8_t *buffer);
static vfs_node_t *ramfs_op_readdir(vfs_node_t *node, uint64_t index);
static vfs_node_t *ramfs_op_finddir(vfs_node_t *node, const char *name);

static vfs_node_ops_t g_ramfs_ops = {
    .read = ramfs_op_read,
    .write = ramfs_op_write,
    .open = NULL,
    .close = NULL,
    .readdir = ramfs_op_readdir,
    .finddir = ramfs_op_finddir,
    .mkdir = ramfs_mkdir,
    .create = ramfs_touch,
    .unlink = ramfs_unlink,
};

/* Alokasikan sepasang ramfs_node_t + vfs_node_t yang saling menunjuk.
 * Return NULL jika kmalloc gagal (dan membersihkan alokasi parsial).
 * TIDAK mengambil lock sendiri — dipanggil dari fungsi yang SUDAH memegang
 * write-lock (ramfs_mkdir/ramfs_touch). */
static ramfs_node_t *ramfs_alloc_pair(const char *name, vfs_node_type_t type, vfs_node_t *parent) {
    ramfs_node_t *rn = (ramfs_node_t *)kmalloc(sizeof(ramfs_node_t));
    if (!rn) return NULL;

    memset(rn, 0, sizeof(ramfs_node_t));
    strncpy(rn->name, name, VFS_MAX_NAME - 1);
    rn->name[VFS_MAX_NAME - 1] = '\0';
    rn->type = type;

    vfs_node_t *vn = (vfs_node_t *)kmalloc(sizeof(vfs_node_t));
    if (!vn) {
        kfree(rn);
        return NULL;
    }

    memset(vn, 0, sizeof(vfs_node_t));
    strncpy(vn->name, name, VFS_MAX_NAME - 1);
    vn->name[VFS_MAX_NAME - 1] = '\0';
    vn->type = type;
    vn->length = 0;
    vn->ops = &g_ramfs_ops;
    vn->fs_data = rn;
    vn->parent = parent;

    rn->vnode = vn;
    return rn;
}

/* Pasangan destroy() dari ramfs_alloc_pair() — membebaskan SEMUA memori
 * satu node (buffer data file jika ada, ramfs_node_t, vfs_node_t). TIDAK
 * mengurus unlink dari children list induknya (tanggung jawab pemanggil,
 * lihat ramfs_unlink()) dan TIDAK boleh dipanggil untuk direktori yang
 * masih punya children. */
static void ramfs_free_pair(ramfs_node_t *rn) {
    if (!rn) return;
    if (rn->type == VFS_TYPE_FILE && rn->data) {
        kfree(rn->data);
    }
    if (rn->vnode) {
        kfree(rn->vnode);
    }
    kfree(rn);
}

vfs_node_t *ramfs_init(void) {
    rwlock_write_lock(&g_ramfs_rwlock);
    ramfs_node_t *root = ramfs_alloc_pair("/", VFS_TYPE_DIRECTORY, NULL);
    rwlock_write_unlock(&g_ramfs_rwlock);
    if (!root) return NULL;
    return root->vnode;
}

vfs_node_t *ramfs_mkdir(vfs_node_t *parent, const char *name) {
    if (!parent || !name || parent->type != VFS_TYPE_DIRECTORY) return NULL;

    ramfs_node_t *parent_rn = (ramfs_node_t *)parent->fs_data;
    if (!parent_rn) return NULL;

    rwlock_write_lock(&g_ramfs_rwlock);

    /* Tolak nama yang sudah dipakai (mkdir/touch berbagi namespace yang
     * sama di dalam satu direktori, seperti filesystem POSIX pada
     * umumnya). */
    for (ramfs_node_t *c = parent_rn->children; c; c = c->next) {
        if (strcmp(c->name, name) == 0) { rwlock_write_unlock(&g_ramfs_rwlock); return NULL; }
    }

    ramfs_node_t *dir = ramfs_alloc_pair(name, VFS_TYPE_DIRECTORY, parent);
    if (!dir) { rwlock_write_unlock(&g_ramfs_rwlock); return NULL; }

    dir->next = parent_rn->children;
    parent_rn->children = dir;

    rwlock_write_unlock(&g_ramfs_rwlock);
    return dir->vnode;
}

vfs_node_t *ramfs_touch(vfs_node_t *parent, const char *name) {
    if (!parent || !name || parent->type != VFS_TYPE_DIRECTORY) return NULL;

    ramfs_node_t *parent_rn = (ramfs_node_t *)parent->fs_data;
    if (!parent_rn) return NULL;

    rwlock_write_lock(&g_ramfs_rwlock);

    for (ramfs_node_t *c = parent_rn->children; c; c = c->next) {
        if (strcmp(c->name, name) == 0) { rwlock_write_unlock(&g_ramfs_rwlock); return NULL; }
    }

    ramfs_node_t *file = ramfs_alloc_pair(name, VFS_TYPE_FILE, parent);
    if (!file) { rwlock_write_unlock(&g_ramfs_rwlock); return NULL; }

    file->next = parent_rn->children;
    parent_rn->children = file;

    rwlock_write_unlock(&g_ramfs_rwlock);
    return file->vnode;
}

/*
 * TAMBAHAN (Hari 3, review poin #4 - memory leak): pasangan destroy() dari
 * ramfs_mkdir()/ramfs_touch(). Sebelumnya TIDAK ADA cara sama sekali
 * menghapus node RAMFS — setiap mkdir/touch adalah kebocoran memori
 * permanen sampai reboot.
 *
 * Urutan penting: (1) cari & lepaskan child dari linked-list parent DULU
 * (supaya tidak ada pointer manapun yang masih menunjuk ke node yang akan
 * dibebaskan), BARU (2) ramfs_free_pair() membebaskan memorinya.
 */
int ramfs_unlink(vfs_node_t *parent, const char *name) {
    if (!parent || !name) return -EINVAL;
    if (parent->type != VFS_TYPE_DIRECTORY) return -ENOTDIR;

    ramfs_node_t *parent_rn = (ramfs_node_t *)parent->fs_data;
    if (!parent_rn) return -EINVAL;

    rwlock_write_lock(&g_ramfs_rwlock);

    ramfs_node_t *prev = NULL;
    ramfs_node_t *target = parent_rn->children;
    while (target) {
        if (strcmp(target->name, name) == 0) break;
        prev = target;
        target = target->next;
    }

    if (!target) {
        rwlock_write_unlock(&g_ramfs_rwlock);
        return -ENOENT;
    }

    if (target->type == VFS_TYPE_DIRECTORY && target->children != NULL) {
        rwlock_write_unlock(&g_ramfs_rwlock);
        return -ENOTEMPTY;
    }

    /* Lepaskan dari linked-list parent SEBELUM dibebaskan. */
    if (prev) prev->next = target->next;
    else parent_rn->children = target->next;

    rwlock_write_unlock(&g_ramfs_rwlock);

    /* Bebaskan DI LUAR lock (mirip pola process_terminate() di
     * kernel/process/process.c) — kfree() punya lock sendiri (allocator),
     * tidak perlu menahan g_ramfs_rwlock lebih lama dari perlu. */
    ramfs_free_pair(target);
    return 0;
}

void ramfs_ls(vfs_node_t *dir) {
    if (!dir || dir->type != VFS_TYPE_DIRECTORY) {
        serial_puts("[ramfs] ls: bukan sebuah direktori.\n");
        return;
    }

    ramfs_node_t *dir_rn = (ramfs_node_t *)dir->fs_data;
    if (!dir_rn) {
        serial_puts("[ramfs] ls: direktori tidak valid (fs_data kosong).\n");
        return;
    }

    rwlock_read_lock(&g_ramfs_rwlock);
    for (ramfs_node_t *c = dir_rn->children; c; c = c->next) {
        serial_puts(c->name);
        if (c->type == VFS_TYPE_DIRECTORY) serial_puts("/");
        serial_puts("\n");
    }
    rwlock_read_unlock(&g_ramfs_rwlock);
}

void ramfs_cat(vfs_node_t *file) {
    if (!file || file->type != VFS_TYPE_FILE) {
        serial_puts("[ramfs] cat: bukan sebuah file biasa.\n");
        return;
    }

    ramfs_node_t *file_rn = (ramfs_node_t *)file->fs_data;
    if (!file_rn) {
        serial_puts("[ramfs] cat: file tidak valid (fs_data kosong).\n");
        return;
    }

    rwlock_read_lock(&g_ramfs_rwlock);
    if (file_rn->size == 0 || !file_rn->data) {
        rwlock_read_unlock(&g_ramfs_rwlock);
        return; /* file kosong: tidak ada apa-apa untuk dicetak */
    }

    /* serial_puts() butuh string ter-NUL-terminate; isi file RAMFS tidak
     * dijamin NUL-terminated (bisa data biner), jadi dicetak per-karakter
     * lewat serial_putc() supaya aman untuk isi apapun. */
    for (uint64_t i = 0; i < file_rn->size; i++) {
        serial_putc((char)file_rn->data[i]);
    }
    rwlock_read_unlock(&g_ramfs_rwlock);
}

static int64_t ramfs_op_read(vfs_node_t *node, uint64_t offset, uint64_t size, uint8_t *buffer) {
    if (!node || node->type != VFS_TYPE_FILE || !buffer) return -EINVAL;

    ramfs_node_t *rn = (ramfs_node_t *)node->fs_data;
    if (!rn) return -EINVAL;

    rwlock_read_lock(&g_ramfs_rwlock);
    if (offset >= rn->size) {
        rwlock_read_unlock(&g_ramfs_rwlock);
        return 0; /* di luar akhir file: 0 byte terbaca (bukan error) */
    }

    uint64_t available = rn->size - offset;
    uint64_t to_read = (size < available) ? size : available;

    memcpy(buffer, rn->data + offset, to_read);
    rwlock_read_unlock(&g_ramfs_rwlock);
    return (int64_t)to_read;
}

/* Pastikan buffer 'rn->data' cukup besar untuk menampung 'needed_size'
 * byte, memperbesar (kmalloc buffer baru + memcpy + kfree lama) bila
 * perlu. Return true jika kapasitas mencukupi (baik sudah cukup atau
 * berhasil diperbesar), false jika kmalloc gagal.
 * TIDAK mengambil lock sendiri — dipanggil dari ramfs_op_write() yang
 * SUDAH memegang write-lock. */
static bool ramfs_ensure_capacity(ramfs_node_t *rn, uint64_t needed_size) {
    if (rn->capacity >= needed_size) return true;

    uint64_t new_capacity = rn->capacity ? rn->capacity : 64;
    while (new_capacity < needed_size) new_capacity *= 2;

    uint8_t *new_data = (uint8_t *)kmalloc(new_capacity);
    if (!new_data) return false;

    if (rn->data && rn->size > 0) memcpy(new_data, rn->data, rn->size);
    if (rn->data) kfree(rn->data); /* buffer lama dibebaskan — bukan leak */

    rn->data = new_data;
    rn->capacity = new_capacity;
    return true;
}

static int64_t ramfs_op_write(vfs_node_t *node, uint64_t offset, uint64_t size, const uint8_t *buffer) {
    if (!node || node->type != VFS_TYPE_FILE || !buffer) return -EINVAL;

    ramfs_node_t *rn = (ramfs_node_t *)node->fs_data;
    if (!rn) return -EINVAL;

    rwlock_write_lock(&g_ramfs_rwlock);

    uint64_t needed = offset + size;
    if (!ramfs_ensure_capacity(rn, needed)) {
        rwlock_write_unlock(&g_ramfs_rwlock);
        return -ENOMEM;
    }

    memcpy(rn->data + offset, buffer, size);
    if (needed > rn->size) rn->size = needed;
    node->length = rn->size;

    rwlock_write_unlock(&g_ramfs_rwlock);
    return (int64_t)size;
}

static vfs_node_t *ramfs_op_readdir(vfs_node_t *node, uint64_t index) {
    if (!node || node->type != VFS_TYPE_DIRECTORY) return NULL;

    ramfs_node_t *rn = (ramfs_node_t *)node->fs_data;
    if (!rn) return NULL;

    rwlock_read_lock(&g_ramfs_rwlock);
    uint64_t i = 0;
    for (ramfs_node_t *c = rn->children; c; c = c->next, i++) {
        if (i == index) { rwlock_read_unlock(&g_ramfs_rwlock); return c->vnode; }
    }
    rwlock_read_unlock(&g_ramfs_rwlock);
    return NULL;
}

static vfs_node_t *ramfs_op_finddir(vfs_node_t *node, const char *name) {
    if (!node || node->type != VFS_TYPE_DIRECTORY || !name) return NULL;

    ramfs_node_t *rn = (ramfs_node_t *)node->fs_data;
    if (!rn) return NULL;

    rwlock_read_lock(&g_ramfs_rwlock);
    for (ramfs_node_t *c = rn->children; c; c = c->next) {
        if (strcmp(c->name, name) == 0) { rwlock_read_unlock(&g_ramfs_rwlock); return c->vnode; }
    }
    rwlock_read_unlock(&g_ramfs_rwlock);
    return NULL;
}

bool ramfs_self_test(void) {
    serial_puts("[ramfs] self-test: membangun struktur /docs/readme.txt lepas dari mount aktif...\n");

    uint64_t leaks_before = kheap_check_leaks();

    vfs_node_t *root = ramfs_init();
    if (!root) {
        serial_puts("[ramfs] self-test GAGAL: ramfs_init() mengembalikan NULL.\n");
        return false;
    }

    vfs_node_t *docs = ramfs_mkdir(root, "docs");
    if (!docs) {
        serial_puts("[ramfs] self-test GAGAL: ramfs_mkdir(\"docs\") gagal.\n");
        return false;
    }

    vfs_node_t *readme = ramfs_touch(docs, "readme.txt");
    if (!readme) {
        serial_puts("[ramfs] self-test GAGAL: ramfs_touch(\"readme.txt\") gagal.\n");
        return false;
    }

    /* mkdir dengan nama yang sudah ada HARUS ditolak (return NULL). */
    if (ramfs_mkdir(root, "docs") != NULL) {
        serial_puts("[ramfs] self-test GAGAL: mkdir nama duplikat seharusnya ditolak.\n");
        return false;
    }

    const char *content = "Halo dari RAMFS";
    uint64_t content_len = strlen(content);
    int64_t written = ramfs_op_write(readme, 0, content_len, (const uint8_t *)content);
    if (written != (int64_t)content_len) {
        serial_puts("[ramfs] self-test GAGAL: penulisan langsung ke node file gagal.\n");
        return false;
    }

    serial_puts("[ramfs] ls \"/\":\n");
    ramfs_ls(root);
    serial_puts("[ramfs] ls \"/docs\":\n");
    ramfs_ls(docs);
    serial_puts("[ramfs] cat \"/docs/readme.txt\": ");
    ramfs_cat(readme);
    serial_puts("\n");

    if (readme->length != content_len) {
        serial_puts("[ramfs] self-test GAGAL: vnode->length tidak sinkron dengan data yang ditulis.\n");
        return false;
    }

    /* TAMBAHAN (Hari 3): buktikan unlink() BENAR-BENAR membebaskan memori
     * (pasangan create/destroy, review poin #4), bukan cuma "sukses" di
     * permukaan. Hapus readme.txt lalu /docs (sekarang kosong), lalu
     * bandingkan jumlah leak heap SEBELUM ramfs_init() vs SETELAH semuanya
     * dihapus (termasuk root itu sendiri) — harus identik (nol tambahan). */
    if (ramfs_unlink(docs, "readme.txt") != 0) {
        serial_puts("[ramfs] self-test GAGAL: ramfs_unlink(readme.txt) gagal.\n");
        return false;
    }
    if (ramfs_unlink(root, "docs") != 0) {
        serial_puts("[ramfs] self-test GAGAL: ramfs_unlink(docs) gagal (seharusnya sudah kosong).\n");
        return false;
    }
    /* Direktori root percobaan ini sendiri (dibuat via ramfs_init() lepas
     * di atas, TIDAK terhubung ke root VFS aktif) juga harus dibebaskan
     * supaya self-test ini sendiri tidak bocor memori — tidak ada parent
     * untuk melepaskannya dari children list manapun, jadi langsung lewat
     * ramfs_free_pair(). */
    ramfs_free_pair((ramfs_node_t *)root->fs_data);

    uint64_t leaks_after = kheap_check_leaks();
    if (leaks_after != leaks_before) {
        serial_puts("[ramfs] self-test GAGAL: ada alokasi bocor setelah unlink lengkap.\n");
        return false;
    }

    serial_puts("[ramfs] self-test: mkdir + touch + ls + cat + unlink (tanpa leak) terbukti berfungsi di atas kernel heap.\n");
    serial_puts("RAMFS Stable\n");
    return true;
}
