/**
 * @file user_api.h
 * @brief Public application contract — the ONLY authored header app/main.c may include (§8.1).
 */
#ifndef WS_USER_API_H
#define WS_USER_API_H

#include <stdbool.h>
#include <stdint.h>

#include <ws/error/error.h>
#include <user_types.h>

typedef enum {
    WS_APP_OK = 0,
    WS_APP_CONFIG_NOT_FOUND,
    WS_APP_CONFIG_INVALID,
    WS_APP_BOARD_INIT_FAILED,
    WS_APP_SYSTEM_INIT_FAILED,
    WS_APP_ALREADY_RUNNING,
    WS_APP_NOT_RUNNING,
} ws_app_err_t;
WS_ERROR_TYPE(ws_app_err_t, ws_app_error_t);

typedef struct {
    bool running;
    uint8_t healthy_systems;
    uint8_t degraded_systems;
    const char *degraded_detail;
} ws_app_status_t;

/** @brief Start everything. The configuration is compiled in (config/firmware/app_cfg.h). */
ws_app_error_t ws_app_start(void);
ws_app_error_t ws_app_stop(void);
ws_app_status_t ws_app_status(void);
void ws_app_step(void);
/** @brief Heater OFF, report @p reason, and stop here. The watchdog, once running, resets the MCU.
 */
_Noreturn void ws_app_panic(const char *reason);

#endif /* WS_USER_API_H */
