#ifndef TRINITYX_TTY_H
#define TRINITYX_TTY_H
#include <stdint.h>
#include <stdbool.h>

void tty_init(void);
/* Polling: proses karakter yang ada di ring buffer keyboard (echo ke
 * console + serial, urus backspace/enter, isi line buffer). Panggil dari
 * idle loop / nanti dari syscall read() pada stdin. */
void tty_poll(void);
/* True jika satu baris penuh (diakhiri Enter) sudah siap dibaca. */
bool tty_line_ready(void);
/* Ambil baris yang sudah siap ke 'out' (max 'max_len', NUL-terminated).
 * Mengosongkan status "ready" setelah dipanggil. */
void tty_read_line(char *out, uint32_t max_len);

#endif
