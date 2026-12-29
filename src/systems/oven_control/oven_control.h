/**
 * @file oven_control.h
 * @brief Oven control system: runs reflow profiles on command (P3.S2.T1).
 *
 * Implements ws_isystem_t. Owns the run state, the built-in profiles, and one editable RAM profile.
 * Handles StartRun, AbortRun, SelectProfile and SaveProfile, and publishes RunStarted,
 * PhaseChanged, RunCompleted, RunAborted, ProfileSelected and ProfileSaved. While it is running,
 * every refused command is answered with CommandRejected. Answers carry the command's correlation
 * id. Commands sent while it is stopped are thrown away by start() without an answer, so a sender
 * needs a timeout.
 *
 * A profile outside the limits in force, built-in or saved, cannot be read, selected or started;
 * the answer is PROFILE_OUT_OF_RANGE. If that rules out a built-in profile, health is DEGRADED
 * while the system runs, so the user is told why it is missing. The other profiles still work.
 *
 * It decides WHAT temperature is wanted. It has no access to the heater: safety_monitor alone may
 * hold or release the output, and the control loop (P3.S2.T2) turns the setpoint into duty.
 *
 * A run ends by itself as soon as safety_monitor stops allowing heat. It never resumes: after a
 * fault is cleared, someone has to send StartRun again. One gap: if step() is not called while a
 * fault is raised, cleared by an operator, and followed by a full queue of newer events, the fault
 * goes unseen and the run continues. The single main loop cannot get there; separate tasks could.
 *
 * Apart from the bus, nothing here is locked: call every function, and heat_allowed(), from one
 * context. Before the systems become separate RTOS tasks, status, profile reads and heat_allowed()
 * need a lock or a bus message.
 */
#ifndef WS_OVEN_CONTROL_H
#define WS_OVEN_CONTROL_H

#include <stdbool.h>
#include <stdint.h>

#include <isystem.h>
#include <profile_engine.h>
#include <reflow_events.h>
#include <ws/bus/bus.h>

#ifdef __cplusplus
extern "C" {
#endif

/** @brief Is the heater allowed right now? Wire to ws_safety_monitor_is_output_allowed(). */
typedef bool (*ws_oven_heat_allowed_fn_t)(void *ctx);

typedef struct {
    ws_bus_t *bus;
    uint64_t (*now_us)(void);
    ws_oven_heat_allowed_fn_t heat_allowed; /**< Required. */
    void *heat_allowed_ctx;
    uint32_t sample_timeout_ms; /**< A temperature this old is no longer trusted. */
    ws_profile_limits_t limits;
} ws_oven_control_cfg_t;

typedef struct {
    bool run_active;
    bool wants_heat; /**< False in the cool phase and when idle: duty must be 0. */
    uint8_t profile_id; /**< Of the active run, else WS_PROFILE_ID_NONE. */
    uint8_t selected_id;
    uint8_t segment_index; /**< 0 when idle. */
    ws_profile_phase_t phase;
    ws_temp_centi_c_t setpoint_centi_c; /**< 0 when idle. */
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

    ws_profile_engine_t engine;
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

#ifdef __cplusplus
}
#endif

#endif /* WS_OVEN_CONTROL_H */
