/* Pipe: ring buffer FIFO di kernel heap, non-blocking (baca/tulis kalo
 * gak muat/kosong ya cuma dapet sebagian, gak nunggu). Blocking read/write
 * butuh scheduler dengan wait-queue per-objek yang belum ada (lihat
 * catatan yang sama di kernel/include/mutex.h). */
#include "pipe.h"
#include "../include/memory.h"
#include "../include/spinlock.h"
#include "../include/serial.h"
#include "../include/string.h"
#include <stddef.h>

typedef struct {
    bool in_use;
    uint8_t *buffer;
    uint64_t head, tail, count;
    spinlock_t lock;
} pipe_t;

static pipe_t g_pipes[PIPE_MAX_COUNT];

pipe_id_t pipe_create(void) {
    for (int i = 0; i < PIPE_MAX_COUNT; i++) {
        if (!g_pipes[i].in_use) {
            g_pipes[i].buffer = (uint8_t*)kmalloc(PIPE_BUFFER_SIZE);
            if (!g_pipes[i].buffer) return PIPE_ID_INVALID;
            g_pipes[i].head = g_pipes[i].tail = g_pipes[i].count = 0;
            g_pipes[i].lock.lock = 0;
            g_pipes[i].in_use = true;
            return (pipe_id_t)i;
        }
    }
    return PIPE_ID_INVALID;
}

int64_t pipe_write(pipe_id_t id, const uint8_t *data, uint64_t len) {
    if (id < 0 || id >= PIPE_MAX_COUNT || !g_pipes[id].in_use || !data) return -1;
    pipe_t *p = &g_pipes[id];

    spin_lock(&p->lock);
    uint64_t written = 0;
    while (written < len && p->count < PIPE_BUFFER_SIZE) {
        p->buffer[p->head] = data[written];
        p->head = (p->head + 1) % PIPE_BUFFER_SIZE;
        p->count++;
        written++;
    }
    spin_unlock(&p->lock);
    return (int64_t)written;
}

int64_t pipe_read(pipe_id_t id, uint8_t *out, uint64_t len) {
    if (id < 0 || id >= PIPE_MAX_COUNT || !g_pipes[id].in_use || !out) return -1;
    pipe_t *p = &g_pipes[id];

    spin_lock(&p->lock);
    uint64_t got = 0;
    while (got < len && p->count > 0) {
        out[got] = p->buffer[p->tail];
        p->tail = (p->tail + 1) % PIPE_BUFFER_SIZE;
        p->count--;
        got++;
    }
    spin_unlock(&p->lock);
    return (int64_t)got;
}

void pipe_destroy(pipe_id_t id) {
    if (id < 0 || id >= PIPE_MAX_COUNT || !g_pipes[id].in_use) return;
    kfree(g_pipes[id].buffer);
    g_pipes[id].in_use = false;
}

bool pipe_self_test(void) {
    pipe_id_t id = pipe_create();
    if (id == PIPE_ID_INVALID) { serial_puts("[pipe_test] gagal bikin pipe\n"); return false; }

    const char *msg = "hello ipc pipe";
    uint64_t len = strlen(msg);
    if (pipe_write(id, (const uint8_t*)msg, len) != (int64_t)len) {
        serial_puts("[pipe_test] write gak lengkap\n"); return false;
    }

    uint8_t buf[64] = {0};
    if (pipe_read(id, buf, len) != (int64_t)len || strncmp((char*)buf, msg, len) != 0) {
        serial_puts("[pipe_test] data yang kebaca gak cocok\n"); return false;
    }

    if (pipe_read(id, buf, 1) != 0) { serial_puts("[pipe_test] pipe kosong harusnya balikin 0\n"); return false; }

    pipe_destroy(id);
    serial_puts("[pipe_test] lolos.\n");
    return true;
}
