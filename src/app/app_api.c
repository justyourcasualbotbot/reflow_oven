/**
 * @file app_api.c
 * @brief Hidden application implementation (embedded_c_tech_spec.md §8.2).
 *
 * Physically HAL-free: includes only <user_api.h>, <board.h>, <app_cfg.h>, and
 * non-HAL base libraries. Wires board startup + bus once at boot.
 */
#include <stddef.h>

#include <user_api.h>
#include <board.h>
#include <app_cfg.h>
#include <ws/bus/bus.h>

static const ws_bus_cfg_t k_bus_cfg = {
    .max_subscribers = 8u,
    .now_us = ws_board_time_us,
};

static ws_bus_t s_bus;
static bool s_running = false;
static bool s_hello_emitted = false;

ws_app_error_t ws_app_start(const char *config_path)
{
    if (config_path == NULL || config_path[0] == '\0') {
        return WS_ERR(ws_app_error_t, WS_APP_CONFIG_NOT_FOUND, WS_SEVERITY_FATAL,
                      "config_path is NULL or empty", "ws_app.start");
    }
    if (s_running) {
        return WS_ERR(ws_app_error_t, WS_APP_ALREADY_RUNNING, WS_SEVERITY_RECOVERABLE,
                      "application already running", "ws_app.start");
    }

    if (WS_FAILED(ws_board_init())) {
        return WS_ERR(ws_app_error_t, WS_APP_BOARD_INIT_FAILED, WS_SEVERITY_FATAL,
                      "board startup failed", "ws_app.start");
    }
    if (WS_FAILED(ws_bus_init(&s_bus, &k_bus_cfg))) {
        return WS_ERR(ws_app_error_t, WS_APP_SYSTEM_INIT_FAILED, WS_SEVERITY_FATAL,
                      "bus init failed", "ws_app.start");
    }

    s_running = true;
    s_hello_emitted = false;

#if WS_CFG_CONSOLE_ENABLE
    (void)ws_board_console_write("reflow_oven: hello world\n");
    s_hello_emitted = true;
#endif
    return WS_ERR_OK(ws_app_error_t);
}

ws_app_error_t ws_app_stop(void)
{
    if (!s_running) {
        return WS_ERR(ws_app_error_t, WS_APP_NOT_RUNNING, WS_SEVERITY_RECOVERABLE,
                      "application not running", "ws_app.stop");
    }
    s_running = false;
    return WS_ERR_OK(ws_app_error_t);
}

ws_app_status_t ws_app_status(void)
{
    const ws_app_status_t st = {
        .running = s_running,
        .healthy_systems = 0u,
        .degraded_systems = 0u,
        .degraded_detail = NULL,
    };
    return st;
}

void ws_app_step(void)
{
    if (!s_running) {
        return;
    }
    (void)ws_bus_dispatch(&s_bus);
#if defined(REFLOW_PLATFORM_HOST)
    /* On host smoke runs, stop cleanly after emitting the hello banner. */
    if (s_hello_emitted) {
        s_running = false;
    }
#else
    (void)s_hello_emitted;
    ws_board_delay_ms(1000u);
#endif
}

void ws_app_panic(const char *reason)
{
    s_running = false;
#if WS_CFG_CONSOLE_ENABLE
    (void)ws_board_console_write("PANIC: ");
    (void)ws_board_console_write(reason != NULL ? reason : "unknown");
    (void)ws_board_console_write("\n");
#else
    (void)reason;
#endif
#if !defined(REFLOW_PLATFORM_HOST)
    for (;;) {
        /* Safe halt until watchdog reset lands in Phase 2. */
    }
#endif
}
