/**
 * @file service_manager.c
 * @brief Implementation of the Service Manager lifecycle orchestration layer.
 *
 * @copyright TRINITYX Technologies. Part of the TRINITY Operating System.
 */

#include "service_manager.h"
#include "service_registry.h"
#include "../../include/serial.h"
#include "../../include/timer.h"
#include "../../include/string.h"
#include <stddef.h>

/** Framework-level tag used for log messages not tied to one service. */
static const char *const SERVICE_MANAGER_LOG_TAG = "service_manager";

/** Currently installed log hook. NULL disables logging. */
static service_log_hook_fn g_log_hook = NULL;

/**
 * @brief Default log hook: writes to the kernel serial console.
 *
 * Installed automatically by service_manager_init(). Follows the same
 * "[component] message" convention used throughout the rest of the
 * kernel's serial diagnostics.
 */
static void service_manager_default_log_hook(const char *service_name, const char *message) {
    serial_puts("[service:");
    serial_puts(service_name ? service_name : "?");
    serial_puts("] ");
    serial_puts(message ? message : "");
    serial_puts("\n");
}

/**
 * @brief Routes a message through the currently installed log hook.
 *
 * Internal helper; every lifecycle transition and error in this file is
 * reported through this single choke point so that log formatting stays
 * consistent and so a future dedicated logging service can intercept
 * every framework event by installing its own hook.
 */
static void log_event(const char *service_name, const char *message) {
    if (g_log_hook) {
        g_log_hook(service_name, message);
    }
}

void service_manager_init(void) {
    service_registry_init();
    g_log_hook = service_manager_default_log_hook;
    log_event(SERVICE_MANAGER_LOG_TAG, "service framework initialized");
}

void service_manager_set_log_hook(service_log_hook_fn hook) {
    g_log_hook = hook;
}

service_result_t service_manager_register_service(const service_descriptor_t *descriptor, service_id_t *out_id) {
    service_id_t assigned_id = SERVICE_ID_INVALID;
    service_result_t result = service_registry_add(descriptor, &assigned_id);

    if (result == SERVICE_OK) {
        log_event(descriptor ? descriptor->name : "?", "registered");
        if (out_id) {
            *out_id = assigned_id;
        }
    } else {
        log_event(SERVICE_MANAGER_LOG_TAG, "service registration failed");
    }

    return result;
}

/**
 * @brief Recursive worker behind service_manager_start_service().
 *
 * @param service Descriptor to start. Must be non-NULL.
 * @param depth   Current recursion depth, used only to bound worst-case
 *                recursion in addition to the STARTING-state cycle
 *                check; dependency chains are expected to be shallow.
 * @return SERVICE_OK or a documented error code (see
 *         service_manager_start_service() for the full contract).
 */
static service_result_t start_service_recursive(service_descriptor_t *service, uint32_t depth) {
    if (service->state == SERVICE_STATE_RUNNING) {
        return SERVICE_OK;
    }

    if (service->state == SERVICE_STATE_STARTING) {
        /* This service is already being started further up the current
         * call stack, meaning we reached it again while resolving its own
         * dependency chain: a circular dependency. */
        log_event(service->name, "circular dependency detected");
        return SERVICE_ERROR_DEPENDENCY_CYCLE;
    }

    /* A conservative recursion bound. SERVICE_REGISTRY_MAX_SERVICES is a
     * hard upper bound on how many distinct services could appear on any
     * dependency chain, since a well-formed (acyclic) chain cannot revisit
     * the same service twice. */
    if (depth > SERVICE_REGISTRY_MAX_SERVICES) {
        log_event(service->name, "dependency resolution exceeded maximum depth");
        return SERVICE_ERROR_DEPENDENCY_CYCLE;
    }

    if (service->state == SERVICE_STATE_CREATED) {
        service_result_t init_result = service->initialize(service);
        if (init_result != SERVICE_OK) {
            service->state = SERVICE_STATE_FAILED;
            log_event(service->name, "initialize() failed");
            return SERVICE_ERROR_INITIALIZE_FAILED;
        }
        service->state = SERVICE_STATE_INITIALIZED;
        log_event(service->name, "initialized");
    }

    /*
     * The service is marked STARTING here, BEFORE dependency resolution
     * begins — not just before start() is invoked. This is what makes
     * cycle detection actually trigger: if resolving a dependency leads
     * back to this same service, the check at the top of this function
     * sees SERVICE_STATE_STARTING and reports the cycle immediately,
     * instead of recursing into an unbounded chain of re-entrant calls
     * that would otherwise only be caught later by the depth guard (by
     * which point the specific cycle has already been buried under many
     * layers of "dependency failed" translations).
     */
    service->state = SERVICE_STATE_STARTING;

    for (uint32_t i = 0; i < service->dependency_count; i++) {
        service_descriptor_t *dependency = service_registry_find_by_name(service->dependencies[i]);
        if (!dependency) {
            service->state = SERVICE_STATE_FAILED;
            log_event(service->name, "dependency not registered");
            return SERVICE_ERROR_DEPENDENCY_MISSING;
        }

        if (dependency->state != SERVICE_STATE_RUNNING) {
            service_result_t dep_result = start_service_recursive(dependency, depth + 1);
            if (dep_result != SERVICE_OK) {
                service->state = SERVICE_STATE_FAILED;
                if (dep_result == SERVICE_ERROR_DEPENDENCY_CYCLE) {
                    /* Propagate the cycle verbatim: this is the specific,
                     * actionable diagnosis, and translating it into the
                     * more generic DEPENDENCY_START_FAILED at every level
                     * of the call chain would hide it from the original
                     * caller. */
                    log_event(service->name, "circular dependency detected");
                    return SERVICE_ERROR_DEPENDENCY_CYCLE;
                }
                log_event(service->name, "dependency failed to start");
                return SERVICE_ERROR_DEPENDENCY_START_FAILED;
            }
        }
    }

    log_event(service->name, "starting");

    service_result_t start_result = service->start(service);
    if (start_result != SERVICE_OK) {
        service->state = SERVICE_STATE_FAILED;
        log_event(service->name, "start() failed");
        return SERVICE_ERROR_START_FAILED;
    }

    service->state = SERVICE_STATE_RUNNING;
    service->last_start_ticks = timer_get_ticks();
    service->restart_count++;
    log_event(service->name, "running");

    return SERVICE_OK;
}

