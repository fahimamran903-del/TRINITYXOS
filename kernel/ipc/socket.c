/* Socket lokal: dua pipe yang disilangkan (mirip socketpair()). Lihat
 * catatan lengkap di socket.h soal kenapa ini BUKAN network socket. */
#include "socket.h"
#include "pipe.h"
#include "../include/serial.h"
#include "../include/string.h"

#define SOCKET_MAX_COUNT 32

typedef struct {
    bool in_use;
    bool open;
    pipe_id_t recv_pipe; /* pipe yang DIBACA endpoint ini */
    pipe_id_t send_pipe; /* pipe yang DITULIS endpoint ini (= recv_pipe pasangannya) */
    socket_id_t peer;
} socket_endpoint_t;

static socket_endpoint_t g_sockets[SOCKET_MAX_COUNT];

static socket_id_t alloc_endpoint(pipe_id_t recv_pipe, pipe_id_t send_pipe) {
    for (int i = 0; i < SOCKET_MAX_COUNT; i++) {
        if (!g_sockets[i].in_use) {
            g_sockets[i].recv_pipe = recv_pipe;
            g_sockets[i].send_pipe = send_pipe;
            g_sockets[i].peer = SOCKET_ID_INVALID;
            g_sockets[i].open = true;
            g_sockets[i].in_use = true;
            return (socket_id_t)i;
        }
    }
    return SOCKET_ID_INVALID;
}

bool socket_pair_create(socket_id_t *out_a, socket_id_t *out_b) {
    if (!out_a || !out_b) return false;

    pipe_id_t pipe_ab = pipe_create(); /* A nulis, B baca */
    if (pipe_ab == PIPE_ID_INVALID) return false;
    pipe_id_t pipe_ba = pipe_create(); /* B nulis, A baca */
    if (pipe_ba == PIPE_ID_INVALID) {
        pipe_destroy(pipe_ab);
        return false;
    }

    socket_id_t a = alloc_endpoint(pipe_ba, pipe_ab);
    if (a == SOCKET_ID_INVALID) {
        pipe_destroy(pipe_ab);
        pipe_destroy(pipe_ba);
        return false;
    }
    socket_id_t b = alloc_endpoint(pipe_ab, pipe_ba);
    if (b == SOCKET_ID_INVALID) {
        memset(&g_sockets[a], 0, sizeof(g_sockets[a]));
        pipe_destroy(pipe_ab);
        pipe_destroy(pipe_ba);
        return false;
    }
    g_sockets[a].peer = b;
    g_sockets[b].peer = a;

    *out_a = a;
    *out_b = b;
    return true;
}

int64_t socket_send(socket_id_t id, const uint8_t *data, uint64_t len) {
    if (id < 0 || id >= SOCKET_MAX_COUNT ||
        !g_sockets[id].in_use || !g_sockets[id].open) return -1;
    socket_id_t peer = g_sockets[id].peer;
    if (peer < 0 || peer >= SOCKET_MAX_COUNT ||
        !g_sockets[peer].in_use || !g_sockets[peer].open) return -1;
    return pipe_write(g_sockets[id].send_pipe, data, len);
}

int64_t socket_recv(socket_id_t id, uint8_t *out, uint64_t len) {
    if (id < 0 || id >= SOCKET_MAX_COUNT ||
        !g_sockets[id].in_use || !g_sockets[id].open) return -1;
    return pipe_read(g_sockets[id].recv_pipe, out, len);
}

void socket_close(socket_id_t id) {
    if (id < 0 || id >= SOCKET_MAX_COUNT ||
        !g_sockets[id].in_use || !g_sockets[id].open) return;

    socket_id_t peer = g_sockets[id].peer;
    g_sockets[id].open = false;
    if (peer >= 0 && peer < SOCKET_MAX_COUNT &&
        g_sockets[peer].in_use && g_sockets[peer].open) {
        return;
    }

    pipe_id_t recv = g_sockets[id].recv_pipe;
    pipe_id_t send = g_sockets[id].send_pipe;
    if (recv != PIPE_ID_INVALID) pipe_destroy(recv);
    if (send != PIPE_ID_INVALID) pipe_destroy(send);

    memset(&g_sockets[id], 0, sizeof(g_sockets[id]));
    if (peer >= 0 && peer < SOCKET_MAX_COUNT) {
        memset(&g_sockets[peer], 0, sizeof(g_sockets[peer]));
    }
}

bool socket_self_test(void) {
    socket_id_t a, b;
    if (!socket_pair_create(&a, &b)) { serial_puts("[socket_test] gagal bikin pasangan socket\n"); return false; }

    const char *msg_a = "ping from A";
    if (socket_send(a, (const uint8_t*)msg_a, strlen(msg_a)) != (int64_t)strlen(msg_a)) {
        serial_puts("[socket_test] send A gagal\n");
        socket_close(a); socket_close(b);
        return false;
    }

    uint8_t buf[64] = {0};
    int64_t n = socket_recv(b, buf, sizeof(buf));
    if (n != (int64_t)strlen(msg_a) || strncmp((char*)buf, msg_a, (uint64_t)n) != 0) {
        serial_puts("[socket_test] B gak nerima persis apa yang dikirim A\n");
        socket_close(a); socket_close(b);
        return false;
    }

    const char *msg_b = "pong from B";
    socket_send(b, (const uint8_t*)msg_b, strlen(msg_b));
    n = socket_recv(a, buf, sizeof(buf));
    if (n != (int64_t)strlen(msg_b) || strncmp((char*)buf, msg_b, (uint64_t)n) != 0) {
        serial_puts("[socket_test] A gak nerima persis apa yang dikirim B\n");
        socket_close(a); socket_close(b);
        return false;
    }

    socket_close(a);
    if (socket_send(b, (const uint8_t*)"x", 1) != -1) {
        serial_puts("[socket_test] send ke peer tertutup harus gagal\n");
        socket_close(b);
        return false;
    }
    socket_close(b);

    if (!socket_pair_create(&a, &b)) {
        serial_puts("[socket_test] resource pasangan lama tidak dibebaskan\n");
        return false;
    }
    socket_close(a);
    socket_close(b);
    serial_puts("[socket_test] lolos: komunikasi dua-arah lewat pasangan socket lokal.\n");
    return true;
}
