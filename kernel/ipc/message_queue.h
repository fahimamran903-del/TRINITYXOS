#ifndef TRINITYX_MESSAGE_QUEUE_H
#define TRINITYX_MESSAGE_QUEUE_H
#include <stdint.h>
#include <stdbool.h>

#define MQ_MAX_QUEUES 16
#define MQ_MAX_MESSAGES 32
#define MQ_MESSAGE_MAX_SIZE 256

typedef int32_t mq_id_t;
#define MQ_ID_INVALID (-1)

mq_id_t mq_create(void);

/* Masukin satu pesan (disalin, max MQ_MESSAGE_MAX_SIZE byte). Return
 * true kalo berhasil, false kalo antrian penuh atau argumen salah. */
bool mq_send(mq_id_t id, const uint8_t *data, uint32_t len);

/* Ambil pesan TERTUA (FIFO). 'out' harus muat sampe MQ_MESSAGE_MAX_SIZE
 * byte. Return panjang pesan yang diambil, atau -1 kalo antrian kosong. */
int32_t mq_receive(mq_id_t id, uint8_t *out);

void mq_destroy(mq_id_t id);

bool message_queue_self_test(void);

#endif
