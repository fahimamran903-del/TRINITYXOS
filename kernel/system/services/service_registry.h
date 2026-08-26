/**
 * @file service_registry.h
 * @brief Storage and lookup facility for service descriptors.
 *
 * @details
 * The Service Registry is the framework's single source of truth for
 * "which services exist". It owns a fixed-capacity table of
 * `service_descriptor_t` values and provides registration, removal, and
 * lookup by name or identifier.
 *
 * Design notes:
 *  - The registry stores descriptors BY VALUE, not by pointer. When a
 *    caller registers a descriptor, the registry copies its contents into
 *    an internal slot and returns a pointer to that internal copy. This
 *    means the caller's original descriptor (which may live on the stack
 *    or be a temporary) does not need to outlive the registration call,
 *    and the framework never depends on caller-managed memory lifetime.
 *  - The table has a fixed compile-time capacity
 *    (SERVICE_REGISTRY_MAX_SERVICES). This framework targets a freestanding
 *    kernel environment; a fixed-capacity table avoids any dependency on
 *    dynamic growth policies and keeps worst-case memory usage predictable.
 *  - All public functions are safe to call from multiple execution
 *    contexts; internal state is protected by a mutex.
 *
 * The Service Registry contains no policy (no dependency resolution, no
 * startup ordering, no lifecycle transitions). That logic belongs to
 * service_manager.h, which is implemented in terms of this module.
 *
 * @copyright TRINITYX Technologies. Part of the TRINITY Operating System.
 */

#ifndef TRINITY_SERVICE_REGISTRY_H
#define TRINITY_SERVICE_REGISTRY_H

#include "service_types.h"

/** Maximum number of services the registry can hold simultaneously. */
#define SERVICE_REGISTRY_MAX_SERVICES 64

/**
 * @brief Initializes the Service Registry.
 *
 * Must be called exactly once, before any other service_registry_*() or
 * service_manager_*() function. Safe to call again only after a matching
 * conceptual system reset; calling it twice in normal operation discards
 * all currently registered services.
 */
void service_registry_init(void);

/**
 * @brief Copies `descriptor` into a free registry slot.
 *
 * The following fields of `descriptor` are validated before acceptance:
 *  - `name` must be non-empty and not already used by another registered
 *    service (SERVICE_ERROR_ALREADY_EXISTS otherwise).
 *  - `initialize` and `start` must be non-NULL
 *    (SERVICE_ERROR_INVALID_ARGUMENT otherwise); `update`, `stop`, and
 *    `shutdown` may be NULL.
 *  - `dependency_count` must not exceed SERVICE_MAX_DEPENDENCIES
 *    (SERVICE_ERROR_INVALID_ARGUMENT otherwise).
 *
 * On success, the stored copy's `id` field is assigned a fresh, unique
 * identifier and its `state` field is set to SERVICE_STATE_CREATED,
 * regardless of what the caller supplied in those fields.
 *
 * @param descriptor  Fully populated descriptor to copy into the registry.
 * @param out_id      Optional; receives the assigned identifier on success.
 * @return SERVICE_OK, SERVICE_ERROR_INVALID_ARGUMENT,
 *         SERVICE_ERROR_ALREADY_EXISTS, or SERVICE_ERROR_REGISTRY_FULL.
 */
service_result_t service_registry_add(const service_descriptor_t *descriptor, service_id_t *out_id);

/**
 * @brief Removes the service identified by `id` from the registry.
 *
 * This function only removes the registry entry; it does not invoke any
 * lifecycle callback. Callers that need an orderly teardown must use
 * service_manager_unregister_service() instead, which stops and shuts
 * down the service before removing it.
 *
 * @param id Identifier previously returned by service_registry_add().
 * @return SERVICE_OK or SERVICE_ERROR_NOT_FOUND.
 */
service_result_t service_registry_remove(service_id_t id);

/**
 * @brief Looks up a registered service by name.
 *
 * @param name NUL-terminated service name.
 * @return Pointer to the registry's internal descriptor, or NULL if no
 *         service with that name is registered. The returned pointer is
 *         stable for the lifetime of the service (it is not invalidated
 *         by adding or removing other services), but becomes invalid the
 *         instant this specific service is removed.
 */
service_descriptor_t *service_registry_find_by_name(const char *name);

/**
 * @brief Looks up a registered service by identifier.
 *
 * @param id Identifier previously returned by service_registry_add().
 * @return Pointer to the registry's internal descriptor, or NULL if no
 *         service with that identifier is currently registered.
 */
service_descriptor_t *service_registry_find_by_id(service_id_t id);

/**
 * @brief Returns the number of services currently registered.
 */
uint32_t service_registry_count(void);

/**
 * @brief Returns a pointer to the Nth registered service, for enumeration.
 *
 * Intended for use by service_manager_enumerate_services() and similar
 * diagnostic tooling. Iterating `index` from 0 to
 * service_registry_count()-1 visits every registered service exactly
 * once. The order is the internal storage order and is not guaranteed to
 * relate to registration order, priority, or dependency order.
 *
 * @param index Zero-based index in the range [0, service_registry_count()).
 * @return Pointer to the descriptor at that index, or NULL if `index` is
 *         out of range.
 */
service_descriptor_t *service_registry_get_at(uint32_t index);

#endif /* TRINITY_SERVICE_REGISTRY_H */
