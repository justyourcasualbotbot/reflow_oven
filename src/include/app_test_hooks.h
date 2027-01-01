/**
 * @file app_test_hooks.h
 * @brief Host-only access to the running application, for whole-system tests and the simulator.
 *
 * Never compiled into target firmware.
 */
#ifndef WS_APP_TEST_HOOKS_H
#define WS_APP_TEST_HOOKS_H

#if !defined(REFLOW_PLATFORM_HOST)
#error "app_test_hooks.h is host-only"
#endif

#include <stdbool.h>

#include <host_link.h>
#include <oven_control.h>
#include <safety_monitor.h>
#include <ws/bus/bus.h>

/** @brief The application's own bus; valid after ws_app_start(). */
ws_bus_t *ws_app_test_bus(void);
ws_oven_control_t *ws_app_test_oven_control(void);
const ws_safety_monitor_t *ws_app_test_safety_monitor(void);
const ws_host_link_t *ws_app_test_host_link(void);

/** @brief Keep running after the first step. Without it, a host build stops after one step. */
void ws_app_test_keep_running(bool keep);

#endif /* WS_APP_TEST_HOOKS_H */
