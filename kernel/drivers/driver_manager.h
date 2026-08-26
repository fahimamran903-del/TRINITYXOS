#ifndef TRINITYX_DRIVER_MANAGER_H
#define TRINITYX_DRIVER_MANAGER_H
#include <stdint.h>
#include <stdbool.h>

typedef struct {
    int  (*init)(void);
    int  (*start)(void);
    int  (*stop)(void);
    int64_t (*read)(uint64_t offset, uint64_t size, uint8_t *buf);
    int64_t (*write)(uint64_t offset, uint64_t size, const uint8_t *buf);
} driver_ops_t;

typedef struct {
    const char *name;
    driver_ops_t ops;
    bool started;
} driver_t;

#define DRIVER_MANAGER_MAX 32

/* Daftarin driver ke manager. Belum langsung init/start — panggil
 * driver_manager_start_all() setelah semua kedaftar. */
int driver_register(const char *name, driver_ops_t ops);

/* init() + start() semua driver terdaftar, secara urut. */
void driver_manager_start_all(void);

driver_t *driver_find(const char *name);
int driver_count(void);
driver_t *driver_get(int idx);

#endif
