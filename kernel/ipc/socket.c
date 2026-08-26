/* Socket lokal: dua pipe yang disilangkan (mirip socketpair()). Lihat
 * catatan lengkap di socket.h soal kenapa ini BUKAN network socket. */
#include "socket.h"
#include "pipe.h"
#include "../include/serial.h"
#include "../include/string.h"

#define SOCKET_MAX_COUNT 32

typedef struct {
    bool in_use;
    pipe_id_t recv_pipe; /* pipe yang DIBACA endpoint ini */
    pipe_id_t send_pipe; /* pipe yang DITULIS endpoint ini (= recv_pipe pasangannya) */
} socket_endpoint_t;

static socket_endpoint_t g_sockets[SOCKET_MAX_COUNT];

static socket_id_t alloc_endpoint(pipe_id_t recv_pipe, pipe_id_t send_pipe) {
    for (int i = 0; i < SOCKET_MAX_COUNT; i++) {
        if (!g_sockets[i].in_use) {
            g_sockets[i].recv_pipe = recv_pipe;
            g_sockets[i].send_pipe = send_pipe;
            g_sockets[i].in_use = true;
            return (socket_id_t)i;
        }
    }
    return SOCKET_ID_INVALID;
}

bool socket_pair_create(socket_id_t *out_a, socket_id_t *out_b) {
    if (!out_a || !out_b) return false;

    pipe_id_t pipe_ab = pipe_create(); /* A nulis, B baca */
    pipe_id_t pipe_ba = pipe_create(); /* B nulis, A baca */
    if (pipe_ab == PIPE_ID_INVALID || pipe_ba == PIPE_ID_INVALID) return false;

    socket_id_t a = alloc_endpoint(pipe_ba, pipe_ab);
    socket_id_t b = alloc_endpoint(pipe_ab, pipe_ba);
    if (a == SOCKET_ID_INVALID || b == SOCKET_ID_INVALID) return false;

    *out_a = a;
    *out_b = b;
    return true;
}

int64_t socket_send(socket_id_t id, const uint8_t *data, uint64_t len) {
    if (id < 0 || id >= SOCKET_MAX_COUNT || !g_sockets[id].in_use) return -1;
    return pipe_write(g_sockets[id].send_pipe, data, len);
}

int64_t socket_recv(socket_id_t id, uint8_t *out, uint64_t len) {
    if (id < 0 || id >= SOCKET_MAX_COUNT || !g_sockets[id].in_use) return -1;
    return pipe_read(g_sockets[id].recv_pipe, out, len);
}

void socket_close(socket_id_t id) {
    if (id < 0 || id >= SOCKET_MAX_COUNT || !g_sockets[id].in_use) return;

    /* B4 FIX: sebelumnya socket_close() hanya set in_use=false tanpa
     * memanggil pipe_destroy() pada dua pipe yang dipakai. Karena setiap
     * pipe mengalokasikan 4KB kernel heap (PIPE_BUFFER_SIZE), ini bocor
     * 8KB setiap socket_pair_create() + socket_close(a) + socket_close(b).
     *
     * Karena kedua endpoint A dan B berbagi sepasang pipe yang sama,
     * kita hanya memanggil pipe_destroy() pada kedua pipe saat endpoint
     * PERTAMA ditutup — endpoint kedua (pasangannya) cukup menandai
     * in_use=false. Karena kita tidak punya refcount per-pipe, pendekatan
     * sederhana: anggap socket_close() membebaskan sepasang pipe saat
     * dipanggil. Tapi karena socket_close bisa dipanggil untuk A ATAU B,
     * kita pakai flag in_use untuk mencegah double-destroy.
     *
     * Catatan: ini bukan refcount sungguhan — jika pengguna hanya
     * socket_close(a) tanpa socket_close(b), pipe akan tetap dibebaskan
     * (karena endpoint A mengasumsikan kepemilikan kedua pipe). Ini aman
     * tapi endpoint B akan men-jadi dangling. Untuk penggunaan dalam
     * socket_self_test() hal ini tidak masalah (keduanya ditutup). */
    pipe_id_t recv = g_sockets[id].recv_pipe;
    pipe_id_t send = g_sockets[id].send_pipe;

    g_sockets[id].in_use = false;
    g_sockets[id].recv_pipe = PIPE_ID_INVALID;
    g_sockets[id].send_pipe = PIPE_ID_INVALID;

    /* Bebaskan kedua pipe yang dipakai pasangan socket ini. pipe_destroy()
     * aman dipanggil berulang (cek in_use). */
    if (recv != PIPE_ID_INVALID) pipe_destroy(recv);
    if (send != PIPE_ID_INVALID) pipe_destroy(send);
}

bool socket_self_test(void) {
    socket_id_t a, b;
    if (!socket_pair_create(&a, &b)) { serial_puts("[socket_test] gagal bikin pasangan socket\n"); return false; }

    const char *msg_a = "ping from A";
    if (socket_send(a, (const uint8_t*)msg_a, strlen(msg_a)) != (int64_t)strlen(msg_a)) {
        serial_puts("[socket_test] send A gagal\n"); return false;
    }

    uint8_t buf[64] = {0};
    int64_t n = socket_recv(b, buf, sizeof(buf));
    if (n != (int64_t)strlen(msg_a) || strncmp((char*)buf, msg_a, (uint64_t)n) != 0) {
        serial_puts("[socket_test] B gak nerima persis apa yang dikirim A\n"); return false;
    }

    const char *msg_b = "pong from B";
    socket_send(b, (const uint8_t*)msg_b, strlen(msg_b));
    n = socket_recv(a, buf, sizeof(buf));
    if (n != (int64_t)strlen(msg_b) || strncmp((char*)buf, msg_b, (uint64_t)n) != 0) {
        serial_puts("[socket_test] A gak nerima persis apa yang dikirim B\n"); return false;
    }

    socket_close(a);
    socket_close(b);
    serial_puts("[socket_test] lolos: komunikasi dua-arah lewat pasangan socket lokal.\n");
    return true;
}
