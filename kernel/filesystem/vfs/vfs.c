/*
 * TRINITY-X KERNEL PROJECT
 * kernel/filesystem/vfs/vfs.c
 *
 * Implementasi kernel/filesystem/vfs/vfs.h. Lihat header untuk desain
 * lengkap & ringkasan revisi Hari 3.
 */

#include "vfs.h"
#include "../../process/process.h"
#include "../../include/string.h"
#include "../../include/serial.h"
#include "../../include/kprint.h"
#include "../../include/mutex.h"
#include "../../include/errno.h"

/* Mount table. VFS_MAX_MOUNTS kecil karena saat ini cuma root yang benar-
 * benar dipakai; disiapkan lebih dari 1 slot untuk perluasan nanti. */
#define VFS_MAX_MOUNTS 8
static vfs_mount_t g_mount_table[VFS_MAX_MOUNTS];
static int g_mount_count = 0;
static vfs_node_t *g_vfs_root = NULL;

/* TAMBAHAN (Hari 3, review poin #3): mutex melindungi mount table DAN
 * seluruh resolusi path (vfs_resolve_path menelusuri pointer node yang
 * bisa berubah kalau mkdir/unlink terjadi bersamaan dari "proses" lain). */
static mutex_t g_vfs_lock = MUTEX_INIT;

int vfs_mount(const char *mount_point, vfs_node_t *root_node) {
    if (!mount_point || !root_node) return -EINVAL;

    mutex_lock(&g_vfs_lock);

    if (g_mount_count >= VFS_MAX_MOUNTS) {
        mutex_unlock(&g_vfs_lock);
        return -ENOSPC;
    }

    vfs_mount_t *m = &g_mount_table[g_mount_count++];
    strncpy(m->mount_point, mount_point, VFS_MAX_NAME - 1);
    m->mount_point[VFS_MAX_NAME - 1] = '\0';
    m->root = root_node;
    m->next = NULL;

    if (strcmp(mount_point, "/") == 0) {
        g_vfs_root = root_node;
    }

    mutex_unlock(&g_vfs_lock);
    return 0;
}

/*
 * Resolusi path absolut "/a/b/c" menjadi vfs_node_t*, komponen demi
 * komponen, dimulai dari g_vfs_root.
 *
 * TAMBAHAN (Hari 3, review poin "Path Parser"): sekarang menangani:
 *   - "."  -> tetap di node saat ini (tidak maju).
 *   - ".." -> naik ke node->parent; kalau sudah di root (parent == NULL),
 *             tetap di root (perilaku standar POSIX: "/.." == "/").
 *   - "//" (slash ganda/berturutan) -> komponen kosong dilewati (SUDAH ada
 *             sejak sebelumnya, dipertahankan).
 * Implementasi tokenisasi manual: karena string.h freestanding kita belum
 * (dan sengaja tidak) menyediakan strtok (butuh state statis yang rawan
 * dipakai lintas-thread), path disalin ke buffer lokal lalu di-scan
 * karakter demi karakter, memecahnya di setiap '/'.
 *
 * TIDAK mengambil g_vfs_lock sendiri — dipanggil dari dalam fungsi publik
 * lain yang SUDAH memegang lock (vfs_open/mkdir/unlink/stat), dan juga
 * diekspos sebagai API publik (butuh lock sendiri lewat wrapper kecil di
 * bawah, vfs_resolve_path()).
 */
