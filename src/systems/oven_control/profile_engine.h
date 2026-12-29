/**
 * @file profile_engine.h
 * @brief Reflow profile rules, built-in profiles, and the segment state machine (P3.S2.T1).
 *
 * Pure logic: no bus, no clock, no heater. The caller passes in the time and the temperature, and
 * reads back the setpoint. It is owned by oven_control and called from one context only.
 *
 * Each segment ramps the setpoint to its target, waits until the oven is there, then holds. Waiting
 * matters because a small oven often lags the ramp: following the clock alone could finish a run
 * whose solder never melted. An oven that stays too far behind ends the run instead.
 *
 * After the last segment the engine always adds a cool phase, during which heating is not allowed.
 */
#ifndef WS_PROFILE_ENGINE_H
#define WS_PROFILE_ENGINE_H

#include <stdbool.h>
#include <stdint.h>

#include <reflow_events.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    ws_temp_centi_c_t max_target_centi_c;
    uint16_t min_ramp_centi_c_per_s;
    uint16_t max_ramp_centi_c_per_s;
    uint16_t max_hold_s;
    ws_temp_centi_c_t arrive_tol_centi_c; /**< The oven has arrived at target minus this. */
    uint32_t arrive_timeout_ms; /**< Allowed lateness after the ramp should have ended. */
    ws_temp_centi_c_t cool_done_centi_c; /**< The run completes at or below this. */
    uint32_t cool_timeout_ms;
} ws_profile_limits_t;

typedef enum {
    WS_PROFILE_STEP_NONE = 0,
    WS_PROFILE_STEP_SEGMENT_CHANGED,
    WS_PROFILE_STEP_COMPLETED,
    WS_PROFILE_STEP_TOO_SLOW, /**< Run ended: a segment target was not reached in time. */
    WS_PROFILE_STEP_COOL_TIMEOUT, /**< Run ended: the oven did not cool down in time. */
} ws_profile_step_t;

/** @brief Zero-initialize before first use. Fields are read-only outside the engine. */
typedef struct {
    ws_profile_limits_t limits;
    ws_profile_t profile; /**< Private copy, so nothing can change a profile during its run. */
    bool active;
    bool holding;
    bool overridden; /**< The current segment has a temporary target. */
    ws_temp_centi_c_t profile_target_centi_c; /**< What that segment's target was before. */
    uint8_t segment_index; /**< Equals profile.segment_count in the cool phase. */
    ws_time_ms_t run_start_ms;
    ws_time_ms_t
        segment_start_ms; /**< When the current ramp began; an override starts a new one. */
    ws_time_ms_t hold_start_ms;
    uint32_t hold_done_ms; /**< Hold time from before an override; it is not repeated. */
    /* An override must not buy unlimited time, so the segment as a whole has a limit too. */
    ws_time_ms_t segment_entered_ms;
    uint32_t segment_budget_ms;
    uint32_t ramp_ms; /**< How long the current ramp should take. */
    ws_temp_centi_c_t ramp_from_centi_c;
    ws_temp_centi_c_t setpoint_centi_c;
    ws_temp_centi_c_t peak_centi_c;
} ws_profile_engine_t;

bool ws_profile_limits_valid(const ws_profile_limits_t *limits);

/** @brief True if every field of @p profile is inside @p limits. Targets may not fall. */
bool ws_profile_is_valid(const ws_profile_t *profile, const ws_profile_limits_t *limits);

/** @brief Return a built-in profile, or NULL if @p id is not one. */
const ws_profile_t *ws_profile_builtin(uint8_t id);

/** @brief True if every built-in profile is inside @p limits. */
bool ws_profile_builtins_valid(const ws_profile_limits_t *limits);

/**
 * @brief Start a run from the current oven temperature.
 *
 * Fails with PROFILE_INVALID or, while a run is active, RUN_STATE_CONFLICT. A failed start changes
 * nothing.
 */
ws_oven_control_error_t ws_profile_engine_start(ws_profile_engine_t *eng,
                                                const ws_profile_limits_t *limits,
                                                const ws_profile_t *profile,
                                                ws_temp_centi_c_t temp_centi_c,
                                                ws_time_ms_t now_ms);

/** @brief Advance the run. After COMPLETED, TOO_SLOW or COOL_TIMEOUT the run is over. */
ws_profile_step_t ws_profile_engine_step(ws_profile_engine_t *eng, ws_temp_centi_c_t temp_centi_c,
                                         ws_time_ms_t now_ms);

/**
 * @brief Give the current heating segment another target, until the segment ends.
 *
 * The setpoint ramps there from @p temp_centi_c at the segment's own rate, and then the rest of its
 * hold follows. An oven that is already that hot has arrived, so a segment without a hold ends at
 * once. The caller's profile never changes.
 *
 * However often it is used, the segment lasts no longer than one ramp to the highest allowed
 * target, plus the usual lateness and the hold. After that it ends if the oven has arrived;
 * otherwise the run ends as TOO_SLOW.
 *
 * Fails with RUN_STATE_CONFLICT outside a heating segment, or VALUE_OUT_OF_RANGE.
 */
ws_oven_control_error_t ws_profile_engine_override(ws_profile_engine_t *eng,
                                                   ws_temp_centi_c_t target_centi_c,
                                                   ws_temp_centi_c_t temp_centi_c,
                                                   ws_time_ms_t now_ms);

/** @brief Go back to the profile's own target. RUN_STATE_CONFLICT if nothing is overridden. */
ws_oven_control_error_t ws_profile_engine_clear_override(ws_profile_engine_t *eng,
                                                         ws_temp_centi_c_t temp_centi_c,
                                                         ws_time_ms_t now_ms);

/** @brief End the run now. Harmless when none is active. */
void ws_profile_engine_abort(ws_profile_engine_t *eng);

/** @brief Phase of the active run, or WS_PHASE_NONE. */
ws_profile_phase_t ws_profile_engine_phase(const ws_profile_engine_t *eng);

/** @brief True only in a heating segment of an active run. */
bool ws_profile_engine_wants_heat(const ws_profile_engine_t *eng);

/** @brief Final temperature of the current segment (or of the cool phase); 0 when idle. */
ws_temp_centi_c_t ws_profile_engine_target(const ws_profile_engine_t *eng);

#ifdef __cplusplus
}
#endif

#endif /* WS_PROFILE_ENGINE_H */
