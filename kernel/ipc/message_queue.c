#include "message_queue.h"
#include "../include/spinlock.h"
#include "../include/serial.h"
#include "../include/string.h"
#include <stddef.h>

typedef struct {
    uint8_t data[MQ_MESSAGE_MAX_SIZE];
    uint32_t len;
} mq_message_t;

typedef struct {
    bool in_use;
    mq_message_t messages[MQ_MAX_MESSAGES];
    uint32_t head, tail, count;
    spinlock_t lock;
} mq_queue_t;

static mq_queue_t g_queues[MQ_MAX_QUEUES];

mq_id_t mq_create(void) {
    for (int i = 0; i < MQ_MAX_QUEUES; i++) {
        if (!g_queues[i].in_use) {
            g_queues[i].head = g_queues[i].tail = g_queues[i].count = 0;
            g_queues[i].lock.lock = 0;
            g_queues[i].in_use = true;
            return (mq_id_t)i;
        }
    }
    return MQ_ID_INVALID;
}

bool mq_send(mq_id_t id, const uint8_t *data, uint32_t len) {
    if (id < 0 || id >= MQ_MAX_QUEUES || !g_queues[id].in_use) return false;
    if (!data || len == 0 || len > MQ_MESSAGE_MAX_SIZE) return false;

    mq_queue_t *q = &g_queues[id];
    spin_lock(&q->lock);

    if (q->count >= MQ_MAX_MESSAGES) { spin_unlock(&q->lock); return false; }

    mq_message_t *slot = &q->messages[q->head];
    memcpy(slot->data, data, len);
    slot->len = len;
    q->head = (q->head + 1) % MQ_MAX_MESSAGES;
    q->count++;

    spin_unlock(&q->lock);
    return true;
}

int32_t mq_receive(mq_id_t id, uint8_t *out) {
    if (id < 0 || id >= MQ_MAX_QUEUES || !g_queues[id].in_use || !out) return -1;

    mq_queue_t *q = &g_queues[id];
    spin_lock(&q->lock);

    if (q->count == 0) { spin_unlock(&q->lock); return -1; }

    mq_message_t *slot = &q->messages[q->tail];
    memcpy(out, slot->data, slot->len);
    int32_t len = (int32_t)slot->len;
    q->tail = (q->tail + 1) % MQ_MAX_MESSAGES;
    q->count--;

    spin_unlock(&q->lock);
    return len;
}

void mq_destroy(mq_id_t id) {
    if (id < 0 || id >= MQ_MAX_QUEUES) return;
    g_queues[id].in_use = false;
}

bool message_queue_self_test(void) {
    mq_id_t id = mq_create();
    if (id == MQ_ID_INVALID) { serial_puts("[mq_test] gagal bikin queue\n"); return false; }

    if (!mq_send(id, (const uint8_t*)"first", 5)) { serial_puts("[mq_test] send 1 gagal\n"); return false; }
    if (!mq_send(id, (const uint8_t*)"second", 6)) { serial_puts("[mq_test] send 2 gagal\n"); return false; }

    uint8_t buf[MQ_MESSAGE_MAX_SIZE];
    int32_t n = mq_receive(id, buf);
    if (n != 5 || strncmp((char*)buf, "first", 5) != 0) {
        serial_puts("[mq_test] urutan FIFO salah (pesan pertama)\n"); return false;
    }

    n = mq_receive(id, buf);
    if (n != 6 || strncmp((char*)buf, "second", 6) != 0) {
        serial_puts("[mq_test] urutan FIFO salah (pesan kedua)\n"); return false;
    }

    if (mq_receive(id, buf) != -1) { serial_puts("[mq_test] queue kosong harusnya balikin -1\n"); return false; }

    mq_destroy(id);
    serial_puts("[mq_test] lolos.\n");
    return true;
}
