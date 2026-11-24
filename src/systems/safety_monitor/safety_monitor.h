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

typedef void (*ws_safety_force_off_fn_t)(void *ctx);

typedef enum {
    WS_SAFETY_OK = 0,
    WS_SAFETY_BAD_CONFIG,
    WS_SAFETY_NOT_RUNNING,
} ws_safety_err_t;
WS_ERROR_TYPE(ws_safety_err_t, ws_safety_error_t);

typedef struct {
    ws_bus_t *bus;
    uint64_t (*now_us)(void);
    ws_safety_force_off_fn_t force_output_off; /**< Hardware-safe SSR-OFF callback (required). */
    void *force_output_off_ctx;

    /* Tier-2 configurable safety thresholds (project_understanding.md §12). */
    ws_temp_centi_c_t max_temp_centi_c; /**< F4 overtemp threshold in C * 100. */
    ws_temp_centi_c_t max_runaway_slope_centi_c_per_min; /**< F3 runaway slope in C*100 / min. */
    uint32_t runaway_window_ms; /**< F3 min elapsed window (ms) for slope calculation. */
    uint32_t sensor_stale_timeout_ms; /**< F2 max elapsed time (ms) without valid sample. */
    uint32_t output_timeout_ms; /**< F5 max elapsed time (ms) without window heartbeat while ON. */
} ws_safety_cfg_t;

typedef struct {
    const ws_isystem_t *vtable;
    ws_safety_cfg_t cfg;
    bool initialized;
    bool running;
    bool queue_subscribed;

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

    ws_health_status_t health;
} ws_safety_monitor_t;

/** @brief Bind config and vtable prior to calling ws_isystem_t::initialize(). */
ws_safety_error_t ws_safety_monitor_setup(ws_safety_monitor_t *sys, const ws_safety_cfg_t *cfg);

/** @brief Return the ws_isystem_t vtable for safety_monitor. */
const ws_isystem_t *ws_safety_monitor_vtable(void);

/**
 * @brief Drain inbound bus messages/commands and evaluate F1-F5 watchdogs.
 *
 * Safe to call at any cadence <= 500 ms (or immediately after bus publish in tests).
 */
ws_safety_error_t ws_safety_monitor_step(ws_safety_monitor_t *sys);

/** @brief True when no fault is active and safety_monitor is running. */
bool ws_safety_monitor_is_output_allowed(const ws_safety_monitor_t *sys);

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
