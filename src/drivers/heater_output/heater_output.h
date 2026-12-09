/**
 * @file heater_output.h
 * @brief Zero-crossing SSR time-proportional windowed heater output driver (P3.S1.T1).
 *
 * Behavioral interface: physically HAL-free so systems (`oven_control`,
 * `safety_monitor`, `reflow_core`) never pull in `<ws/hal/...>` or `board_pins.h`.
 * HAL `WS_TIMER_6` and board SSR GPIO (`PF12` on NUCLEO-F767ZI, `PI2` on
 * STM32F746G-DISCO) stay PRIVATE to `src/drivers/heater_output/heater_output.c`
 * inside the `reflow_drivers` target.
 *
 * Why slow time-proportional windowing instead of fast PWM:
 *   The D2410PG solid-state relay is a zero-crossing triac SSR on 50 Hz mains
 *   (20 ms full AC cycle / 10 ms half-cycle). Fast kHz PWM beats against mains
 *   zero-crossings, causing erratic power delivery and EMI. A 2 s control window
 *   ticked at 20 ms (100 full AC cycles per window) gives 1% integer duty steps,
 *   deterministic window boundaries, minimum-off-time protection, and default-off
 *   safety at init/reset.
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
    WS_HEATER_OUT_BAD_CONFIG, /**< NULL handle/cfg, invalid timing geometry, or duty > 1000. */
    WS_HEATER_OUT_NOT_INIT, /**< Operation called before ws_heater_output_init(). */
    WS_HEATER_OUT_HW_FAULT, /**< Underlying HAL GPIO or TIM6 error. */
} ws_heater_output_err_t;
WS_ERROR_TYPE(ws_heater_output_err_t, ws_heater_output_error_t);

/** @brief Optional SSR drive callback (NULL uses the active board's SSR GPIO). */
typedef void (*ws_heater_ssr_write_fn_t)(void *ctx, bool on);

/**
 * @brief Optional notification invoked at the start of every latched control window.
 *
 * When `use_hw_timer == true`, this callback runs in `TIM6` ISR context — keep
 * handlers non-blocking and minimal (e.g. set a flag or `ws_bus_publish_from_isr`).
 */
typedef void (*ws_heater_window_cb_t)(void *ctx, uint16_t duty_permille, uint32_t window_ms,
                                      uint32_t window_count);

typedef struct {
    uint32_t window_ms; /**< Control window duration in ms (e.g. 2000 ms). */
    uint32_t tick_ms; /**< Timer tick interval in ms (e.g. 20 ms; must divide window_ms). */
    uint32_t min_off_ms; /**< Minimum OFF hold time after any ON->OFF transition (ms). */
    uint32_t min_on_ms; /**< Minimum ON pulse width; smaller non-zero slivers suppress to OFF. */
    bool use_hw_timer; /**< true: bind HAL TIM6; false: caller drives ws_heater_output_tick(). */
    ws_heater_ssr_write_fn_t write_ssr; /**< Optional custom SSR sink (NULL = board SSR GPIO). */
    void *write_ssr_ctx;
    ws_heater_window_cb_t on_window; /**< Optional window-start callback (may be NULL). */
    void *on_window_ctx;
} ws_heater_output_cfg_t;

typedef struct {
    bool initialized;
    bool enabled;
    bool ssr_on;
    uint16_t active_duty_permille;
    uint16_t pending_duty_permille;
    uint32_t active_on_ms;
    uint32_t window_elapsed_ms;
    uint32_t min_off_remaining_ms;
    uint32_t window_count;
} ws_heater_output_state_t;

typedef struct {
    ws_heater_output_cfg_t cfg;
    uint32_t max_nonfull_on_ms;
    volatile bool initialized;
    volatile bool enabled;
    volatile bool ssr_on;
    volatile bool window_active;
    volatile bool immediate_off_req;
    volatile bool hw_timer_running;
    volatile uint16_t active_duty_permille;
    volatile uint16_t pending_duty_permille;
    volatile uint32_t active_on_ms;
    volatile uint32_t window_elapsed_ms;
    volatile uint32_t min_off_remaining_ms;
    volatile uint32_t window_count;
} ws_heater_output_t;

/** @brief Return Tier-1 compile-time default configuration (2000 ms / 20 ms / 200 ms / 100 ms). */
ws_heater_output_cfg_t ws_heater_output_default_cfg(void);

/**
 * @brief Validate config, initialize SSR output LOW (default-OFF), and prepare timer (stopped).
 *
 * Output remains DISABLED and physical SSR stays OFF until ws_heater_output_enable(out, true).
 */
ws_heater_output_error_t ws_heater_output_init(ws_heater_output_t *out,
                                               const ws_heater_output_cfg_t *cfg);

/**
 * @brief Enable or disable windowed SSR output.
 *
 * Disabling (`enable == false`) immediately drives the physical SSR OFF, stops the
 * hardware timer (if used), and arms `min_off_ms` if the SSR was ON.
 */
ws_heater_output_error_t ws_heater_output_enable(ws_heater_output_t *out, bool enable);

/**
 * @brief Command a new heater duty cycle in permille (0..1000).
 *
 * - Non-zero duties buffer in `pending_duty_permille` and latch atomically at the
 *   next window boundary (or immediately on the first tick after enable).
 * - `duty_permille == 0` drives the physical SSR OFF immediately (never waits for
 *   the current 2 s window to finish) and arms `min_off_ms` if the SSR was ON.
 */
ws_heater_output_error_t ws_heater_output_set_duty(ws_heater_output_t *out, uint16_t duty_permille);

/**
 * @brief Unconditional safety kill: disable output, stop timer, and force SSR OFF immediately.
 *
 * Safe to call from fault paths even if @p out is NULL or uninitialized (forces the
 * hardware SSR pin LOW if already configured).
 */
void ws_heater_output_force_off(ws_heater_output_t *out);

/**
 * @brief Advance the window state machine by one `cfg.tick_ms` slot.
 *
 * Invoked automatically from the `TIM6` ISR when `use_hw_timer == true`, or directly
 * by host tests / deterministic schedulers when `use_hw_timer == false`.
 */
void ws_heater_output_tick(ws_heater_output_t *out);

/** @brief Return true if @p out is initialized, enabled, and currently driving the SSR ON. */
bool ws_heater_output_is_on(const ws_heater_output_t *out);

/** @brief Capture a snapshot of the driver's current state. */
ws_heater_output_error_t ws_heater_output_get_state(const ws_heater_output_t *out,
                                                    ws_heater_output_state_t *state);

#ifdef __cplusplus
}
#endif

#endif /* WS_HEATER_OUTPUT_H */
