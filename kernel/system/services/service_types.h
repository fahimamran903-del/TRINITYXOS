/**
 * @file service_types.h
 * @brief Core type definitions for the TRINITY Service Framework.
 *
 * @details
 * This header defines the fundamental data types shared by every module
 * of the Service Framework (service_registry, service_manager,
 * service_loader). It has no dependency on any other framework module,
 * so it may be included freely without risk of circular inclusion.
 *
 * This header defines infrastructure only. It contains no application
 * logic and no concrete service implementations. Concrete services are
 * expected to populate a `service_descriptor_t` and submit it to the
 * Service Manager; the framework itself remains service-agnostic.
 *
 * @copyright TRINITYX Technologies. Part of the TRINITY Operating System.
 */

#ifndef TRINITY_SERVICE_TYPES_H
#define TRINITY_SERVICE_TYPES_H

#include <stdint.h>
#include <stdbool.h>

/** Maximum length (including the terminating NUL) of a service name. */
#define SERVICE_NAME_MAX 64

/** Maximum length (including the terminating NUL) of a service description. */
#define SERVICE_DESCRIPTION_MAX 128

/** Maximum length (including the terminating NUL) of a free-form metadata string. */
#define SERVICE_METADATA_STRING_MAX 32

/** Maximum number of direct dependencies a single service may declare. */
#define SERVICE_MAX_DEPENDENCIES 8

/**
 * @brief Opaque numeric identifier assigned to a service upon registration.
 *
 * Identifiers are assigned by the Service Registry and are unique for the
 * lifetime of the running kernel image (they are never reused, even after
 * a service is unregistered). This avoids "stale handle" bugs where an
 * old identifier could accidentally refer to an unrelated service that
 * later reused the same numeric slot.
 */
typedef uint32_t service_id_t;

/** Sentinel value indicating "no service" / an invalid identifier. */
#define SERVICE_ID_INVALID ((service_id_t)0)

/**
 * @brief Lifecycle states of a service.
 *
 * @details
 * A service moves through these states strictly in the order documented
 * below, with two exceptions:
 *  - Any state may transition directly to SERVICE_STATE_FAILED if the
 *    corresponding lifecycle callback reports an error.
 *  - SERVICE_STATE_RUNNING and SERVICE_STATE_PAUSED may transition back
 *    and forth between one another (pause/resume), though pause/resume
 *    control entry points are intentionally not part of this revision of
 *    the framework; SERVICE_STATE_PAUSED is reserved for that purpose.
 *
 * Normal forward lifecycle:
 * @code
 * CREATED -> INITIALIZED -> STARTING -> RUNNING -> STOPPING -> STOPPED
 * @endcode
 */
typedef enum service_state {
    /** The descriptor has been constructed but not yet registered. */
    SERVICE_STATE_CREATED = 0,

    /** The service has been registered and initialize() has completed. */
    SERVICE_STATE_INITIALIZED,

    /** start() is currently executing or about to execute. Used as the
     *  in-progress marker for dependency-cycle detection during ordered
     *  startup (see service_manager_start_service()). */
    SERVICE_STATE_STARTING,

    /** The service has started successfully and is active. */
    SERVICE_STATE_RUNNING,

    /** The service is temporarily suspended. Reserved for future use. */
    SERVICE_STATE_PAUSED,

    /** stop() is currently executing. */
    SERVICE_STATE_STOPPING,

    /** The service has stopped cleanly and may be started again. */
    SERVICE_STATE_STOPPED,

    /** A lifecycle callback reported failure. A failed service must be
     *  explicitly restarted; it is not retried automatically. */
    SERVICE_STATE_FAILED,

    /** Sentinel marking the number of valid states. Not a real state. */
    SERVICE_STATE_COUNT
} service_state_t;

/**
 * @brief Scheduling/startup priority of a service.
 *
 * Priority influences two things:
 *  1. The order in which independent (no unmet dependency) services are
 *     started by service_manager_start_all().
 *  2. Nothing else in this revision of the framework — priority does NOT
 *     currently affect CPU scheduling of the service's own execution
 *     context; that integration is left to the caller.
 *
 * Lower numeric value means higher priority (CRITICAL starts first).
 */
