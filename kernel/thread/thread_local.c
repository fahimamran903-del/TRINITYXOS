#include "thread_local.h"
#include "../process/process.h"
#include <stddef.h>

void tls_set(void *data) {
    pcb_t *p = get_current_process();
    if (p) p->tls_data = data;
}

void *tls_get(void) {
    pcb_t *p = get_current_process();
    return p ? p->tls_data : NULL;
}