static vfs_node_t *resolve_path_locked(const char *path) {
    if (!g_vfs_root || !path) return NULL;

    /* TAMBAHAN: cari mount point selain "/" yang jadi prefix path ini.
     * Sebelumnya vfs_mount("/disk", ...) cuma menyimpan entry di tabel
     * mount tanpa pernah dipakai lagi — path apapun tetap selalu resolve
     * dari g_vfs_root (RAMFS), jadi "/disk/..." selalu ENOENT walau
     * FAT32 sudah di-mount. Sekarang path yang diawali mount_point lain
     * (mis "/disk") mulai resolve dari root filesystem MOUNT itu, bukan
     * root RAMFS. */
    vfs_node_t *start_root = g_vfs_root;
    const char *remainder = path;
    size_t best_len = 0;

    for (int i = 0; i < g_mount_count; i++) {
        const char *mp = g_mount_table[i].mount_point;
        if (mp[0] == '/' && mp[1] == '\0') continue; /* root ditangani default */
        size_t mp_len = strlen(mp);
        if (mp_len <= best_len) continue;
        if (strncmp(path, mp, mp_len) == 0 &&
            (path[mp_len] == '\0' || path[mp_len] == '/')) {
            start_root = g_mount_table[i].root;
            remainder = path + mp_len;
            best_len = mp_len;
        }
    }
    path = remainder;

    if (path[0] == '\0' || (path[0] == '/' && path[1] == '\0')) {
        return start_root;
    }

    char buf[VFS_MAX_PATH];
    size_t len = strlen(path);
    if (len >= VFS_MAX_PATH) return NULL; /* path terlalu panjang, tolak */
    strncpy(buf, path, VFS_MAX_PATH - 1);
    buf[VFS_MAX_PATH - 1] = '\0';

    vfs_node_t *current = start_root;
    size_t i = 0;

    /* Lewati '/' di depan (path absolut). */
    while (buf[i] == '/') i++;

    while (buf[i] != '\0') {
        size_t start = i;
        while (buf[i] != '\0' && buf[i] != '/') i++;

        size_t comp_len = i - start;
        if (comp_len == 0) {
            /* '/' ganda ("a//b") — lewati saja komponen kosong. */
            while (buf[i] == '/') i++;
            continue;
        }
        if (comp_len >= VFS_MAX_NAME) {
            vfs_release_node(current == start_root ? NULL : current);
            return NULL;
        }

        char component[VFS_MAX_NAME];
        for (size_t k = 0; k < comp_len; k++) component[k] = buf[start + k];
        component[comp_len] = '\0';

        if (strcmp(component, ".") == 0) {
            /* Tetap di 'current', tidak melakukan apapun. */
        } else if (strcmp(component, "..") == 0) {
            if (current->parent) {
                vfs_node_t *parent = current->parent;
                if (current->transient) {
                    current->owns_parent = false;
                    vfs_release_node(current);
                }
                current = parent;
            }
            /* Kalau current->parent == NULL (sudah di root), tetap di
             * current — sama seperti "/.." di POSIX tetap "/" . */
        } else {
            if (current->type != VFS_TYPE_DIRECTORY || !current->ops || !current->ops->finddir) {
                vfs_release_node(current == start_root ? NULL : current);
                return NULL; /* mencoba masuk ke dalam sesuatu yang bukan direktori */
            }
            vfs_node_t *next = current->ops->finddir(current, component);
            if (!next) {
                vfs_release_node(current == start_root ? NULL : current);
                return NULL; /* komponen tidak ditemukan */
            }
            next->owns_parent = current->transient;
            current = next;
        }

        while (buf[i] == '/') i++; /* lewati '/' sebelum komponen berikutnya */
    }

    return current;
}

vfs_node_t *vfs_resolve_path(const char *path) {
    mutex_lock(&g_vfs_lock);
    vfs_node_t *result = resolve_path_locked(path);
    mutex_unlock(&g_vfs_lock);
    return result;
}

void vfs_release_node(vfs_node_t *node) {
    while (node && node->transient && node->ops && node->ops->release) {
        vfs_node_t *owned_parent = node->owns_parent ? node->parent : NULL;
        node->owns_parent = false;
        node->ops->release(node);
        node = owned_parent;
    }
}

/*
 * Pisahkan 'path' menjadi (dir_path, leaf_name) — dipakai oleh
 * vfs_mkdir/vfs_create/vfs_unlink untuk mendapatkan node PARENT dan nama
 * komponen terakhir secara terpisah. dir_path_out harus berukuran
 * >= VFS_MAX_PATH, leaf_out >= VFS_MAX_NAME. Return false jika path kosong
 * / tidak valid / hanya berisi "/".
 */
static bool split_parent_and_leaf(const char *path, char *dir_path_out, char *leaf_out) {
    if (!path || path[0] == '\0') return false;

    size_t len = strlen(path);
    if (len >= VFS_MAX_PATH) return false;

    /* Buang trailing slash (kecuali root sendiri "/"). */
    while (len > 1 && path[len - 1] == '/') len--;
    if (len == 0 || (len == 1 && path[0] == '/')) return false; /* "/" tidak punya leaf */

    /* Cari '/' terakhir dalam rentang [0, len). */
    int64_t slash_idx = -1;
    for (int64_t i = (int64_t)len - 1; i >= 0; i--) {
        if (path[i] == '/') { slash_idx = i; break; }
    }

    size_t leaf_start = (slash_idx >= 0) ? (size_t)(slash_idx + 1) : 0;
    size_t leaf_len = len - leaf_start;
    if (leaf_len == 0 || leaf_len >= VFS_MAX_NAME) return false;
    for (size_t k = 0; k < leaf_len; k++) leaf_out[k] = path[leaf_start + k];
    leaf_out[leaf_len] = '\0';

    if (strcmp(leaf_out, ".") == 0 || strcmp(leaf_out, "..") == 0) return false; /* nama tidak valid utk mkdir/create/unlink */

    if (slash_idx <= 0) {
        /* Tidak ada '/' sebelumnya, atau '/' pertama adalah root -> parent = "/" */
        dir_path_out[0] = '/';
        dir_path_out[1] = '\0';
    } else {
        for (int64_t k = 0; k < slash_idx; k++) dir_path_out[k] = path[k];
        dir_path_out[slash_idx] = '\0';
    }

    return true;
}