typedef enum service_priority {
    SERVICE_PRIORITY_CRITICAL = 0,
    SERVICE_PRIORITY_HIGH,
    SERVICE_PRIORITY_NORMAL,
    SERVICE_PRIORITY_LOW,
    SERVICE_PRIORITY_IDLE,
    SERVICE_PRIORITY_COUNT
} service_priority_t;

/**
 * @brief Result codes returned by every Service Framework API.
 *
 * Following kernel convention, SERVICE_OK (zero) indicates success and
 * every other value indicates a specific, documented failure reason.
 */
typedef enum service_result {
    /** Operation completed successfully. */
    SERVICE_OK = 0,

    /** A required argument was NULL, empty, or otherwise malformed. */
    SERVICE_ERROR_INVALID_ARGUMENT = -1,

    /** A service with the same name is already registered. */
    SERVICE_ERROR_ALREADY_EXISTS = -2,

    /** No service matches the given name or identifier. */
    SERVICE_ERROR_NOT_FOUND = -3,

    /** The Service Registry has reached SERVICE_REGISTRY_MAX_SERVICES. */
    SERVICE_ERROR_REGISTRY_FULL = -4,

    /** A declared dependency is not registered in the system. */
    SERVICE_ERROR_DEPENDENCY_MISSING = -5,

    /** A circular dependency was detected while resolving start order. */
    SERVICE_ERROR_DEPENDENCY_CYCLE = -6,

    /** The requested operation is not valid for the service's current
     *  lifecycle state (e.g. stopping a service that is not running). */
    SERVICE_ERROR_INVALID_STATE = -7,

    /** The service's initialize() callback reported failure. */
    SERVICE_ERROR_INITIALIZE_FAILED = -8,

    /** The service's start() callback reported failure. */
    SERVICE_ERROR_START_FAILED = -9,

    /** The service's stop() callback reported failure. */
    SERVICE_ERROR_STOP_FAILED = -10,

    /** The operation is a recognized, intentional part of the API surface
     *  but its backend is not implemented in this revision of the
     *  framework (for example, dynamic/hot loading from storage). This is
     *  a documented, permanent-until-implemented result, not a stub. */
    SERVICE_ERROR_NOT_IMPLEMENTED = -11,

    /** One or more dependencies of the requested service could not be
     *  started, so the requested service was not started either. */
    SERVICE_ERROR_DEPENDENCY_START_FAILED = -12
} service_result_t;

/* Forward declaration: the lifecycle callback types below take a pointer
 * to the owning descriptor so a service implementation can access its
 * own metadata/context without relying on global state. */
struct service_descriptor;

/**
 * @brief Initializes a service's internal state.
 *
 * Called exactly once, when the service transitions from
 * SERVICE_STATE_CREATED to SERVICE_STATE_INITIALIZED. This is the place
 * for a service to allocate resources it will hold for its entire
 * lifetime (as opposed to start(), which may be called again after a
 * stop()/restart() cycle).
 *
 * @param self Pointer to the descriptor being initialized.
 * @return SERVICE_OK on success, any other service_result_t on failure.
 */
typedef service_result_t (*service_initialize_fn)(struct service_descriptor *self);

/**
 * @brief Starts (or resumes activity for) a service.
 *
 * Called every time the service transitions into SERVICE_STATE_RUNNING,
 * including after a stop()/restart() cycle. Unlike initialize(), start()
 * may be called more than once over the lifetime of a descriptor.
 *
 * @param self Pointer to the descriptor being started.
 * @return SERVICE_OK on success, any other service_result_t on failure.
 */
typedef service_result_t (*service_start_fn)(struct service_descriptor *self);

/**
 * @brief Periodic update callback for a running service.
 *
 * Invoked by the caller of service_manager_update_all() (typically the
 * kernel's main idle/scheduling loop) for every service currently in
 * SERVICE_STATE_RUNNING. Implementations must not block.
 *
 * @param self         Pointer to the descriptor being updated.
 * @param delta_ticks  Number of timer ticks elapsed since the previous
 *                     call to service_manager_update_all().
 */
typedef void (*service_update_fn)(struct service_descriptor *self, uint64_t delta_ticks);

/**
 * @brief Stops a running service.
 *
 * Called when the service transitions from SERVICE_STATE_RUNNING (via
 * SERVICE_STATE_STOPPING) to SERVICE_STATE_STOPPED. Must release any
 * resource acquired in start() that is not safe to keep across a stop.
 *
 * @param self Pointer to the descriptor being stopped.
 * @return SERVICE_OK on success, any other service_result_t on failure.
 */
