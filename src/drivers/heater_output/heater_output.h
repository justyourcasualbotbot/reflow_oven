/**
 * @file heater_output.h
 * @brief Zero-crossing SSR time-proportional windowed heater output driver (P3.S1.T1 / T2).
 *
 * Portable: no HAL, board, or project headers. The SSR pin, the periodic tick, and the
 * critical section are injected through ws_heater_output_cfg_t, so the board layer stays
 * the only owner of the pin and one image can run several instances.
 *
 * Why slow time-proportional windowing instead of fast PWM:
 *   The D2410PG solid-state relay is a zero-crossing triac SSR on 50 Hz mains
 *   (20 ms full AC cycle / 10 ms half-cycle). Fast kHz PWM beats against mains
 *   zero-crossings, causing erratic power delivery and EMI. A 2 s control window
 *   ticked at 20 ms (100 full AC cycles per window) gives 1% integer duty steps,
 *   deterministic window boundaries, and minimum-off-time protection.
 *
 * Three independent things must all hold before the SSR can turn on:
 *   1. Not inhibited. Init and ws_heater_output_force_off() latch an inhibit that only
 *      ws_heater_output_release() lifts, so a control task that was interrupted halfway
 *      through enable() or set_duty() cannot undo a safety trip.
 *   2. Enabled, through ws_heater_output_enable(out, true).
 *   3. A non-zero duty refreshed within command_timeout_ms. A frozen control task
 *      therefore loses the heater even though the tick interrupt keeps running.
 */
#ifndef WS_HEATER_OUTPUT_H
#define WS_HEATER_OUTPUT_H

#include <stdbool.h>
#include <stdint.h>

#include <ws/error/error.h>