service_result_t service_manager_start_service(service_id_t id) {
    service_descriptor_t *service = service_registry_find_by_id(id);
    if (!service) {
        return SERVICE_ERROR_NOT_FOUND;
    }
    return start_service_recursive(service, 0);
}

service_result_t service_manager_stop_service(service_id_t id) {
    service_descriptor_t *service = service_registry_find_by_id(id);
    if (!service) {
        return SERVICE_ERROR_NOT_FOUND;
    }

    if (service->state != SERVICE_STATE_RUNNING && service->state != SERVICE_STATE_PAUSED) {
        return SERVICE_ERROR_INVALID_STATE;
    }

    service->state = SERVICE_STATE_STOPPING;
    log_event(service->name, "stopping");

    if (service->stop) {
        service_result_t stop_result = service->stop(service);
        if (stop_result != SERVICE_OK) {
            service->state = SERVICE_STATE_FAILED;
            log_event(service->name, "stop() failed");
            return SERVICE_ERROR_STOP_FAILED;
        }
    }

    service->state = SERVICE_STATE_STOPPED;
    log_event(service->name, "stopped");

    return SERVICE_OK;
}

service_result_t service_manager_restart_service(service_id_t id) {
    service_descriptor_t *service = service_registry_find_by_id(id);
    if (!service) {
        return SERVICE_ERROR_NOT_FOUND;
    }

    if (service->state == SERVICE_STATE_RUNNING || service->state == SERVICE_STATE_PAUSED) {
        service_result_t stop_result = service_manager_stop_service(id);
        if (stop_result != SERVICE_OK) {
            return stop_result;
        }
    }

    log_event(service->name, "restarting");
    return service_manager_start_service(id);
}

service_result_t service_manager_unregister_service(service_id_t id) {
    service_descriptor_t *service = service_registry_find_by_id(id);
    if (!service) {
        return SERVICE_ERROR_NOT_FOUND;
    }

    if (service->state == SERVICE_STATE_RUNNING || service->state == SERVICE_STATE_PAUSED) {
        service_result_t stop_result = service_manager_stop_service(id);
        if (stop_result != SERVICE_OK) {
            return stop_result;
        }
    }

    if (service->shutdown) {
        service->shutdown(service);
    }
    log_event(service->name, "shut down");

    service_result_t remove_result = service_registry_remove(id);
    if (remove_result == SERVICE_OK) {
        log_event(SERVICE_MANAGER_LOG_TAG, "unregistered");
    }
    return remove_result;
}

service_descriptor_t *service_manager_find_service(const char *name) {
    return service_registry_find_by_name(name);
}

uint32_t service_manager_enumerate_services(service_descriptor_t **out_array, uint32_t max_count) {
    if (!out_array) {
        return 0;
    }

    uint32_t total = service_registry_count();
    uint32_t limit = (total < max_count) ? total : max_count;

    for (uint32_t i = 0; i < limit; i++) {
        out_array[i] = service_registry_get_at(i);
    }

    return limit;
}

service_result_t service_manager_start_all(void) {
    log_event(SERVICE_MANAGER_LOG_TAG, "starting all registered services");

    bool any_failed = false;

    for (uint32_t priority = 0; priority < SERVICE_PRIORITY_COUNT; priority++) {
        uint32_t total = service_registry_count();
        for (uint32_t i = 0; i < total; i++) {
            service_descriptor_t *service = service_registry_get_at(i);
            if (!service || (uint32_t)service->priority != priority) {
                continue;
            }
            if (service->state == SERVICE_STATE_RUNNING) {
                continue;
            }

            service_result_t result = start_service_recursive(service, 0);
            if (result != SERVICE_OK) {
                any_failed = true;
            }
        }
    }

    log_event(SERVICE_MANAGER_LOG_TAG, any_failed ? "startup completed with failures" : "startup completed");
    return any_failed ? SERVICE_ERROR_START_FAILED : SERVICE_OK;
}

void service_manager_update_all(uint64_t delta_ticks) {
    uint32_t total = service_registry_count();
    for (uint32_t i = 0; i < total; i++) {
        service_descriptor_t *service = service_registry_get_at(i);
        if (!service) {
            continue;
        }
        if (service->state != SERVICE_STATE_RUNNING) {
            continue;
        }
        if (service->update) {
            service->update(service, delta_ticks);
        }
    }
}

void service_manager_stop_all(void) {
    log_event(SERVICE_MANAGER_LOG_TAG, "stopping all running services");

    uint32_t total = service_registry_count();
    for (uint32_t i = 0; i < total; i++) {
        service_descriptor_t *service = service_registry_get_at(i);
        if (!service) {
            continue;
        }
        if (service->state != SERVICE_STATE_RUNNING && service->state != SERVICE_STATE_PAUSED) {
            continue;
        }
        service_manager_stop_service(service->id);
    }
}
