/**
 * @file service_manager.h
 * @brief Lifecycle orchestration for services registered with the
 *        Service Registry.
 *
 * @details
 * The Service Manager is the policy layer of the Service Framework. It is
 * implemented in terms of service_registry.h (storage/lookup) and adds:
 *  - Lifecycle transitions (CREATED -> INITIALIZED -> STARTING -> RUNNING
 *    -> STOPPING -> STOPPED, with FAILED reachable from any transition),
 *    invoking each service's own callbacks at the correct point.
 *  - Dependency validation: a service cannot be started until every
 *    service named in its `dependencies` list is itself RUNNING; the
 *    manager starts missing dependencies automatically, and detects
 *    circular dependencies rather than recursing forever.
 *  - Startup ordering: service_manager_start_all() starts every
 *    registered service, honoring both dependencies and
 *    service_priority_t, without requiring the caller to compute an
 *    order by hand.
 *  - Automatic logging hooks: every lifecycle transition and error is
 *    reported through a single pluggable hook (service_log_hook_fn), so
 *    the destination (serial console, an in-memory ring buffer, a future
 *    dedicated logging service) can be changed without touching this file.
 *
 * This module contains no application logic and starts no concrete
 * service on its own; callers (application/service code, or kernel boot
 * sequencing code) decide which services exist and when to start them.
 *
 * @copyright TRINITYX Technologies. Part of the TRINITY Operating System.
 */

#ifndef TRINITY_SERVICE_MANAGER_H
#define TRINITY_SERVICE_MANAGER_H

#include "service_types.h"

/**
 * @brief Signature for a Service Framework log hook.
 *
 * @param service_name  Name of the service the message concerns, or a
 *                       framework-level tag (e.g. "service_manager") for
 *                       messages not tied to a single service.
 * @param message       NUL-terminated, human-readable message. The hook
 *                       must not retain this pointer beyond the call, as
 *                       it may reference a stack-allocated buffer.
 */
typedef void (*service_log_hook_fn)(const char *service_name, const char *message);

/**
 * @brief Initializes the Service Manager and the Service Registry it
 *        depends on.
 *
 * Must be called exactly once during kernel startup, before any other
 * service_manager_*() function. Installs a default log hook that writes
 * to the kernel serial console; use service_manager_set_log_hook() to
 * override it.
 */
void service_manager_init(void);

/**
 * @brief Installs the hook used for automatic lifecycle logging.
 *
 * Passing NULL disables logging entirely (calls become no-ops) without
 * requiring callers elsewhere in the framework to change.
 *
 * @param hook Function to invoke for every logged event, or NULL.
 */
void service_manager_set_log_hook(service_log_hook_fn hook);

/**
 * @brief Registers a new service with the framework.
 *
 * Thin wrapper over service_registry_add() that additionally emits a
 * log event. See service_registry_add() for the full validation and
 * error contract.
 *
 * @param descriptor Fully populated descriptor describing the service.
 * @param out_id     Optional; receives the assigned identifier on success.
 * @return SERVICE_OK, SERVICE_ERROR_INVALID_ARGUMENT,
 *         SERVICE_ERROR_ALREADY_EXISTS, or SERVICE_ERROR_REGISTRY_FULL.
 */
service_result_t service_manager_register_service(const service_descriptor_t *descriptor, service_id_t *out_id);

/**
 * @brief Unregisters a service, performing an orderly shutdown first.
 *
 * If the service is SERVICE_STATE_RUNNING or SERVICE_STATE_PAUSED, it is
 * stopped first (invoking stop()). Its shutdown() callback, if any, is
 * then invoked, and finally the descriptor is removed from the registry.
 *
 * @param id Identifier of the service to unregister.
 * @return SERVICE_OK, SERVICE_ERROR_NOT_FOUND, or
 *         SERVICE_ERROR_STOP_FAILED if stop() reported failure (in which
 *         case the service is left in SERVICE_STATE_FAILED and is NOT
 *         removed from the registry, so its resources are not silently
 *         leaked without the caller being informed).
 */
service_result_t service_manager_unregister_service(service_id_t id);