#ifdef __cplusplus
extern "C" {
#endif

/** @brief Maximum commanded duty in permille (1000 == 100.0%). */
#define WS_HEATER_DUTY_MAX_PERMILLE (1000u)

typedef enum {
    WS_HEATER_OUT_OK = 0,
    WS_HEATER_OUT_BAD_CONFIG, /**< NULL handle/cfg, invalid config, or duty > 1000. */
    WS_HEATER_OUT_NOT_INIT, /**< Operation called before ws_heater_output_init(). */
    WS_HEATER_OUT_HW_FAULT, /**< The injected tick source failed to start. */
    WS_HEATER_OUT_INHIBITED, /**< Refused: a safety kill is latched (see release()). */
    WS_HEATER_OUT_BUSY, /**< Not possible while the output is enabled. */
} ws_heater_output_err_t;
WS_ERROR_TYPE(ws_heater_output_err_t, ws_heater_output_error_t);

/** @brief Drive the SSR. Must be ISR-safe and must not call back into this driver. */
typedef void (*ws_heater_ssr_write_fn_t)(void *ctx, bool on);

/** @brief Start the periodic tick that calls ws_heater_output_tick(). Returns false on failure. */
typedef bool (*ws_heater_tick_start_fn_t)(void *ctx);
/** @brief Stop the periodic tick. */
typedef void (*ws_heater_tick_stop_fn_t)(void *ctx);

/** @brief Nestable critical section that also excludes the tick interrupt. */
typedef uint32_t (*ws_heater_lock_fn_t)(void);
typedef void (*ws_heater_unlock_fn_t)(uint32_t state);

/**
 * @brief Optional notification at the start of every control window (tick context).
 *
 * Telemetry only. Never use it as proof that the control loop is alive: it keeps firing
 * from the tick interrupt when the control task has frozen.
 */
typedef void (*ws_heater_window_cb_t)(void *ctx, uint16_t duty_permille, uint32_t window_ms,
                                      uint32_t window_count);

typedef struct {
    uint32_t window_ms; /**< Control window duration in ms (e.g. 2000 ms). */
    uint32_t tick_ms; /**< Interval between ws_heater_output_tick() calls; divides window_ms. */
    uint32_t min_off_ms; /**< Minimum OFF hold time after any ON->OFF transition (ms). */
    uint32_t min_on_ms; /**< Minimum ON pulse width; smaller non-zero slivers suppress to OFF. */
    uint32_t command_timeout_ms; /**< Heater drops OFF if set_duty() is not repeated in time. */
    ws_heater_ssr_write_fn_t write_ssr; /**< SSR sink (required). */
    void *write_ssr_ctx;
    ws_heater_tick_start_fn_t tick_start; /**< Set both tick hooks, or neither when the caller */
    ws_heater_tick_stop_fn_t tick_stop; /**< drives ws_heater_output_tick() itself. */
    void *tick_ctx;
    ws_heater_lock_fn_t lock; /**< Set both. Required with tick hooks; may only be NULL when */
    ws_heater_unlock_fn_t unlock; /**< every call comes from a single context. */
    ws_heater_window_cb_t on_window; /**< Optional window-start callback (may be NULL). */
    void *on_window_ctx;
} ws_heater_output_cfg_t;

typedef struct {
    bool initialized;
    bool inhibited; /**< Safety kill latched; only ws_heater_output_release() clears it. */
    bool enabled;
    bool ssr_on;
    bool command_expired; /**< Duty was dropped because set_duty() stopped arriving. */
    uint16_t active_duty_permille;
    uint16_t pending_duty_permille;
    uint32_t active_on_ms;
    uint32_t window_elapsed_ms;
    uint32_t min_off_remaining_ms;
    uint32_t window_count;
} ws_heater_output_state_t;

typedef struct {
    ws_heater_output_cfg_t cfg;
    ws_heater_output_state_t st;
    uint32_t max_nonfull_on_ms;
    uint32_t command_age_ms;
    bool window_active;
    bool tick_running;
} ws_heater_output_t;

/** @brief Default timing (2000/20/200/100 ms, 3000 ms command timeout). Hooks are left NULL. */
ws_heater_output_cfg_t ws_heater_output_default_cfg(void);

/**
 * @brief Validate the config and drive the SSR OFF.
 *
 * The output starts INHIBITED and disabled. @p out must be zero-initialized before its first
 * init; re-initializing a live handle first stops its tick and turns the SSR off.
 */
ws_heater_output_error_t ws_heater_output_init(ws_heater_output_t *out,
                                               const ws_heater_output_cfg_t *cfg);

/**
 * @brief Enable or disable windowed SSR output.
 *
 * Enabling fails with WS_HEATER_OUT_INHIBITED while a safety kill is latched. Disabling turns
 * the SSR OFF immediately, stops the tick, and clears the commanded duty, so a later enable
 * never resumes an old duty.
 */
ws_heater_output_error_t ws_heater_output_enable(ws_heater_output_t *out, bool enable);

/**
 * @brief Change the control window length without touching the safety inhibit.
 *
 * Only while the output is disabled: fails with WS_HEATER_OUT_BUSY otherwise, and with
 * WS_HEATER_OUT_BAD_CONFIG if the length does not suit the tick and the minimum pulse times.
 */
ws_heater_output_error_t ws_heater_output_set_window(ws_heater_output_t *out, uint32_t window_ms);

/**
 * @brief Command a new heater duty cycle in permille (0..1000) and refresh the command timeout.
 *
 * - Non-zero duties latch at the next window boundary (or on the first tick after enable), and
 *   fail with WS_HEATER_OUT_INHIBITED while a safety kill is latched.
 * - `duty_permille == 0` turns the SSR OFF immediately and is always accepted.
 */
ws_heater_output_error_t ws_heater_output_set_duty(ws_heater_output_t *out, uint16_t duty_permille);

/**
 * @brief Safety kill: SSR OFF now, tick stopped, output disabled, and inhibit latched.
 *
 * Callable from any context. A no-op on a NULL or uninitialized handle, so fault paths must
 * also drive the pin OFF through the board layer.
 */
void ws_heater_output_force_off(ws_heater_output_t *out);

/**
 * @brief Lift the inhibit. The output stays disabled with zero duty until commanded again.
 *
 * Only the safety owner may call this, from the same context that calls force_off().
 */
void ws_heater_output_release(ws_heater_output_t *out);

/** @brief Advance the window state machine by one `cfg.tick_ms` slot. */
void ws_heater_output_tick(ws_heater_output_t *out);

/** @brief Return true if @p out is initialized, enabled, and currently driving the SSR ON. */
bool ws_heater_output_is_on(const ws_heater_output_t *out);

/** @brief Capture a consistent snapshot of the driver's current state. */
ws_heater_output_error_t ws_heater_output_get_state(const ws_heater_output_t *out,
                                                    ws_heater_output_state_t *state);

#ifdef __cplusplus
}
#endif

#endif /* WS_HEATER_OUTPUT_H */
