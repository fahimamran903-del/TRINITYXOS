/*
 * TRINITY-X KERNEL PROJECT
 * kernel/include/spinlock.h
 *
 * Spinlock dasar berbasis __sync_lock_test_and_set (built-in GCC/Clang),
 * dipakai bersama oleh kernel/memory/mmu.c dan kernel/process/process.c
 * untuk melindungi state global (bitmap PFA, heap, daftar proses) dari
 * race condition antar CPU (SMP) maupun antara kode normal dan IRQ handler.
 *
 * TAMBAHAN: spin_lock_irqsave()/spin_unlock_irqrestore().
 *
 * BUG NYATA yang ini perbaiki: spin_lock() polos TIDAK aman dipakai untuk
 * melindungi data yang JUGA diakses dari dalam interrupt handler (mis.
 * g_process_list_head, dibaca oleh schedule() yang dipanggil dari IRQ0).
 * Skenario race yang mungkin terjadi tanpa perbaikan ini:
 *   1. Kode normal (interrupt masih AKTIF) memanggil spin_lock(&g_process_lock)
 *      lalu mulai memodifikasi g_process_list_head (mis. di process_create()).
 *   2. IRQ0 (timer) menyela DI TENGAH modifikasi itu, memanggil schedule().
 *   3. Jika schedule() juga mencoba spin_lock() lock YANG SAMA pada CPU YANG
 *      SAMA: langsung self-deadlock (spin selamanya, karena satu-satunya
 *      yang bisa melepaskan lock itu — kode di langkah 1 — tidak akan
 *      pernah lanjut karena CPU sedang "sibuk" di dalam handler IRQ).
 *   4. Jika schedule() TIDAK mengambil lock sama sekali (versi lama):
 *      race condition diam-diam — membaca linked-list yang sedang di tengah
 *      dimodifikasi, berpotensi crash atau data korup.
 * spin_lock_irqsave() mengunci INTERRUPT (cli) SEBELUM mengambil spinlock,
 * sehingga tidak ada IRQ yang bisa menyela pemegang lock pada CPU yang sama
 * -> kedua skenario di atas tidak mungkin terjadi. RFLAGS lama disimpan &
 * dikembalikan oleh spin_unlock_irqrestore() supaya status interrupt tidak
 * berubah tak terduga bagi pemanggil (mis. tidak menyalakan interrupt lagi
 * kalau sebelumnya memang sudah mati).
 */

#ifndef TRINITYX_SPINLOCK_H
#define TRINITYX_SPINLOCK_H

#include <stdint.h>

typedef struct {
    volatile uint32_t lock;
} spinlock_t;

static inline void spin_lock(spinlock_t *lock) {
    while (__sync_lock_test_and_set(&lock->lock, 1)) {
        while (lock->lock); // Wait until unlocked
    }
}

static inline void spin_unlock(spinlock_t *lock) {
    __sync_lock_release(&lock->lock);
}

/* Simpan RFLAGS saat ini, matikan interrupt (cli), lalu ambil spinlock.
 * Return nilai RFLAGS lama — WAJIB diteruskan ke spin_unlock_irqrestore(). */
static inline uint64_t spin_lock_irqsave(spinlock_t *lock) {
    uint64_t flags;
    __asm__ __volatile__("pushfq; pop %0; cli" : "=r"(flags) : : "memory");
    spin_lock(lock);
    return flags;
}

/* Lepas spinlock, lalu pulihkan status interrupt (IF) sesuai 'flags' yang
 * didapat dari spin_lock_irqsave() yang berpasangan. */
static inline void spin_unlock_irqrestore(spinlock_t *lock, uint64_t flags) {
    spin_unlock(lock);
    if (flags & (1ULL << 9)) { // bit IF di RFLAGS
        __asm__ __volatile__("sti");
    }
}

#endif /* TRINITYX_SPINLOCK_H */
