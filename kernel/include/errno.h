/*
 * TRINITY-X KERNEL PROJECT
 * kernel/include/errno.h
 *
 * TAMBAHAN: sebelumnya seluruh VFS/RAMFS mengembalikan -1 generik untuk
 * SEMUA jenis kegagalan (path tidak ada, memori habis, tabel fd penuh,
 * nama sudah dipakai, dst.) — pemanggil tidak bisa membedakan penyebabnya
 * tanpa membaca source. Kode di bawah ini memakai nilai errno POSIX standar
 * (supaya familiar & gampang diperluas ke compat layer POSIX nanti), tapi
 * dipakai sebagai NEGATIF (mis. return -ENOENT), mengikuti konvensi umum
 * syscall kernel: sukses adalah nilai >= 0, gagal adalah -errno.
 */

#ifndef TRINITYX_ERRNO_H
#define TRINITYX_ERRNO_H

#define EPERM        1  /* Operation not permitted */
#define ENOENT       2  /* No such file or directory */
#define EIO          5  /* I/O error */
#define EBADF        9  /* Bad file descriptor */
#define ECHILD      10  /* No child processes */
#define ENOMEM      12  /* Out of memory */
#define EBUSY       16  /* Device or resource busy */
#define EEXIST      17  /* File exists */
#define ENOTDIR     20  /* Not a directory */
#define EISDIR      21  /* Is a directory */
#define EINVAL      22  /* Invalid argument */
#define EMFILE      24  /* Too many open files (per proses) */
#define ENOSPC      28  /* No space left on device */
#define ENOTEMPTY   39  /* Directory not empty */
#define ENOSYS      38  /* Function not implemented */

#endif /* TRINITYX_ERRNO_H */
