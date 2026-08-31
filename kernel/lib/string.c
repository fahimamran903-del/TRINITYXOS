/*
 * TRINITY-X KERNEL PROJECT
 * kernel/lib/string.c
 *
 * FIX: definisi GLOBAL (bukan static inline) untuk memcpy/memset/memmove/
 * memcmp.
 *
 * Kenapa ini dibutuhkan padahal kernel/include/string.h sudah punya versi
 * 'static inline' dari fungsi-fungsi ini: GCC bisa menghasilkan pemanggilan
 * implisit ke memcpy/memset/memmove/memcmp untuk operasi seperti copy
 * struct besar (mis. 'slot->descriptor = *descriptor;') TANPA kode sumber
 * pernah menulis 'memcpy(...)' secara eksplisit. Pemanggilan implisit ini
 * selalu ditujukan ke SIMBOL GLOBAL bernama persis 'memcpy' dkk, terlepas
 * dari fungsi 'static inline' apa pun yang terlihat di scope saat itu, dan
 * TIDAK dicegah oleh flag -fno-builtin (flag itu hanya memengaruhi
 * pengenalan pemanggilan eksplisit di source sebagai builtin, bukan
 * lowering compiler untuk operasi struct/array).
 *
 * Karena kernel ini freestanding (-ffreestanding, tidak link ke libc host),
 * tanpa file ini pemanggilan implisit tsb gagal di-resolve linker dengan
 * error "undefined reference to `memcpy'" -- persis seperti yang terjadi
 * pada kernel/system/services/service_registry.c. Versi 'static inline' di
 * string.h TETAP dipertahankan untuk pemanggilan eksplisit di source (tidak
 * bentrok: static inline punya internal linkage per translation unit,
 * sedangkan simbol di file ini adalah satu-satunya definisi eksternal yang
 * dilihat linker).
 */

/* SENGAJA tidak #include "../include/string.h" -- header itu mendefinisikan
 * versi 'static inline' dari fungsi-fungsi ini, yang akan bentrok
 * (redefinisi) dengan definisi global di bawah kalau di-include di
 * translation unit yang sama. */
#include <stddef.h>
#include <stdint.h>

void* memcpy(void* dest, const void* src, size_t n) {
    uint8_t* d = (uint8_t*)dest;
    const uint8_t* s = (const uint8_t*)src;
    for (size_t i = 0; i < n; i++) d[i] = s[i];
    return dest;
}

void* memset(void* s, int c, size_t n) {
    uint8_t* p = (uint8_t*)s;
    for (size_t i = 0; i < n; i++) p[i] = (uint8_t)c;
    return s;
}

void* memmove(void* dest, const void* src, size_t n) {
    uint8_t* d = (uint8_t*)dest;
    const uint8_t* s = (const uint8_t*)src;
    if (d == s || n == 0) return dest;
    if (d < s) {
        for (size_t i = 0; i < n; i++) d[i] = s[i];
    } else {
        for (size_t i = n; i > 0; i--) d[i - 1] = s[i - 1];
    }
    return dest;
}

int memcmp(const void* a, const void* b, size_t n) {
    const uint8_t* pa = (const uint8_t*)a;
    const uint8_t* pb = (const uint8_t*)b;
    for (size_t i = 0; i < n; i++) {
        if (pa[i] != pb[i]) return (int)pa[i] - (int)pb[i];
    }
    return 0;
}