/**
 * @brief Starts a single service, transitively starting its dependencies.
 *
 * @details
 * Resolution proceeds as follows:
 *  1. If the service is already SERVICE_STATE_RUNNING, this function
 *     returns SERVICE_OK immediately (starting an already-running
 *     service is not an error; it is idempotent).
 *  2. If the service has never been initialized
 *     (SERVICE_STATE_CREATED), initialize() is invoked first. Failure
 *     leaves the service in SERVICE_STATE_FAILED and aborts with
 *     SERVICE_ERROR_INITIALIZE_FAILED.
 *  3. Every name in the service's `dependencies` list is resolved via
 *     service_registry_find_by_name(); a missing dependency aborts with
 *     SERVICE_ERROR_DEPENDENCY_MISSING.
 *  4. Each dependency that is not already RUNNING is started recursively
 *     by this same function. If a dependency is currently
 *     SERVICE_STATE_STARTING, a circular dependency has been detected
 *     (this service is, transitively, its own dependency) and the call
 *     aborts with SERVICE_ERROR_DEPENDENCY_CYCLE without recursing
 *     further. If any dependency fails to start, the call aborts with
 *     SERVICE_ERROR_DEPENDENCY_START_FAILED.
 *  5. The service's own state is set to SERVICE_STATE_STARTING and its
 *     start() callback is invoked. On success the state becomes
 *     SERVICE_STATE_RUNNING, `last_start_ticks` and `restart_count` are
 *     updated, and SERVICE_OK is returned. On failure the state becomes
 *     SERVICE_STATE_FAILED and SERVICE_ERROR_START_FAILED is returned.
 *
 * @param id Identifier of the service to start.
 * @return SERVICE_OK on success, or one of the error codes described above.
 */
service_result_t service_manager_start_service(service_id_t id);

/**
 * @brief Stops a single running service.
 *
 * Only valid when the service is SERVICE_STATE_RUNNING or
 * SERVICE_STATE_PAUSED (SERVICE_ERROR_INVALID_STATE otherwise). Does not
 * stop or otherwise affect any other service that depends on this one;
 * callers that need "stop this service and everything that depends on
 * it" must compute that set themselves using service_manager_enumerate_services().
 *
 * @param id Identifier of the service to stop.
 * @return SERVICE_OK, SERVICE_ERROR_NOT_FOUND,
 *         SERVICE_ERROR_INVALID_STATE, or SERVICE_ERROR_STOP_FAILED.
 */
service_result_t service_manager_stop_service(service_id_t id);

/**
 * @brief Stops and then starts a service again.
 *
 * Equivalent to service_manager_stop_service() followed by
 * service_manager_start_service(), except that a service which is not
 * currently running is simply started (stopping is skipped rather than
 * treated as an error). `restart_count` is incremented by the underlying
 * start.
 *
 * @param id Identifier of the service to restart.
 * @return Same result codes as service_manager_start_service(), plus
 *         any error service_manager_stop_service() can return.
 */
service_result_t service_manager_restart_service(service_id_t id);

/**
 * @brief Looks up a registered service by name.
 *
 * Thin wrapper over service_registry_find_by_name(), provided so callers
 * only need to depend on this header for routine use of the framework.
 *
 * @param name NUL-terminated service name.
 * @return Pointer to the service's descriptor, or NULL if not found.
 */
service_descriptor_t *service_manager_find_service(const char *name);

/**
 * @brief Copies pointers to every registered service into `out_array`.
 *
 * @param out_array  Caller-provided array of at least `max_count` pointers.
 * @param max_count  Capacity of `out_array`.
 * @return The number of pointers written, which is
 *         min(service_registry_count(), max_count).
 */
uint32_t service_manager_enumerate_services(service_descriptor_t **out_array, uint32_t max_count);

/**
 * @brief Starts every registered service in dependency- and
 *        priority-respecting order.
 *
 * @details
 * Services are started in ascending service_priority_t order (CRITICAL
 * first). Within a given priority, services are attempted in registry
 * enumeration order. Each individual start goes through
 * service_manager_start_service(), so dependencies belonging to a
 * lower-priority service are still started on demand even if that
 * lower-priority service is otherwise processed later.
 *
 * A service whose start fails (for any reason) is left in
 * SERVICE_STATE_FAILED and does not prevent other, independent services
 * from being started; service_manager_start_all() always attempts every
 * registered service exactly once and only reports the outcome.
 *
 * @return SERVICE_OK if every registered service reached
 *         SERVICE_STATE_RUNNING, or SERVICE_ERROR_START_FAILED if at
 *         least one service ended in SERVICE_STATE_FAILED. In the latter
 *         case, callers may enumerate services and inspect `state` to
 *         determine exactly which ones failed.
 */
service_result_t service_manager_start_all(void);

/**
 * @brief Invokes update() for every service currently running.
 *
 * Intended to be called once per iteration of the kernel's idle/scheduling
 * loop. Services in any state other than SERVICE_STATE_RUNNING are
 * skipped. Services whose `update` callback is NULL are skipped.
 *
 * @param delta_ticks Number of timer ticks elapsed since the previous call.
 */
void service_manager_update_all(uint64_t delta_ticks);

/**
 * @brief Stops every running service.
 *
 * Intended for orderly system shutdown. Iterates every registered
 * service and stops it if it is SERVICE_STATE_RUNNING or
 * SERVICE_STATE_PAUSED. Stop failures are logged but do not halt the
 * iteration; every service is given the chance to stop.
 */
void service_manager_stop_all(void);

#endif /* TRINITY_SERVICE_MANAGER_H */
