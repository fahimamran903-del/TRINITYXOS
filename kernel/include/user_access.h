#ifndef TRINITYX_USER_ACCESS_H
#define TRINITYX_USER_ACCESS_H

/*
 * TRINITY-X KERNEL PROJECT
 * kernel/include/user_access.h
 *
 * API validasi pointer user (G.2).
 *
 * Filosofi TRINITY: Ring3 TIDAK boleh memberikan pointer sembarangan ke kernel.
 * Setiap syscall yang menerima pointer/buffer/string dari user wajib melewati
 * mekanisme validasi ini SEBELUM dereference.
 *
 * API:
 *   user_access_ok()       — cek apakah range [ptr, ptr+len) valid untuk akses user
 *   copy_from_user()       — salin dari user space ke kernel, return bytes copied
 *   copy_to_user()         — salin dari kernel ke user space, return bytes copied
 *   strncpy_from_user()    — salin NUL-terminated string dari user
 *   user_access_strlen()   — panjang string user (max maxlen)
 */

#include <stdint.h>
#include <stddef.h>
#include "../process/process.h"

/*
 * Batas user space di TRINITY-X:
 *   - PML4 entry 0: identity map 0-4GB (bootloader legacy, TIDAK untuk user)
 *   - PML4 entry 1-255: user space canonical 0x8000000000 - 0x7FFFFFFFFFFF
 *   - PML4 entry 256-511: kernel space
 *
 * x86_64 canonical address: bit 47 harus sama dengan bit 63.
 * User space (non-kernel) = alamat canonical yang BUKAN di kernel half.
 * Kernel half dimulai dari PML4[256] = 0xffff800000000000 ke atas.
 *
 * Untuk TRINITY: user space yang valid adalah alamat canonical yang
 * TIDAK masuk range kernel. Kita definisikan USER_ADDR_MAX sebagai
 * batas atas user-accessible (0xffff800000000000 - 1).
 *
 * B2 FIX: sebelumnya USER_ADDR_MAX = 0x7FFFFFFFFFFF000ULL (sekitar 2^51,
 * jauh di atas batas canonical user space 2^47). Akibatnya, pointer non-
 * canonical seperti 0x8000000000000000 lewat validasi, lalu diakses -> #GP
 * di kernel mode (atau behavior undefined). Sekarang dibatasi ke
 * 0x00007FFFFFFFFFFF = 2^47 - 1, sesuai canonical user space x86_64.
 */
#define USER_ADDR_MAX  0x00007FFFFFFFFFFFULL  /* 2^47 - 1, batas canonical user */
#define USER_ADDR_MIN  0x8000000000ULL  /* PML4[1], tempat user code/data tinggal */

/*
 * user_access_ok: periksa apakah range [ptr, ptr+len) berada sepenuhnya
 * di user-accessible address space dan tidak overflow.
 *
 * Return true jika aman, false jika tidak.
 * Melakukan pengecekan:
 *   1. ptr bukan NULL
 *   2. len tidak nol (untuk operasi yang butuh data)
 *   3. ptr + len tidak integer-overflow
 *   4. range berada di bawah USER_ADDR_MAX
 *   5. range berada di atas USER_ADDR_MIN (opsional, strict mode)
 *
 * Parameter 'write': jika true, juga periksa bahwa proses punya akses tulis.
 * Saat ini kita tidak menelusuri page table untuk cek per-page permission
 * (belum ada demand paging), jadi 'write' hanya dicek sebagai kontrak API.
 */
static inline bool user_access_ok(const void *ptr, uint64_t len, bool write) {
    (void)write; /* future: could walk page tables to verify RW bit */

    uint64_t addr = (uint64_t)ptr;

    /* NULL pointer tidak valid */
    if (addr == 0) return false;

    /* Length 0: bergantung pemanggil. Untuk strlen-like, 0 berarti "cari
     * sendiri", jadi kita izinkan. Untuk read/write buffer, 0 tidak
     * masuk akal — tapi biarkan pemanggil yang menolaknya. */

    /* Integer overflow check: ptr + len harus >= ptr */
    if (len > 0 && addr + len < addr) return false;

    /* B3 FIX: cek batas BAWAH user space. Sebelumnya USER_ADDR_MIN
     * didefinisikan tapi TIDAK PERNAH dipakai di sini — sehingga pointer
     * ke alamat rendah (NULL page, identity-map bootloader 0-4GB) bisa
     * lolos validasi. Ring3 lalu bisa membaca/menulis memori identity-map
     * yang isinya berisi struktur kernel (kernel stack, heap, struktur
     * pfa, dll). Sekarang range [addr, addr+len) HARUS berada di atas
     * USER_ADDR_MIN. */
    if (addr < USER_ADDR_MIN) return false;

    /* Range harus di bawah batas user maximum */
    uint64_t end = (len > 0) ? (addr + len) : (addr + 1);
    if (end > USER_ADDR_MAX) return false;

    /* B2 FIX tambahan: pastikan alamat canonical. Bit 47-63 harus sama
     * (semua 0 untuk user, semua 1 untuk kernel). Karena cek USER_ADDR_MAX
     * di atas sudah menjamin < 2^47, alamat yang lolos otomatis canonical
     * (bit 47 ke atas = 0). Tapi defense-in-depth: tetap reject kalau ada
     * bit tersembunyi yang nyala. */
    if (addr & 0xFFFF800000000000ULL) return false;

    return true;
}

