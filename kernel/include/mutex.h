/*
 * TRINITY-X KERNEL PROJECT
 * kernel/include/mutex.h
 *
 * TAMBAHAN: mutex_t untuk critical section yang secara semantik "milik satu
 * pemegang pada satu waktu" (scheduler/process list, VFS) — dibedakan dari
 * spinlock_t polos (dipakai untuk critical section yang sangat pendek,
 * seperti allocator) semata untuk kejelasan niat di kode.
 *
 * JUJUR: implementasi mutex_t di sini masih SPIN-BASED (busy-wait), sama
 * seperti spinlock_t, hanya dibungkus dengan irqsave supaya aman dipanggil
 * dari konteks normal maupun dari dalam interrupt handler tanpa risiko
 * self-deadlock (lihat catatan panjang di spinlock.h). Mutex "sungguhan"
 * yang membuat pemanggil BERHENTI (PROC_STATE_BLOCKED) dan baru
 * dibangunkan lewat wait-queue saat lock dilepas belum ada — itu butuh
 * scheduler dengan wait-queue per-lock yang belum diimplementasikan (lihat
 * ROADMAP.md). Untuk critical section pendek seperti yang dipakai kernel
 * ini sekarang (mount table VFS, daftar proses), spin-based masih aman dan
 * cukup cepat; jangan tahan mutex_t ini lama-lama (mis. menunggu I/O).
 */

#ifndef TRINITYX_MUTEX_H
#define TRINITYX_MUTEX_H

#include "spinlock.h"

typedef struct {
    spinlock_t lock;
    uint64_t saved_flags;
} mutex_t;

#define MUTEX_INIT { {0}, 0 }

static inline void mutex_init(mutex_t *m) {
    m->lock.lock = 0;
    m->saved_flags = 0;
}

static inline void mutex_lock(mutex_t *m) {
    /*
     * Aman menyimpan saved_flags DI DALAM struct (bukan di variabel lokal
     * pemanggil, seperti spin_lock_irqsave): karena ini mutex (exclusive),
     * hanya SATU pemanggil yang bisa berada di antara mutex_lock() dan
     * mutex_unlock() pada satu waktu, jadi tidak ada resiko dua pemanggil
     * saling menimpa saved_flags milik satu sama lain.
     */
    uint64_t flags = spin_lock_irqsave(&m->lock);
    m->saved_flags = flags;
}

static inline void mutex_unlock(mutex_t *m) {
    uint64_t flags = m->saved_flags;
    spin_unlock_irqrestore(&m->lock, flags);
}

#endif /* TRINITYX_MUTEX_H */
