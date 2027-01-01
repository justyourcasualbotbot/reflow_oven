/**
 * @file oven_control.h
 * @brief Oven control system: runs reflow profiles and controls the heat (P3.S2.T1 / T2).
 *
 * Implements ws_isystem_t. Owns the run state, the built-in profiles, and one editable RAM profile.
 * Handles StartRun, AbortRun, SelectProfile, SaveProfile, OverrideSetpoint and SetControlSettings,
 * and publishes RunStarted, PhaseChanged, RunCompleted, RunAborted, ProfileSelected, ProfileSaved,
 * SetpointOverridden, ControlSettingsChanged and HeaterWindowUpdated. While it is running,
 * every refused command is answered with CommandRejected. Answers carry the command's correlation
 * id. Commands sent while it is stopped are thrown away by start() without an answer, so a sender
 * needs a timeout.
 *
 * A profile outside the limits in force, built-in or saved, cannot be read, selected or started;
 * the answer is PROFILE_OUT_OF_RANGE. If that rules out a built-in profile, health is DEGRADED
 * while the system runs, so the user is told why it is missing. The other profiles still work.
 *
 * While a heating segment runs, a PID loop turns the setpoint into duty once per control period and
 * reports it in HeaterWindowUpdated, which safety_monitor uses to notice a stalled loop (F5). It
 * can only ask the heater driver for duty. It never touches the pin or the safety inhibit, and
 * every way a run can end switches the heater off in the same step.
 *
 * SetControlSettings is refused during a run. The exception is a tuning run, which only an admin
 * can start: in it an admin may change the PID gains, but not the window (lead decision,
 * 2026-12-30). The role is what the sender claims until sign-in exists (P6).
 *
 * It reads the safety limits in every step. When they change, the profile limits follow at a fixed
 * margin, and profiles that no longer fit are blocked as described above.
 *
 * A run ends by itself as soon as safety_monitor stops allowing heat. It never resumes: after a
 * fault is cleared, someone has to send StartRun again. One gap: if step() is not called while a
 * fault is raised, cleared by an operator, and followed by a full queue of newer events, the fault
 * goes unseen and the run continues. The single main loop cannot get there; separate tasks could.
 *
 * Apart from the bus, nothing here is locked: call every function, and the injected callbacks, from
 * one context. Before the systems become separate RTOS tasks, status, profile reads,
 * heat_allowed() and safety_limits() need a lock or a bus message.
 */
#ifndef WS_OVEN_CONTROL_H
#define WS_OVEN_CONTROL_H

#include <stdbool.h>
#include <stdint.h>

#include <isystem.h>
#include <pid.h>
#include <profile_engine.h>
#include <reflow_events.h>
#include <ws/bus/bus.h>

