#include "driver_manager.h"
#include "../include/serial.h"
#include <stddef.h>

static driver_t g_drivers[DRIVER_MANAGER_MAX];
static int g_count = 0;

int driver_register(const char *name, driver_ops_t ops) {
    if (g_count >= DRIVER_MANAGER_MAX) return -1;
    g_drivers[g_count].name = name;
    g_drivers[g_count].ops = ops;
    g_drivers[g_count].started = false;
    g_count++;
    return 0;
}

void driver_manager_start_all(void) {
    for (int i = 0; i < g_count; i++) {
        driver_t *d = &g_drivers[i];
        int rc = d->ops.init ? d->ops.init() : 0;
        if (rc != 0) {
            serial_puts("[driver] "); serial_puts(d->name); serial_puts(" init gagal\n");
            continue;
        }
        rc = d->ops.start ? d->ops.start() : 0;
        d->started = (rc == 0);
        serial_puts("[driver] "); serial_puts(d->name);
        serial_puts(d->started ? " start ok\n" : " start gagal\n");
    }
}

driver_t *driver_find(const char *name) {
    for (int i = 0; i < g_count; i++) {
        const char *a = g_drivers[i].name, *b = name;
        while (*a && *b && *a == *b) { a++; b++; }
        if (*a == *b) return &g_drivers[i];
    }
    return NULL;
}

int driver_count(void) { return g_count; }
driver_t *driver_get(int idx) { return (idx >= 0 && idx < g_count) ? &g_drivers[idx] : NULL; }
