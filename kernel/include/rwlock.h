/*
 * TRINITY-X KERNEL PROJECT
 * kernel/include/rwlock.h
 *
 * TAMBAHAN: reader-writer lock — banyak pembaca boleh masuk bersamaan,
 * tapi penulis butuh akses eksklusif (tidak ada pembaca/penulis lain aktif).
 * Dipakai oleh RAMFS (kernel/filesystem/ramfs/ramfs.c): operasi baca (cari
 * anak, baca isi file) jauh lebih sering daripada operasi tulis (mkdir,
 * touch, unlink, tulis isi file), jadi rwlock lebih tepat daripada mutex
 * murni di sana.
 *
 * Sama seperti mutex.h: implementasi ini masih SPIN-BASED (busy-wait) dan
 * irqsafe, belum ada blocking/wait-queue sungguhan (lihat catatan di
 * mutex.h dan ROADMAP.md).
 */

#ifndef TRINITYX_RWLOCK_H
#define TRINITYX_RWLOCK_H

#include "spinlock.h"
#include <stdint.h>

typedef struct {
    spinlock_t guard;         /* melindungi 'readers' & 'writer_active' */
    volatile int32_t readers;      /* jumlah pembaca yang sedang aktif */
    volatile int32_t writer_active; /* 1 jika ada penulis yang sedang aktif */
} rwlock_t;

#define RWLOCK_INIT { {0}, 0, 0 }

static inline void rwlock_init(rwlock_t *rw) {
    rw->guard.lock = 0;
    rw->readers = 0;
    rw->writer_active = 0;
}

static inline void rwlock_read_lock(rwlock_t *rw) {
    while (1) {
        uint64_t flags = spin_lock_irqsave(&rw->guard);
        if (!rw->writer_active) {
            rw->readers++;
            spin_unlock_irqrestore(&rw->guard, flags);
            return;
        }
        spin_unlock_irqrestore(&rw->guard, flags);
        __asm__ __volatile__("pause" ::: "memory"); // beri jeda CPU saat spin
    }
}

static inline void rwlock_read_unlock(rwlock_t *rw) {
    uint64_t flags = spin_lock_irqsave(&rw->guard);
    if (rw->readers > 0) rw->readers--;
    spin_unlock_irqrestore(&rw->guard, flags);
}

static inline void rwlock_write_lock(rwlock_t *rw) {
    while (1) {
        uint64_t flags = spin_lock_irqsave(&rw->guard);
        if (!rw->writer_active && rw->readers == 0) {
            rw->writer_active = 1;
            spin_unlock_irqrestore(&rw->guard, flags);
            return;
        }
        spin_unlock_irqrestore(&rw->guard, flags);
        __asm__ __volatile__("pause" ::: "memory");
    }
}

static inline void rwlock_write_unlock(rwlock_t *rw) {
    uint64_t flags = spin_lock_irqsave(&rw->guard);
    rw->writer_active = 0;
    spin_unlock_irqrestore(&rw->guard, flags);
}

#endif /* TRINITYX_RWLOCK_H */