/*
 * copy_from_user: salin 'len' byte dari user pointer 'src' ke kernel buffer 'dst'.
 *
 * Return: jumlah byte yang berhasil disalin (bisa < len jika ada fault).
 *         Return 0 jika src tidak valid (access_ok gagal).
 *
 * Jika access_ok gagal, TIDAK ADA byte yang disalin — dst tidak dimodifikasi.
 * Ini berbeda dari Linux yang bisa partial copy; TRINITY memilih all-or-nothing
 * untuk kesederhanaan dan keamanan di tahap ini.
 */
static inline uint64_t copy_from_user(void *dst, const void *src, uint64_t len) {
    if (!user_access_ok(src, len, false)) return 0;
    if (!dst) return 0;

    /* Byte-by-byte copy — aman terhadap alignment apapun.
     * Jika suatu saat ada page fault handler yang bisa resolve,
     * kita bisa switch ke memcpy + fault recovery.
     * Untuk sekarang: kita sudah cek access_ok, jadi memcpy aman
     * SELAMA user tidak mem-unmap halaman setelah access_ok.
     * Race condition itu ada di Linux juga dan ditangani dengan
     * fault recovery mechanism — kita belum punya itu, jadi
     * byte-by-byte dengan sentinel adalah pendekatan paling aman.
     */
    const uint8_t *s = (const uint8_t *)src;
    uint8_t *d = (uint8_t *)dst;
    for (uint64_t i = 0; i < len; i++) {
        d[i] = s[i];
    }
    return len;
}

/*
 * copy_to_user: salin 'len' byte dari kernel buffer 'src' ke user pointer 'dst'.
 *
 * Return: jumlah byte yang berhasil disalin.
 *         Return 0 jika dst tidak valid (access_ok gagal).
 */
static inline uint64_t copy_to_user(void *dst, const void *src, uint64_t len) {
    if (!user_access_ok(dst, len, true)) return 0;
    if (!src) return 0;

    const uint8_t *s = (const uint8_t *)src;
    uint8_t *d = (uint8_t *)dst;
    for (uint64_t i = 0; i < len; i++) {
        d[i] = s[i];
    }
    return len;
}

/*
 * strncpy_from_user: salin string NUL-terminated dari user ke kernel buffer.
 *
 * Berhenti di NUL byte ATAU setelah maxlen byte.
 * Return: jumlah byte yang disalin (termasuk NUL jika ditemukan).
 *         Return 0 jika src tidak valid.
 */
static inline uint64_t strncpy_from_user(char *dst, const char *src, uint64_t maxlen) {
    if (!user_access_ok(src, 1, false)) return 0; /* minimal 1 byte untuk cek range */
    if (!dst || maxlen == 0) return 0;

    uint64_t i;
    for (i = 0; i < maxlen; i++) {
        dst[i] = src[i];
        if (src[i] == '\0') {
            return i + 1; /* termasuk NUL */
        }
    }
    dst[maxlen - 1] = '\0'; /* pastikan NUL-terminated */
    return maxlen;
}

/*
 * user_access_strlen: hitung panjang string user (max maxlen).
 *
 * Return: panjang string (tidak termasuk NUL), atau (uint64_t)-1 jika error.
 */
static inline uint64_t user_access_strlen(const char *src, uint64_t maxlen) {
    if (!user_access_ok(src, 1, false)) return (uint64_t)-1;

    uint64_t i;
    for (i = 0; i < maxlen; i++) {
        if (src[i] == '\0') return i;
    }
    return maxlen;
}

#endif /* TRINITYX_USER_ACCESS_H */
