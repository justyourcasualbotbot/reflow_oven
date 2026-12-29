/**
 * @file safety_monitor.h
 * @brief Independent safety watchdog system (P2.S3.T1 / P2.S3.T2).
 *
 * Enforces the mandatory F1-F5 safety fault-injection matrix (testing_spec.md §4):
 *   - F1: SENSOR_OPEN / SENSOR_SHORT / SENSOR_NOISE / SPI_COMM -> output OFF;
 *         clear only after a fresh valid sample returns.
 *   - F2: SENSOR_STALE (no valid sample within stale timeout) -> output OFF.
 *   - F3: RUNAWAY_DETECTED (slope > limit while heating) -> output OFF;
 *         latched, requires explicit ResetFault (ClearFault is refused).
 *   - F4: OVERTEMP (temp > max threshold) -> output OFF; clear only after cooling.
 *   - F5: OUTPUT_TIMEOUT (output commanded ON without window heartbeat) -> output OFF.
 *   - F15: NO_TEMP_RISE (high duty, temperature not rising: probe fell out, or the
 *         heater is dead) -> output OFF; latched, requires ResetFault.
 *   - F16: UNCOMMANDED_HEAT (temperature climbing while commanded OFF: SSR or Q1 failed
 *         ON) -> early alarm; latched, requires ResetFault. Firmware cannot open a
 *         shorted SSR, so the K1 thermal cut-out stays the real protection.
 *
 * Every temperature limit uses the hotter of the calibrated and the uncalibrated reading,
 * so a user calibration offset can never raise the real trip point.
 *
 * The output is held OFF from initialize() until a first valid sample arrives.
 *
 * Faults that need ResetFault survive an app restart (setup, initialize, start). They live in RAM,
 * so an MCU reset still clears them.
 *
 * SetSafetyLimits may make F2, F3 and F4 stricter than the configuration, never looser (lead
 * decision, 2026-12-30). A new configuration in setup() or initialize() undoes it.
 *
 * Shares ZERO mutable state with oven_control or temp_sampling. Communicates
 * exclusively via ws-bus (8 x 32 B DropOldest inbound queue) and forces the
 * heater output OFF directly through its injected force_output_off callback.
 */
#ifndef WS_SAFETY_MONITOR_H
#define WS_SAFETY_MONITOR_H

#include <stdbool.h>
#include <stdint.h>

#include <isystem.h>
#include <reflow_events.h>
#include <ws/bus/bus.h>

