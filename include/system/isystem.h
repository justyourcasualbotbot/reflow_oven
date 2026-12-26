/**
 * @file isystem.h
 * @brief Base system vtable contract (embedded_c_tech_spec.md §7).
 */
#ifndef WS_ISYSTEM_H
#define WS_ISYSTEM_H

#include <stddef.h>
#include <stdint.h>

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
    /**
     * Prepare the system without starting it.
     *
     * @p cfg is the system's own config struct, or NULL to keep the config from its setup() call.
     * @p user_overrides is that system's slice of saved user settings (NULL and 0 when there are
     * none). A system that cannot apply a setting must return an error rather than ignore it.
     */
    ws_system_error_t (*initialize)(void *self, const void *cfg, const uint8_t *user_overrides,
                                    size_t user_overrides_len);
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