#ifdef __cplusplus
extern "C" {
#endif

/** @brief Is the heater allowed right now? Wire to ws_safety_monitor_is_output_allowed(). */
typedef bool (*ws_oven_heat_allowed_fn_t)(void *ctx);

/** @brief The safety limits in force. Wire to ws_safety_monitor_limits(). */
typedef ws_safety_limits_t (*ws_oven_safety_limits_fn_t)(void *ctx);

typedef enum {
    WS_OVEN_HEATER_OK = 0,
    WS_OVEN_HEATER_INHIBITED, /**< Latched OFF by a safety kill. */
    WS_OVEN_HEATER_FAULT, /**< Anything else that stops the heater from obeying. */
} ws_oven_heater_result_t;

/** @brief What oven_control may ask of the heater. Every function is required. */
typedef struct {
    /** Enable the output if needed, and heat with this duty (0..1000) from the next window on. */
    ws_oven_heater_result_t (*set_duty)(void *ctx, uint16_t duty_permille);
    /** Heater OFF now, and disabled. Must always work. */
    void (*off)(void *ctx);
    /** Change the window length; only called while OFF. False if the driver cannot use it. */
    bool (*set_window)(void *ctx, uint32_t window_ms);
    void *ctx;
} ws_oven_heater_t;

typedef struct {
    ws_bus_t *bus;
    uint64_t (*now_us)(void);
    ws_oven_heat_allowed_fn_t heat_allowed; /**< Required. */
    void *heat_allowed_ctx;
    ws_oven_safety_limits_fn_t safety_limits; /**< Required. */
    void *safety_limits_ctx;
    uint32_t sample_timeout_ms; /**< A temperature this old is no longer trusted. */
    ws_profile_limits_t limits; /**< The widest; stricter safety limits narrow them. */
    ws_temp_centi_c_t temp_margin_centi_c; /**< Kept between a profile target and the F4 trip. */
    uint16_t ramp_margin_centi_c_per_s; /**< Kept between a profile ramp and the F3 trip. */

    ws_oven_heater_t heater;
    uint32_t control_period_ms;
    ws_pid_gains_t gains;
    uint16_t window_ms; /**< Must match how the heater driver was set up. */
    uint16_t window_min_ms;
    uint16_t window_max_ms;
} ws_oven_control_cfg_t;

typedef struct {
    bool run_active;
    bool wants_heat; /**< False in the cool phase and when idle: duty must be 0. */
    uint8_t profile_id; /**< Of the active run, else WS_PROFILE_ID_NONE. */
    uint8_t selected_id;
    uint8_t segment_index; /**< 0 when idle. */
    ws_profile_phase_t phase;
    ws_temp_centi_c_t setpoint_centi_c; /**< 0 when idle, like the next three. */
    ws_temp_centi_c_t target_centi_c; /**< Of the current segment; the setpoint ramps towards it. */
    ws_temp_centi_c_t peak_centi_c; /**< Hottest reading of this run. */
    uint32_t run_ms;
    uint16_t duty_permille; /**< What the heater is asked for; 0 unless heating. */
    bool overridden; /**< The current segment has a temporary target. */
    bool tuning; /**< The active run is a tuning run. */
    ws_pid_gains_t gains;
    uint16_t window_ms;
} ws_oven_control_status_t;

typedef struct {
    const ws_isystem_t *vtable;
    ws_oven_control_cfg_t cfg;
    bool initialized;
    bool running;

    /* Commands (8 x 128 B). When full it refuses new ones, so the sender learns about it. */
    ws_msg_header_t cmd_headers[WS_OVEN_CONTROL_QUEUE_DEPTH];
    uint16_t cmd_lens[WS_OVEN_CONTROL_QUEUE_DEPTH];
    bool cmd_dispatched[WS_OVEN_CONTROL_QUEUE_DEPTH];
    uint8_t cmd_payloads[WS_OVEN_CONTROL_QUEUE_DEPTH * WS_OVEN_CONTROL_QUEUE_PAYLOAD];
    ws_queue_storage_t cmd_storage;
    ws_queue_t cmd_queue;

    /* Events (8 x 32 B), dropping the oldest. Kept apart from the commands because a refused event
     * fails its publisher: a full or stopped oven_control would make temp_sampling report an error
     * and the app would stop feeding the watchdog. It also keeps samples from crowding out
     * AbortRun. */
    ws_msg_header_t evt_headers[WS_OVEN_CONTROL_EVENT_DEPTH];
    uint16_t evt_lens[WS_OVEN_CONTROL_EVENT_DEPTH];
    bool evt_dispatched[WS_OVEN_CONTROL_EVENT_DEPTH];
    uint8_t evt_payloads[WS_OVEN_CONTROL_EVENT_DEPTH * WS_OVEN_CONTROL_EVENT_PAYLOAD];
    ws_queue_storage_t evt_storage;
    ws_queue_t evt_queue;

    ws_safety_limits_t safety; /**< The safety limits that `limits` was worked out from. */
    ws_profile_limits_t limits; /**< In force: cfg.limits, narrowed by the safety limits. */
    uint32_t sample_timeout_ms; /**< In force. */
    ws_pid_gains_t gains; /**< In force. */
    uint16_t window_ms; /**< In force. */

    ws_profile_engine_t engine;
    bool tuning;

    /* Control loop. Only meaningful while `heating`. */
    bool heating; /**< The heater was given a duty since it was last switched off. */
    uint16_t duty_permille;
    ws_time_ms_t last_control_ms;
    ws_time_ms_t last_nonzero_duty_ms;
    ws_pid_t pid;

    ws_profile_t ram_profile; /**< id is WS_PROFILE_ID_NONE while the slot is empty. */
    uint8_t selected_id;

    bool temp_valid; /**< The newest sample was a good one. */
    ws_temp_centi_c_t temp_centi_c;
    ws_time_ms_t temp_time_ms;

    ws_health_status_t health;
} ws_oven_control_t;

/**
 * @brief Bind config and vtable prior to calling ws_isystem_t::initialize().
 *
 * @p sys must be zero-initialized before its first setup, because later calls keep its RAM profile
 * and its place on the bus. Fails while the system is running or attached to a different bus.
 */
ws_oven_control_error_t ws_oven_control_setup(ws_oven_control_t *sys,
                                              const ws_oven_control_cfg_t *cfg);

/** @brief Return the ws_isystem_t vtable for oven_control. */
const ws_isystem_t *ws_oven_control_vtable(void);

/**
 * @brief Handle everything received and advance the run.
 *
 * Call at least every 100 ms, after safety_monitor.
 */
ws_oven_control_error_t ws_oven_control_step(ws_oven_control_t *sys);

ws_oven_control_status_t ws_oven_control_status(const ws_oven_control_t *sys);

/** @brief Copy a profile out. Returns false if it is unknown, empty, or outside the limits. */
bool ws_oven_control_get_profile(const ws_oven_control_t *sys, uint8_t id, ws_profile_t *out);

/** @brief The same for showing only: also copies out a profile that the limits rule out now. */
bool ws_oven_control_stored_profile(const ws_oven_control_t *sys, uint8_t id, ws_profile_t *out);

/** @brief The profile limits in force. */
ws_profile_limits_t ws_oven_control_limits(const ws_oven_control_t *sys);

#ifdef __cplusplus
}
#endif

#endif /* WS_OVEN_CONTROL_H */
