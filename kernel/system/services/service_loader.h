/**
 * @file service_loader.h
 * @brief Loading strategies for getting a service descriptor into the
 *        Service Manager.
 *
 * @details
 * The Service Loader exists to decouple "how a service descriptor was
 * obtained" from "how it is validated and registered". Today, the only
 * supported strategy is static loading: a service is compiled directly
 * into the kernel image and its descriptor is a compile-time constant
 * (or is trivially constructed at boot time) that the caller passes to
 * service_loader_load_static().
 *
 * This module is deliberately structured so that a future dynamic loader
 * — one that reads a service module from a filesystem image, verifies
 * it, and constructs a descriptor for it at run time (hot-loading), or a
 * future plugin architecture that resolves service entry points through
 * an IPC-published interface — can be added as an additional loading
 * strategy (e.g. service_loader_load_from_path()) without changing the
 * Service Manager or Service Registry at all: both strategies converge on
 * the same service_manager_register_service() call.
 *
 * @copyright TRINITYX Technologies. Part of the TRINITY Operating System.
 */

#ifndef TRINITY_SERVICE_LOADER_H
#define TRINITY_SERVICE_LOADER_H

#include "service_types.h"

/**
 * @brief Loads a statically-defined service descriptor into the system.
 *
 * This is the loading strategy used by every service in the current
 * revision of TRINITY: the descriptor already exists in memory (typically
 * as a compile-time constant owned by the service's own translation
 * unit), and loading simply means validating and registering it.
 *
 * This function performs the same validation as
 * service_manager_register_service() (which it calls internally) and
 * exists as a distinct entry point so that call sites can express their
 * intent ("I am loading a statically-linked service") independently of
 * the underlying registration mechanism, which may change if additional
 * loading strategies are introduced.
 *
 * @param descriptor Fully populated descriptor describing the service.
 * @param out_id     Optional; receives the assigned identifier on success.
 * @return SERVICE_OK, SERVICE_ERROR_INVALID_ARGUMENT,
 *         SERVICE_ERROR_ALREADY_EXISTS, or SERVICE_ERROR_REGISTRY_FULL.
 */
service_result_t service_loader_load_static(const service_descriptor_t *descriptor, service_id_t *out_id);

/**
 * @brief Reserved integration point for future dynamic/hot loading.
 *
 * @details
 * TRINITY does not yet have a service module format, a filesystem-backed
 * loader, or a plugin ABI, so this function cannot do anything useful
 * yet. It exists now, with a stable signature, so that:
 *  - Call sites that will eventually load services dynamically (e.g. a
 *    future shell command such as `service load /system/services/foo.svc`)
 *    can be written today against a permanent API.
 *  - When a dynamic loader backend is implemented, only this function's
 *    body needs to change; every caller remains source-compatible.
 *
 * This function always returns SERVICE_ERROR_NOT_IMPLEMENTED. This is a
 * deliberate, documented, and permanent-until-implemented result code —
 * not a placeholder awaiting a forgotten follow-up. Callers must treat
 * SERVICE_ERROR_NOT_IMPLEMENTED as a normal, expected outcome until a
 * dynamic loader backend is introduced in a future revision of TRINITY.
 *
 * @param path    NUL-terminated path to a service module. Ignored in
 *                this revision.
 * @param out_id  Ignored in this revision.
 * @return Always SERVICE_ERROR_NOT_IMPLEMENTED in this revision.
 */
service_result_t service_loader_load_from_path(const char *path, service_id_t *out_id);

#endif /* TRINITY_SERVICE_LOADER_H */
