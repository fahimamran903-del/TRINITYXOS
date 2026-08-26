/**
 * @file service_framework_test.c
 * @brief Implementation of the Service Framework self-test.
 *
 * @copyright TRINITYX Technologies. Part of the TRINITY Operating System.
 */

#include "service_framework_test.h"
#include "service_types.h"
#include "service_manager.h"
#include "service_registry.h"
#include "service_loader.h"
#include "../../include/serial.h"
#include "../../include/string.h"
#include <stddef.h>

/**
 * @brief Private runtime state for a test-double service.
 *
 * Demonstrates the intended use of `service_descriptor_t::context`: each
 * test service owns one of these, reachable through `self->context`
 * inside its own callbacks, with no reliance on file-scope globals tied
 * to a specific service instance.
 */
typedef struct {
    uint32_t initialize_calls;
    uint32_t start_calls;
    uint32_t update_calls;
    uint32_t stop_calls;
    uint32_t shutdown_calls;
} test_service_state_t;

static test_service_state_t g_beta_state;
static test_service_state_t g_alpha_state;

static bool g_last_check_failed = false;

/**
 * @brief Records and reports a single self-test assertion.
 *
 * @param condition    Result of the check being asserted.
 * @param description  Human-readable description, printed only on failure.
 */
static void expect(bool condition, const char *description) {
    if (!condition) {
        g_last_check_failed = true;
        serial_puts("[service_framework_test] FAILED: ");
        serial_puts(description);
        serial_puts("\n");
    }
}

/* ------------------------------------------------------------------- */
/* Test-double lifecycle callbacks                                     */
/* ------------------------------------------------------------------- */

static service_result_t test_initialize(service_descriptor_t *self) {
    ((test_service_state_t *)self->context)->initialize_calls++;
    return SERVICE_OK;
}

static service_result_t test_start(service_descriptor_t *self) {
    ((test_service_state_t *)self->context)->start_calls++;
    return SERVICE_OK;
}

static void test_update(service_descriptor_t *self, uint64_t delta_ticks) {
    (void)delta_ticks;
    ((test_service_state_t *)self->context)->update_calls++;
}

static service_result_t test_stop(service_descriptor_t *self) {
    ((test_service_state_t *)self->context)->stop_calls++;
    return SERVICE_OK;
}

static void test_shutdown(service_descriptor_t *self) {
    ((test_service_state_t *)self->context)->shutdown_calls++;
}

/**
 * @brief Populates a minimal, valid test-double descriptor.
 */
static void make_test_descriptor(service_descriptor_t *out, const char *name, void *context) {
    memset(out, 0, sizeof(*out));
    strncpy(out->name, name, SERVICE_NAME_MAX - 1);
    strncpy(out->description, "service framework self-test double", SERVICE_DESCRIPTION_MAX - 1);
    out->priority = SERVICE_PRIORITY_NORMAL;
    out->initialize = test_initialize;
    out->start = test_start;
    out->update = test_update;
    out->stop = test_stop;
    out->shutdown = test_shutdown;
    out->context = context;
}

