/*
 * TRINITY-X KERNEL PROJECT
 * kernel/include/string.h
 *
 * Implementasi freestanding minimal dari sebagian fungsi <string.h> standar
 * (memcpy/memset/strlen). Kernel tidak boleh bergantung pada libc host
 * (-ffreestanding -fno-builtin), jadi versi kecil ini disediakan sendiri.
 * Semua 'static inline' agar aman di-include dari banyak translation unit
 * tanpa symbol ganda saat linking.
 */

#ifndef TRINITYX_STRING_H
#define TRINITYX_STRING_H

#include <stddef.h>
#include <stdint.h>

static inline void* memcpy(void* dest, const void* src, size_t n) {
    uint8_t* d = (uint8_t*)dest;
    const uint8_t* s = (const uint8_t*)src;
    for (size_t i = 0; i < n; i++) d[i] = s[i];
    return dest;
}

static inline void* memset(void* s, int c, size_t n) {
    uint8_t* p = (uint8_t*)s;
    for (size_t i = 0; i < n; i++) p[i] = (uint8_t)c;
    return s;
}

static inline size_t strlen(const char* str) {
    size_t len = 0;
    while (str[len]) len++;
    return len;
}

/*
 * TAMBAHAN (Hari 3): dibutuhkan oleh kernel/filesystem/vfs/vfs.c untuk
 * membandingkan komponen path saat resolusi ("/foo/bar" -> "foo", "bar")
 * dan oleh kernel/filesystem/ramfs/ramfs.c untuk mencari entry berdasarkan
 * nama. Sama seperti fungsi di atas: freestanding, static inline, tanpa
 * bergantung pada libc host.
 */
static inline int strcmp(const char* a, const char* b) {
    size_t i = 0;
    while (a[i] != '\0' && b[i] != '\0') {
        if (a[i] != b[i]) return (unsigned char)a[i] - (unsigned char)b[i];
        i++;
    }
    return (unsigned char)a[i] - (unsigned char)b[i];
}

static inline int strncmp(const char* a, const char* b, size_t n) {
    for (size_t i = 0; i < n; i++) {
        if (a[i] != b[i]) return (unsigned char)a[i] - (unsigned char)b[i];
        if (a[i] == '\0') return 0;
    }
    return 0;
}

/* Salin sampai 'n' byte dari src ke dest, mengisi sisanya dengan '\0'
 * (perilaku sama dengan strncpy() standar) — dipakai saat menyimpan nama
 * file/direktori ke buffer tetap vfs_node_t.name / ramfs_node_t.name. */
static inline char* strncpy(char* dest, const char* src, size_t n) {
    size_t i = 0;
    for (; i < n && src[i] != '\0'; i++) dest[i] = src[i];
    for (; i < n; i++) dest[i] = '\0';
    return dest;
}

#endif