#ifdef __cplusplus
extern "C" {
#endif

/** @brief Temperatures kept across the sliding F16 window. */
#define WS_SAFETY_IDLE_ANCHORS 8u

typedef void (*ws_safety_force_off_fn_t)(void *ctx);
/** @brief Lift the output hold (e.g. ws_heater_output_release()). Must not turn the heater on. */
typedef void (*ws_safety_release_fn_t)(void *ctx);

typedef enum {
    WS_SAFETY_OK = 0,
    WS_SAFETY_BAD_CONFIG,
    WS_SAFETY_NOT_RUNNING,
    WS_SAFETY_BAD_COMMAND, /**< Payload has the wrong size. */
    WS_SAFETY_LIMIT_OUT_OF_RANGE, /**< Looser than the configuration, or below the floor. */
    WS_SAFETY_SETTINGS_LOCKED, /**< A run is active. */
} ws_safety_err_t;
WS_ERROR_TYPE(ws_safety_err_t, ws_safety_error_t);

typedef struct {
    ws_bus_t *bus;
    uint64_t (*now_us)(void);
    ws_safety_force_off_fn_t force_output_off; /**< Hardware-safe SSR-OFF callback (required). */
    void *force_output_off_ctx;
    /** Called once when output becomes allowed again, from the same context as the trips, so
     *  a release can never race a trip. Optional: NULL when the sink has no latch. */
    ws_safety_release_fn_t release_output;
    void *release_output_ctx;

    /** While this returns true, SetSafetyLimits is refused. It has no say in any trip.
     *  Optional: NULL never locks. */
    bool (*settings_locked)(void *ctx);
    void *settings_locked_ctx;
    ws_safety_limits_t limit_floor; /**< The strictest limits SetSafetyLimits accepts. */

    /* The three limits a user may tighten (project_understanding.md §12). */
    ws_temp_centi_c_t max_temp_centi_c; /**< F4 overtemp threshold in C * 100. */
    ws_temp_centi_c_t max_runaway_slope_centi_c_per_min; /**< F3 runaway slope in C*100 / min. */
    uint32_t runaway_window_ms; /**< F3 min elapsed window (ms) for slope calculation. */
    uint32_t sensor_stale_timeout_ms; /**< F2 max elapsed time (ms) without valid sample. */
    uint32_t output_timeout_ms; /**< F5 max elapsed time (ms) without window heartbeat while ON. */

    /* F15 no-temperature-rise check (no_rise_window_ms == 0 disables it). */
    uint32_t no_rise_window_ms; /**< Time at high duty within which temperature must rise. */
    ws_temp_centi_c_t no_rise_min_centi_c; /**< Rise expected inside that window. */
    uint8_t no_rise_duty_percent; /**< Duty (1..100) at or above which the check runs. */

    /* F16 uncommanded-heat check (idle_rise_window_ms == 0 disables it). */
    uint32_t idle_rise_grace_ms; /**< Residual heat allowance after the heater goes OFF. */
    uint32_t idle_rise_window_ms; /**< Sliding window for the rise below (0, or >=
                                     WS_SAFETY_IDLE_ANCHORS). */
    ws_temp_centi_c_t idle_rise_max_centi_c; /**< Rise that trips while commanded OFF. */
} ws_safety_cfg_t;

typedef struct {
    const ws_isystem_t *vtable;
    ws_safety_cfg_t cfg; /**< The limits in here are the ones in force. */
    ws_safety_limits_t ceiling; /**< The configured limits: no command can go above them. */
    bool initialized;
    bool running;

    /* Per-system inbound queue (8 x 32 B, DropOldest per project_understanding.md §3.3). */
    ws_msg_header_t q_headers[WS_SAFETY_MONITOR_QUEUE_DEPTH];
    uint16_t q_lens[WS_SAFETY_MONITOR_QUEUE_DEPTH];
    bool q_dispatched[WS_SAFETY_MONITOR_QUEUE_DEPTH];
    uint8_t q_payloads[WS_SAFETY_MONITOR_QUEUE_DEPTH * WS_SAFETY_MONITOR_QUEUE_PAYLOAD];
    ws_queue_storage_t q_storage;
    ws_queue_t inbound_queue;

    /* Fault state bitmasks indexed by (1u << ws_fault_code_t). */
    uint16_t active_fault_mask;
    uint16_t reset_required_mask;
    uint32_t trip_count;
    uint32_t clear_count;
    uint32_t force_off_count;

    /* Independent sensor / thermal / window tracking (zero shared state with oven_control). */
    bool sensor_currently_valid;
    bool has_valid_temp;
    ws_temp_centi_c_t last_valid_temp_centi_c;
    ws_time_ms_t last_valid_sample_ms;

    bool heater_commanded_on;
    ws_time_ms_t last_window_update_ms;
    bool slope_base_valid;
    ws_temp_centi_c_t slope_base_temp_centi_c;
    ws_time_ms_t slope_base_ms;

    bool output_held; /**< force_output_off was called and not yet released. */
    uint8_t heater_duty_percent;

    /* F15: the temperature the promised rise is measured from. */
    bool rise_base_valid;
    ws_temp_centi_c_t rise_base_centi_c;
    ws_time_ms_t rise_base_ms;

    /* F16: evenly spaced recent temperatures while the heater is OFF. */
    ws_time_ms_t heater_off_since_ms;
    bool idle_grace_over; /**< Latched, so a clock wrap during a long idle cannot undo it. */
    ws_temp_centi_c_t idle_anchor_centi_c[WS_SAFETY_IDLE_ANCHORS];
    uint8_t idle_anchor_count;
    uint8_t idle_anchor_next;
    ws_time_ms_t idle_anchor_ms; /**< When the newest anchor was taken. */

    ws_health_status_t health;
} ws_safety_monitor_t;

/**
 * @brief Bind config and vtable prior to calling ws_isystem_t::initialize().
 *
 * @p sys must be zero-initialized before its first setup, because later calls keep its latched
 * faults and its place on the bus. Fails while it is running or attached to a different bus.
 */
ws_safety_error_t ws_safety_monitor_setup(ws_safety_monitor_t *sys, const ws_safety_cfg_t *cfg);

/** @brief Return the ws_isystem_t vtable for safety_monitor. */
const ws_isystem_t *ws_safety_monitor_vtable(void);

/**
 * @brief Drain inbound bus messages/commands and evaluate every watchdog.
 *
 * Call at least every 100 ms (fail_safe_record.md trip time) (or immediately after bus publish in
 * tests).
 */
ws_safety_error_t ws_safety_monitor_step(ws_safety_monitor_t *sys);

/** @brief True when running, no fault is active, and the latest sample was valid. */
bool ws_safety_monitor_is_output_allowed(const ws_safety_monitor_t *sys);

/** @brief The user-adjustable limits in force. */
ws_safety_limits_t ws_safety_monitor_limits(const ws_safety_monitor_t *sys);

/** @brief True if the specific fault code is currently active. */
bool ws_safety_monitor_is_fault_active(const ws_safety_monitor_t *sys, ws_fault_code_t code);

/** @brief Bitmask of all currently active faults (bit = 1u << ws_fault_code_t). */
uint16_t ws_safety_monitor_active_mask(const ws_safety_monitor_t *sys);

/** @brief True if the active fault requires explicit ResetFault (cannot be ClearFault-ed). */
bool ws_safety_monitor_requires_reset(const ws_safety_monitor_t *sys, ws_fault_code_t code);

#ifdef __cplusplus
}
#endif

#endif /* WS_SAFETY_MONITOR_H */
