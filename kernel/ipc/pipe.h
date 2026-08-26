#ifndef TRINITYX_PIPE_H
#define TRINITYX_PIPE_H
#include <stdint.h>
#include <stdbool.h>

#define PIPE_MAX_COUNT 32
#define PIPE_BUFFER_SIZE 4096

typedef int32_t pipe_id_t;
#define PIPE_ID_INVALID (-1)

/* Bikin pipe baru (ring buffer FIFO di kernel heap). Return id-nya, atau
 * PIPE_ID_INVALID kalo slot pipe abis. */
pipe_id_t pipe_create(void);

/* Tulis 'len' byte ke pipe. Return jumlah byte yang beneran ketulis
 * (bisa < len kalo buffer penuh — pipe gak blocking di revisi ini). */
int64_t pipe_write(pipe_id_t id, const uint8_t *data, uint64_t len);

/* Baca sampe 'len' byte dari pipe. Return jumlah byte yang beneran
 * kebaca (0 kalo kosong, non-blocking). */
int64_t pipe_read(pipe_id_t id, uint8_t *out, uint64_t len);

/* Bebasin pipe. */
void pipe_destroy(pipe_id_t id);

bool pipe_self_test(void);

#endif