int vfs_mkdir(const char *path) {
    char dir_path[VFS_MAX_PATH];
    char leaf[VFS_MAX_NAME];
    if (!split_parent_and_leaf(path, dir_path, leaf)) return -EINVAL;

    mutex_lock(&g_vfs_lock);

    vfs_node_t *parent = resolve_path_locked(dir_path);
    if (!parent) { mutex_unlock(&g_vfs_lock); return -ENOENT; }
    if (parent->type != VFS_TYPE_DIRECTORY) {
        mutex_unlock(&g_vfs_lock);
        vfs_release_node(parent);
        return -ENOTDIR;
    }
    if (!parent->ops || !parent->ops->mkdir) {
        mutex_unlock(&g_vfs_lock);
        vfs_release_node(parent);
        return -ENOSYS;
    }
    vfs_node_t *existing = parent->ops->finddir
        ? parent->ops->finddir(parent, leaf) : NULL;
    if (existing) {
        mutex_unlock(&g_vfs_lock);
        vfs_release_node(existing);
        vfs_release_node(parent);
        return -EEXIST;
    }

    vfs_node_t *created = parent->ops->mkdir(parent, leaf);
    mutex_unlock(&g_vfs_lock);
    vfs_release_node(parent);
    return created ? 0 : -ENOMEM;
}

int vfs_create(const char *path) {
    char dir_path[VFS_MAX_PATH];
    char leaf[VFS_MAX_NAME];
    if (!split_parent_and_leaf(path, dir_path, leaf)) return -EINVAL;

    mutex_lock(&g_vfs_lock);

    vfs_node_t *parent = resolve_path_locked(dir_path);
    if (!parent) { mutex_unlock(&g_vfs_lock); return -ENOENT; }
    if (parent->type != VFS_TYPE_DIRECTORY) {
        mutex_unlock(&g_vfs_lock);
        vfs_release_node(parent);
        return -ENOTDIR;
    }
    if (!parent->ops || !parent->ops->create) {
        mutex_unlock(&g_vfs_lock);
        vfs_release_node(parent);
        return -ENOSYS;
    }
    vfs_node_t *existing = parent->ops->finddir
        ? parent->ops->finddir(parent, leaf) : NULL;
    if (existing) {
        mutex_unlock(&g_vfs_lock);
        vfs_release_node(existing);
        vfs_release_node(parent);
        return -EEXIST;
    }

    vfs_node_t *created = parent->ops->create(parent, leaf);
    mutex_unlock(&g_vfs_lock);
    vfs_release_node(parent);
    return created ? 0 : -ENOMEM;
}

int vfs_unlink(const char *path) {
    char dir_path[VFS_MAX_PATH];
    char leaf[VFS_MAX_NAME];
    if (!split_parent_and_leaf(path, dir_path, leaf)) return -EINVAL;

    mutex_lock(&g_vfs_lock);

    vfs_node_t *parent = resolve_path_locked(dir_path);
    if (!parent) { mutex_unlock(&g_vfs_lock); return -ENOENT; }
    if (parent->type != VFS_TYPE_DIRECTORY) {
        mutex_unlock(&g_vfs_lock);
        vfs_release_node(parent);
        return -ENOTDIR;
    }
    if (!parent->ops || !parent->ops->unlink) {
        mutex_unlock(&g_vfs_lock);
        vfs_release_node(parent);
        return -ENOSYS;
    }

    int rc = parent->ops->unlink(parent, leaf);
    mutex_unlock(&g_vfs_lock);
    vfs_release_node(parent);
    return rc;
}

int vfs_stat(const char *path, vfs_stat_t *out) {
    if (!out) return -EINVAL;

    mutex_lock(&g_vfs_lock);
    vfs_node_t *node = resolve_path_locked(path);
    if (!node) { mutex_unlock(&g_vfs_lock); return -ENOENT; }

    out->type = node->type;
    out->size = node->length;
    mutex_unlock(&g_vfs_lock);
    vfs_release_node(node);
    return 0;
}

