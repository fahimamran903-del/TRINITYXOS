#ifndef TRINITYX_PIPE_VFS_H
#define TRINITYX_PIPE_VFS_H
#include <stdint.h>

struct process_control_block;

/* Buat pipe baru, kaitkan ujung baca ke fd_out[0] dan ujung tulis ke
 * fd_out[1] pada fd table 'proc'. Return 0 sukses, -errno saat gagal. */
int pipe_vfs_create_pair(struct process_control_block *proc, int fd_out[2]);

#endif