bool service_framework_self_test(void) {
    serial_puts("[service_framework_test] running self-test...\n");
    g_last_check_failed = false;

    service_manager_init();

    memset(&g_beta_state, 0, sizeof(g_beta_state));
    memset(&g_alpha_state, 0, sizeof(g_alpha_state));

    /* --- registration --------------------------------------------- */
    service_descriptor_t beta_desc;
    make_test_descriptor(&beta_desc, "beta", &g_beta_state);

    service_descriptor_t alpha_desc;
    make_test_descriptor(&alpha_desc, "alpha", &g_alpha_state);
    strncpy(alpha_desc.dependencies[0], "beta", SERVICE_NAME_MAX - 1);
    alpha_desc.dependency_count = 1;

    service_id_t beta_id = SERVICE_ID_INVALID;
    service_id_t alpha_id = SERVICE_ID_INVALID;

    expect(service_manager_register_service(&beta_desc, &beta_id) == SERVICE_OK,
           "beta should register successfully");
    expect(beta_id != SERVICE_ID_INVALID, "beta should receive a valid identifier");

    expect(service_manager_register_service(&alpha_desc, &alpha_id) == SERVICE_OK,
           "alpha should register successfully");

    expect(service_manager_register_service(&beta_desc, NULL) == SERVICE_ERROR_ALREADY_EXISTS,
           "registering beta twice should fail with SERVICE_ERROR_ALREADY_EXISTS");

    /* --- dependency-ordered startup --------------------------------- */
    expect(service_manager_start_service(alpha_id) == SERVICE_OK,
           "starting alpha should succeed and transitively start beta");

    service_descriptor_t *beta = service_manager_find_service("beta");
    service_descriptor_t *alpha = service_manager_find_service("alpha");
    expect(beta != NULL && beta->state == SERVICE_STATE_RUNNING,
           "beta should be RUNNING after alpha was started");
    expect(alpha != NULL && alpha->state == SERVICE_STATE_RUNNING,
           "alpha should be RUNNING after being started");
    expect(g_beta_state.start_calls == 1, "beta start() should have been invoked exactly once");
    expect(g_alpha_state.start_calls == 1, "alpha start() should have been invoked exactly once");

    /* --- update dispatch --------------------------------------------- */
    service_manager_update_all(1);
    expect(g_beta_state.update_calls == 1, "beta update() should be invoked while RUNNING");
    expect(g_alpha_state.update_calls == 1, "alpha update() should be invoked while RUNNING");

    /* --- missing dependency ------------------------------------------ */
    service_descriptor_t orphan_desc;
    make_test_descriptor(&orphan_desc, "orphan", NULL);
    strncpy(orphan_desc.dependencies[0], "does_not_exist", SERVICE_NAME_MAX - 1);
    orphan_desc.dependency_count = 1;

    service_id_t orphan_id = SERVICE_ID_INVALID;
    expect(service_manager_register_service(&orphan_desc, &orphan_id) == SERVICE_OK,
           "orphan should register successfully (dependency existence is not checked at registration time)");
    expect(service_manager_start_service(orphan_id) == SERVICE_ERROR_DEPENDENCY_MISSING,
           "starting orphan should fail with SERVICE_ERROR_DEPENDENCY_MISSING");

    /* --- circular dependency ------------------------------------------ */
    service_descriptor_t cyclic_a_desc, cyclic_b_desc;
    make_test_descriptor(&cyclic_a_desc, "cyclic_a", NULL);
    strncpy(cyclic_a_desc.dependencies[0], "cyclic_b", SERVICE_NAME_MAX - 1);
    cyclic_a_desc.dependency_count = 1;

    make_test_descriptor(&cyclic_b_desc, "cyclic_b", NULL);
    strncpy(cyclic_b_desc.dependencies[0], "cyclic_a", SERVICE_NAME_MAX - 1);
    cyclic_b_desc.dependency_count = 1;

    service_id_t cyclic_a_id = SERVICE_ID_INVALID;
    service_manager_register_service(&cyclic_a_desc, &cyclic_a_id);
    service_manager_register_service(&cyclic_b_desc, NULL);

    expect(service_manager_start_service(cyclic_a_id) == SERVICE_ERROR_DEPENDENCY_CYCLE,
           "starting a circularly-dependent service should fail with SERVICE_ERROR_DEPENDENCY_CYCLE");

    /* --- stop / restart ------------------------------------------------ */
    expect(service_manager_stop_service(alpha_id) == SERVICE_OK, "stopping alpha should succeed");
    expect(alpha->state == SERVICE_STATE_STOPPED, "alpha should be STOPPED after being stopped");
    expect(g_alpha_state.stop_calls == 1, "alpha stop() should have been invoked exactly once");

    expect(service_manager_stop_service(alpha_id) == SERVICE_ERROR_INVALID_STATE,
           "stopping an already-stopped service should fail with SERVICE_ERROR_INVALID_STATE");

    expect(service_manager_restart_service(alpha_id) == SERVICE_OK, "restarting alpha should succeed");
    expect(alpha->state == SERVICE_STATE_RUNNING, "alpha should be RUNNING again after restart");
    expect(g_alpha_state.start_calls == 2, "alpha start() should have been invoked a second time after restart");
    expect(alpha->restart_count == 2, "alpha restart_count should reflect two successful starts");

    /* --- enumeration ---------------------------------------------------- */
    service_descriptor_t *enumerated[SERVICE_REGISTRY_MAX_SERVICES];
    uint32_t enumerated_count = service_manager_enumerate_services(enumerated, SERVICE_REGISTRY_MAX_SERVICES);
    expect(enumerated_count == service_registry_count(),
           "enumerate_services should return exactly as many entries as are registered");

    /* --- future dynamic loading integration point ----------------------- */
    expect(service_loader_load_from_path("/system/services/example.svc", NULL) == SERVICE_ERROR_NOT_IMPLEMENTED,
           "dynamic loading should report SERVICE_ERROR_NOT_IMPLEMENTED until a loader backend exists");

    /* --- unregistration --------------------------------------------------- */
    uint32_t count_before_cleanup = service_registry_count();
    expect(service_manager_unregister_service(alpha_id) == SERVICE_OK, "unregistering alpha should succeed");
    expect(g_alpha_state.stop_calls == 2, "alpha stop() should run once more during unregistration");
    expect(g_alpha_state.shutdown_calls == 1, "alpha shutdown() should have been invoked exactly once");
    expect(service_manager_find_service("alpha") == NULL, "alpha should no longer be found after unregistration");
    expect(service_registry_count() == count_before_cleanup - 1,
           "registry count should decrease by exactly one after unregistering alpha");

    service_manager_unregister_service(beta_id);
    service_manager_unregister_service(orphan_id);
    service_manager_unregister_service(cyclic_a_id);
    service_id_t cyclic_b_id = service_manager_find_service("cyclic_b")->id;
    service_manager_unregister_service(cyclic_b_id);

    if (g_last_check_failed) {
        serial_puts("[service_framework_test] one or more checks failed.\n");
        return false;
    }

    serial_puts("[service_framework_test] all checks passed.\n");
    serial_puts("Service Framework Stable\n");
    return true;
}
