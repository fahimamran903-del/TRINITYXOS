#ifndef TRINITYX_SHARED_MEMORY_H
#define TRINITYX_SHARED_MEMORY_H
#include <stdint.h>
#include <stdbool.h>
#include "../process/process.h"

#define SHM_MAX_COUNT 16

typedef int32_t shm_id_t;
#define SHM_ID_INVALID (-1)

/* Bikin region shared memory 'size' byte (dibulatkan ke kelipatan
 * halaman). Belum dipetakan ke proses manapun sampe dipanggil shm_map(). */
shm_id_t shm_create(uint64_t size);

/* Petain region 'id' ke address space 'proc' pada alamat virtual
 * 'vaddr'. Bisa dipanggil buat lebih dari satu proses ke region yang
 * SAMA — itu intinya shared memory (dua proses liat fisik yang sama). */
bool shm_map(shm_id_t id, pcb_t *proc, uint64_t vaddr, bool writable);

void shm_destroy(shm_id_t id);

bool shared_memory_self_test(void);

#endif