int vfs_bootstrap_standard_dirs(void) {
    static const char *dirs[] = { "/boot", "/home", "/dev", "/proc", "/sys", "/mnt" };
    int first_error = 0;

    for (size_t i = 0; i < sizeof(dirs) / sizeof(dirs[0]); i++) {
        int rc = vfs_mkdir(dirs[i]);
        if (rc != 0 && rc != -EEXIST && first_error == 0) {
            first_error = rc;
        }
    }
    return first_error;
}

int vfs_open(pcb_t *proc, const char *path) {
    if (!proc) return -EINVAL;

    mutex_lock(&g_vfs_lock);
    vfs_node_t *node = resolve_path_locked(path);
    if (!node) { mutex_unlock(&g_vfs_lock); return -ENOENT; }

    if (node->ops && node->ops->open) {
        int rc = node->ops->open(node);
        if (rc != 0) {
            mutex_unlock(&g_vfs_lock);
            vfs_release_node(node);
            return rc;
        }
    }
    mutex_unlock(&g_vfs_lock);

    /* process_fd_alloc() punya lock sendiri (proc->fd_lock) — TIDAK perlu
     * dan TIDAK boleh dipanggil sambil memegang g_vfs_lock (beda lock,
     * beda tanggung jawab; menahan keduanya sekaligus cuma memperbesar
     * critical section tanpa manfaat). */
    int fd = process_fd_alloc(proc, node);
    if (fd < 0 && node->ops && node->ops->close) {
        node->ops->close(node); /* rollback: gagal alloc fd, tutup lagi node-nya */
    }
    if (fd < 0) vfs_release_node(node);
    return fd;
}

int vfs_close(pcb_t *proc, int fd) {
    if (!proc) return -EINVAL;

    uint64_t offset;
    vfs_node_t *node = process_fd_get(proc, fd, &offset);
    if (!node) return -EBADF;

    if (node->ops && node->ops->close) {
        node->ops->close(node);
    }

    int rc = process_fd_release(proc, fd);
    if (rc == 0) vfs_release_node(node);
    return rc;
}

int64_t vfs_read(pcb_t *proc, int fd, uint64_t size, uint8_t *buffer) {
    if (!proc || !buffer) return -EINVAL;

    uint64_t offset;
    vfs_node_t *node = process_fd_get(proc, fd, &offset);
    if (!node) return -EBADF;
    if (!node->ops || !node->ops->read) return -ENOSYS;

    int64_t n = node->ops->read(node, offset, size, buffer);
    if (n > 0) process_fd_set_offset(proc, fd, offset + (uint64_t)n);
    return n;
}

int64_t vfs_write(pcb_t *proc, int fd, uint64_t size, const uint8_t *buffer) {
    if (!proc || !buffer) return -EINVAL;

    uint64_t offset;
    vfs_node_t *node = process_fd_get(proc, fd, &offset);
    if (!node) return -EBADF;
    if (!node->ops || !node->ops->write) return -ENOSYS;

    int64_t n = node->ops->write(node, offset, size, buffer);
    if (n > 0) {
        uint64_t new_offset = offset + (uint64_t)n;
        process_fd_set_offset(proc, fd, new_offset);
        if (new_offset > node->length) node->length = new_offset;
    }
    return n;
}

/* Deklarasi eksternal: ramfs_init() menyediakan root RAMFS dan mendaftar-
 * kannya lewat vfs_mount("/", ...). Lihat kernel/filesystem/ramfs/ramfs.h. */
extern vfs_node_t *ramfs_init(void);

