/*
 * TRINITY-X KERNEL PROJECT
 * kernel/ipc/pipe_vfs.c
 *
 * Jembatan tipis pipe (kernel/ipc/pipe.c) -> vfs_node_t, supaya sys_pipe()
 * bisa mengembalikan file descriptor biasa (lewat process_fd_alloc()) alih-
 * alih struktur khusus. Setiap pipe punya DUA vfs_node_t transient (ujung
 * baca & ujung tulis) yang berbagi pipe_id_t yang sama sebagai fs_data;
 * offset diabaikan (pipe adalah stream, bukan file biasa).
 */

#include "pipe.h"
#include "pipe_vfs.h"
#include "../filesystem/vfs/vfs.h"
#include "../process/process.h"
#include "../memory/allocator.h"
#include "../include/errno.h"
#include "../include/string.h"
#include <stddef.h>

typedef struct {
    pipe_id_t id;
    bool is_write_end;
} pipe_end_t;

static int64_t pipe_vfs_read(vfs_node_t *node, uint64_t offset, uint64_t size, uint8_t *buffer) {
    (void)offset;
    pipe_end_t *end = (pipe_end_t*)node->fs_data;
    if (!end || end->is_write_end) return -EBADF;
    return pipe_read(end->id, buffer, size);
}

static int64_t pipe_vfs_write(vfs_node_t *node, uint64_t offset, uint64_t size, const uint8_t *buffer) {
    (void)offset;
    pipe_end_t *end = (pipe_end_t*)node->fs_data;
    if (!end || !end->is_write_end) return -EBADF;
    return pipe_write(end->id, buffer, size);
}

static void pipe_vfs_release(vfs_node_t *node) {
    if (!node) return;
    if (node->fs_data) kfree(node->fs_data);
    kfree(node);
}

static vfs_node_ops_t g_pipe_ops = {
    .read = pipe_vfs_read,
    .write = pipe_vfs_write,
    .open = NULL,
    .close = NULL,
    .readdir = NULL,
    .finddir = NULL,
    .mkdir = NULL,
    .create = NULL,
    .unlink = NULL,
    .release = pipe_vfs_release,
};

static vfs_node_t *pipe_vfs_make_end(pipe_id_t id, bool is_write_end) {
    vfs_node_t *node = (vfs_node_t*)kmalloc(sizeof(vfs_node_t));
    if (!node) return NULL;
    pipe_end_t *end = (pipe_end_t*)kmalloc(sizeof(pipe_end_t));
    if (!end) { kfree(node); return NULL; }
    end->id = id;
    end->is_write_end = is_write_end;

    memset(node, 0, sizeof(*node));
    strncpy(node->name, is_write_end ? "pipe:w" : "pipe:r", sizeof(node->name));
    node->type = VFS_TYPE_FILE;
    node->length = 0;
    node->ops = &g_pipe_ops;
    node->fs_data = end;
    node->parent = NULL;
    node->transient = true;
    node->owns_parent = false;
    return node;
}

/* Buat pipe baru dan kaitkan kedua ujungnya (baca=fd_out[0], tulis=fd_out[1])
 * ke fd table milik 'proc'. Return 0 sukses, -errno saat gagal (slot pipe
 * habis, kmalloc gagal, atau fd table proses penuh — dalam kasus terakhir
 * fd yang sudah terlanjur teralokasi dibersihkan lagi). */
int pipe_vfs_create_pair(pcb_t *proc, int fd_out[2]) {
    pipe_id_t id = pipe_create();
    if (id == PIPE_ID_INVALID) return -ENOMEM;

    vfs_node_t *rnode = pipe_vfs_make_end(id, false);
    vfs_node_t *wnode = pipe_vfs_make_end(id, true);
    if (!rnode || !wnode) {
        if (rnode) pipe_vfs_release(rnode);
        if (wnode) pipe_vfs_release(wnode);
        pipe_destroy(id);
        return -ENOMEM;
    }

    int rfd = process_fd_alloc(proc, rnode);
    if (rfd < 0) {
        pipe_vfs_release(rnode);
        pipe_vfs_release(wnode);
        pipe_destroy(id);
        return rfd;
    }
    int wfd = process_fd_alloc(proc, wnode);
    if (wfd < 0) {
        process_fd_release(proc, rfd);
        pipe_vfs_release(rnode);
        pipe_vfs_release(wnode);
        pipe_destroy(id);
        return wfd;
    }

    fd_out[0] = rfd;
    fd_out[1] = wfd;
    return 0;
}
