/**
 * @file service_framework_test.h
 * @brief Self-test for the Service Framework infrastructure.
 *
 * @details
 * This module exercises the Service Framework end-to-end using minimal
 * test-double service descriptors (no-op callbacks with observable side
 * effects limited to updating counters). It is verification code for the
 * framework itself and does not constitute, and must not be mistaken
 * for, an actual system service — it is not registered as part of normal
 * kernel startup, only invoked once, explicitly, during boot diagnostics.
 *
 * @copyright TRINITYX Technologies. Part of the TRINITY Operating System.
 */

#ifndef TRINITY_SERVICE_FRAMEWORK_TEST_H
#define TRINITY_SERVICE_FRAMEWORK_TEST_H

#include <stdbool.h>

/**
 * @brief Runs the Service Framework self-test.
 *
 * Exercises registration, dependency-ordered startup, update dispatch,
 * stop, restart, cycle detection, and unregistration. On success, prints
 * "Service Framework Stable" to the kernel serial console, following the
 * same convention used by the kernel's other subsystem self-tests.
 *
 * @return true if every check passed, false otherwise (with a diagnostic
 *         message already written to the serial console describing the
 *         first failure encountered).
 */
bool service_framework_self_test(void);

#endif /* TRINITY_SERVICE_FRAMEWORK_TEST_H */