bool vfs_self_test(void) {
    serial_puts("[vfs] self-test: mounting RAMFS...\n");

    vfs_node_t *root = ramfs_init();
    if (!root) {
        serial_puts("[vfs] self-test GAGAL: ramfs_init() mengembalikan NULL.\n");
        return false;
    }
    if (vfs_mount("/", root) != 0) {
        serial_puts("[vfs] self-test GAGAL: vfs_mount(\"/\") gagal.\n");
        return false;
    }

    /* TAMBAHAN (Hari 3): bangun struktur direktori standar (mount table). */
    if (vfs_bootstrap_standard_dirs() != 0) {
        serial_puts("[vfs] self-test GAGAL: vfs_bootstrap_standard_dirs() gagal.\n");
        return false;
    }
    vfs_stat_t st;
    if (vfs_stat("/dev", &st) != 0 || st.type != VFS_TYPE_DIRECTORY) {
        serial_puts("[vfs] self-test GAGAL: /dev tidak ada setelah bootstrap.\n");
        return false;
    }

    pcb_t *kernel_task = process_get_kernel_task();
    if (!kernel_task) {
        serial_puts("[vfs] self-test GAGAL: kernel pseudo-task belum siap (process_init() belum dipanggil?).\n");
        return false;
    }

    /* Buat /testdir dan /testdir/hello.txt LEWAT VFS (bukan langsung
     * memanggil ramfs_mkdir/ramfs_touch) — membuktikan vfs_mkdir/vfs_create
     * benar-benar berfungsi, bukan cuma vfs_open terhadap struktur yang
     * sudah dibuat lewat jalur lain. */
    if (vfs_mkdir("/testdir") != 0) {
        serial_puts("[vfs] self-test GAGAL: vfs_mkdir(\"/testdir\") gagal.\n");
        return false;
    }
    if (vfs_create("/testdir/hello.txt") != 0) {
        serial_puts("[vfs] self-test GAGAL: vfs_create(\"/testdir/hello.txt\") gagal.\n");
        return false;
    }

    const char *msg = "TrinityX VFS OK";
    uint64_t msg_len = strlen(msg);

    int fd = vfs_open(kernel_task, "/testdir/hello.txt");
    if (fd < 0) {
        serial_puts("[vfs] self-test GAGAL: vfs_open path gagal resolve.\n");
        return false;
    }

    if (vfs_write(kernel_task, fd, msg_len, (const uint8_t *)msg) != (int64_t)msg_len) {
        serial_puts("[vfs] self-test GAGAL: vfs_write tidak menulis byte yang diharapkan.\n");
        vfs_close(kernel_task, fd);
        return false;
    }
    vfs_close(kernel_task, fd);

    /* Buka ulang dari path (bukan reuse fd lama) untuk membuktikan offset
     * dan lookup path benar-benar independen antar sesi buka/tutup. */
    fd = vfs_open(kernel_task, "/testdir/hello.txt");
    if (fd < 0) {
        serial_puts("[vfs] self-test GAGAL: vfs_open kedua gagal.\n");
        return false;
    }

    uint8_t readback[32];
    memset(readback, 0, sizeof(readback));
    int64_t n = vfs_read(kernel_task, fd, msg_len, readback);
    vfs_close(kernel_task, fd);

    if (n != (int64_t)msg_len || strncmp((const char *)readback, msg, msg_len) != 0) {
        serial_puts("[vfs] self-test GAGAL: data hasil vfs_read tidak cocok dengan yang ditulis.\n");
        return false;
    }

    /* TAMBAHAN (Hari 3): buktikan path parser "." / ".." bekerja. */
    vfs_node_t *via_dotdot = vfs_resolve_path("/testdir/../testdir/./hello.txt");
    vfs_node_t *direct = vfs_resolve_path("/testdir/hello.txt");
    if (!via_dotdot || via_dotdot != direct) {
        serial_puts("[vfs] self-test GAGAL: resolusi path \".\"/\"..\" tidak menghasilkan node yang sama.\n");
        return false;
    }

    /* TAMBAHAN (Hari 3): buktikan error code spesifik dikembalikan, bukan -1 generik. */
    if (vfs_open(kernel_task, "/tidak/ada") != -ENOENT) {
        serial_puts("[vfs] self-test GAGAL: vfs_open path tidak ada seharusnya -ENOENT.\n");
        return false;
    }
    if (vfs_mkdir("/testdir") != -EEXIST) {
        serial_puts("[vfs] self-test GAGAL: vfs_mkdir nama duplikat seharusnya -EEXIST.\n");
        return false;
    }

    /* TAMBAHAN (Hari 3): buktikan vfs_unlink benar-benar membebaskan node
     * (pasangan create/destroy, review poin #4 - memory leak). */
    if (vfs_unlink("/testdir/hello.txt") != 0) {
        serial_puts("[vfs] self-test GAGAL: vfs_unlink file gagal.\n");
        return false;
    }
    if (vfs_resolve_path("/testdir/hello.txt") != NULL) {
        serial_puts("[vfs] self-test GAGAL: file masih terlihat setelah vfs_unlink.\n");
        return false;
    }
    if (vfs_unlink("/testdir") != 0) {
        serial_puts("[vfs] self-test GAGAL: vfs_unlink direktori kosong gagal.\n");
        return false;
    }

    serial_puts("[vfs] self-test: mount + mkdir + create + open + write + read + close + path-parser + unlink terbukti berfungsi end-to-end.\n");
    serial_puts("VFS Stable\n");
    return true;
}