typedef service_result_t (*service_stop_fn)(struct service_descriptor *self);

/**
 * @brief Performs final teardown of a service.
 *
 * Called once, when a service is unregistered from the system. Must
 * release any resource acquired in initialize(). A service must already
 * be in SERVICE_STATE_STOPPED (or SERVICE_STATE_FAILED, or
 * SERVICE_STATE_INITIALIZED if it was never started) before shutdown()
 * is invoked; the Service Manager enforces this.
 *
 * @param self Pointer to the descriptor being shut down.
 */
typedef void (*service_shutdown_fn)(struct service_descriptor *self);

/**
 * @brief Free-form authorship and versioning metadata for a service.
 *
 * Metadata is purely descriptive: the framework does not interpret or
 * act on any of these fields. It exists so tooling (a future "service
 * info" shell command, system logs, crash reports) can present useful
 * information about a service without the framework needing to know
 * anything about what the service actually does.
 */
typedef struct service_metadata {
    /** Human-readable author or owning subsystem, e.g. "TRINITYX Technologies". */
    char author[SERVICE_METADATA_STRING_MAX];

    /** Semantic version components. */
    uint32_t version_major;
    uint32_t version_minor;
    uint32_t version_patch;

    /** Free-form build identifier, e.g. a date or commit-like tag. */
    char build_info[SERVICE_METADATA_STRING_MAX];
} service_metadata_t;

/**
 * @brief Complete description of a registrable service.
 *
 * @details
 * A `service_descriptor_t` is the single unit of information the Service
 * Framework operates on. A concrete service (implemented elsewhere,
 * outside this framework) populates one of these structures and submits
 * it via service_manager_register_service(). From that point on, the
 * descriptor stored inside the Service Registry is the framework's own
 * copy; the framework does not retain a pointer into caller-owned memory
 * (see service_registry.h for the ownership rationale).
 *
 * The `context` field is an opaque pointer reserved for the service's
 * private runtime state. The framework never dereferences it; it exists
 * purely so a service's callbacks (which all receive `self`) can recover
 * their own state without relying on file-scope globals.
 */
typedef struct service_descriptor {
    /** Assigned by the registry on successful registration. Callers
     *  populate every other field; this one is output-only and any
     *  caller-supplied value is overwritten during registration. */
    service_id_t id;

    /** Unique, human-readable service name. Uniqueness is enforced by
     *  the registry at registration time. */
    char name[SERVICE_NAME_MAX];

    /** One-line human-readable description of the service's purpose. */
    char description[SERVICE_DESCRIPTION_MAX];

    /** Authorship/versioning metadata. See service_metadata_t. */
    service_metadata_t metadata;

    /** Startup priority. See service_priority_t. */
    service_priority_t priority;

    /** Current lifecycle state. Owned and mutated exclusively by the
     *  Service Manager; callers must treat this as read-only. */
    service_state_t state;

    /** Names of services that must reach SERVICE_STATE_RUNNING before
     *  this service may be started. See service_manager.h for how
     *  dependency resolution and cycle detection work. */
    char dependencies[SERVICE_MAX_DEPENDENCIES][SERVICE_NAME_MAX];

    /** Number of valid entries in `dependencies` (0..SERVICE_MAX_DEPENDENCIES). */
    uint32_t dependency_count;

    /** @name Lifecycle callbacks
     *  initialize() and start()/stop() are mandatory (the registry
     *  rejects a descriptor missing any of them). update() and
     *  shutdown() may be NULL if the service has no periodic work or no
     *  teardown-time resources to release, respectively.
     *  @{ */
    service_initialize_fn initialize;
    service_start_fn      start;
    service_update_fn     update;
    service_stop_fn       stop;
    service_shutdown_fn   shutdown;
    /** @} */

    /** Opaque, service-owned private state. Never touched by the framework. */
    void *context;

    /** Timer tick at which the service most recently entered
     *  SERVICE_STATE_RUNNING. Zero if it has never run. */
    uint64_t last_start_ticks;

    /** Number of times this service has been (re)started, including the
     *  initial start. Incremented by service_manager_start_service(). */
    uint32_t restart_count;
} service_descriptor_t;

#endif /* TRINITY_SERVICE_TYPES_H */
