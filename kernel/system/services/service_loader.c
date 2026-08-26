/**
 * @file service_loader.c
 * @brief Implementation of the Service Loader.
 *
 * @copyright TRINITYX Technologies. Part of the TRINITY Operating System.
 */

#include "service_loader.h"
#include "service_manager.h"
#include <stddef.h>

service_result_t service_loader_load_static(const service_descriptor_t *descriptor, service_id_t *out_id) {
    /* Static loading is, by definition, "the descriptor is already fully
     * formed in memory" — all that remains is validation and registration,
     * which service_manager_register_service() already performs. Routing
     * through the manager (rather than the registry directly) ensures
     * loading a service is always logged consistently, regardless of
     * which loading strategy was used. */
    return service_manager_register_service(descriptor, out_id);
}

service_result_t service_loader_load_from_path(const char *path, service_id_t *out_id) {
    (void)path;
    (void)out_id;

    /* No dynamic/hot-loading backend exists yet in this revision of
     * TRINITY (no service module format, no filesystem-backed loader, no
     * plugin ABI). See the documentation in service_loader.h for why this
     * is a deliberate, stable result rather than a placeholder. */
    return SERVICE_ERROR_NOT_IMPLEMENTED;
}
