/**
 * @file isystem.h
 * @brief Base system vtable contract (embedded_c_tech_spec.md §7).
 */
#ifndef WS_ISYSTEM_H
#define WS_ISYSTEM_H

#include <ws/error/error.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    WS_SYSTEM_OK = 0,
    WS_SYSTEM_INIT_FAILED,
    WS_SYSTEM_START_FAILED,
    WS_SYSTEM_STOP_FAILED,
    WS_SYSTEM_INVALID_STATE,
} ws_system_err_t;
WS_ERROR_TYPE(ws_system_err_t, ws_system_error_t);

typedef enum {
    WS_HEALTH_HEALTHY = 0,
    WS_HEALTH_DEGRADED,
    WS_HEALTH_STOPPED,
    WS_HEALTH_FAILED,
} ws_health_t;

typedef struct {
    ws_health_t state;
    const char *detail;
} ws_health_status_t;

typedef struct ws_isystem ws_isystem_t;
struct ws_isystem {
    ws_system_error_t (*initialize)(void *self, const char *config_path,
                                    const char *user_overrides);
    ws_system_error_t (*start)(void *self);
    ws_system_error_t (*stop)(void *self);

    const char *(*name)(const void *self);
    const char *(*version)(const void *self);
    ws_health_status_t (*health)(const void *self);
};

#ifdef __cplusplus
}
#endif

#endif /* WS_ISYSTEM_H */
