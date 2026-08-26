#ifndef TRINITYX_SOCKET_H
#define TRINITYX_SOCKET_H
#include <stdint.h>
#include <stdbool.h>

/*
 * Socket LOKAL (kernel-internal, mirip AF_UNIX), dibangun di atas pipe.c.
 * Bukan network socket — stack jaringan TRINITY (kernel/network/) baru
 * punya Ethernet/ARP/IPv4/ICMP, belum ada TCP/UDP maupun API socket ke
 * NIC. Jangan dianggap ini socket ke jaringan; ini cuma IPC dua-arah
 * antar proses di kernel yang sama, dengan API bergaya socket
 * (connect/send/recv) supaya gampang diganti backend-nya nanti begitu
 * TCP/UDP beneran ada.
 */

typedef int32_t socket_id_t;
#define SOCKET_ID_INVALID (-1)

/* Bikin sepasang socket yang saling terhubung (mirip socketpair() POSIX).
 * Isi out_a/out_b dengan id masing-masing ujung. Return false kalo gagal. */
bool socket_pair_create(socket_id_t *out_a, socket_id_t *out_b);

int64_t socket_send(socket_id_t id, const uint8_t *data, uint64_t len);
int64_t socket_recv(socket_id_t id, uint8_t *out, uint64_t len);

void socket_close(socket_id_t id);

bool socket_self_test(void);

#endif
