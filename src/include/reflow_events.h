/**
 * @file reflow_events.h
 * @brief Shared internal bus event/command names, payloads, and role-aware actor types.
 *
 * Compulsory names per docs/project_understanding.md §3.2, §3.4, and §10.
 * Payloads stay inside the firmware image as plain C17 structs sized to fit
 * the §3.3 per-system queue budgets (temp_sampling: 8x16 B, safety_monitor: 8x32 B,
 * oven_control: 8x128 B commands + 8x32 B events).
 */
#ifndef WS_REFLOW_EVENTS_H
#define WS_REFLOW_EVENTS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <isystem.h>
#include <reflow_types.h>
#include <ws/error/error.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ---------------------------------------------------------------------------
 * Compulsory bus message type names (project_understanding.md §3.2).
 * --------------------------------------------------------------------------- */

/* Broadcast events (past tense). */
#define WS_EVT_TEMPERATURE_SAMPLED "TemperatureSampled"
#define WS_EVT_FAULT_RAISED "FaultRaised"
#define WS_EVT_FAULT_CLEARED "FaultCleared"
#define WS_EVT_HEALTH_CHANGED "HealthChanged"
#define WS_EVT_HEATER_WINDOW_UPDATED "HeaterWindowUpdated"
#define WS_EVT_RUN_STARTED "RunStarted"
#define WS_EVT_PHASE_CHANGED "PhaseChanged"
#define WS_EVT_RUN_COMPLETED "RunCompleted"
#define WS_EVT_RUN_ABORTED "RunAborted"
#define WS_EVT_PROFILE_SELECTED "ProfileSelected"
#define WS_EVT_PROFILE_SAVED "ProfileSaved"
#define WS_EVT_COMMAND_REJECTED "CommandRejected"
#define WS_EVT_SETPOINT_OVERRIDDEN "SetpointOverridden"
#define WS_EVT_CONTROL_SETTINGS_CHANGED "ControlSettingsChanged"
#define WS_EVT_SAFETY_LIMITS_CHANGED "SafetyLimitsChanged"
#define WS_EVT_TEMP_CAL_CHANGED "TempCalChanged"

/* Single-handler commands (imperative). */
#define WS_CMD_CLEAR_FAULT "ClearFault"
#define WS_CMD_RESET_FAULT "ResetFault"
#define WS_CMD_SET_TEMP_CAL "SetTempCalOffset"
#define WS_CMD_START_RUN "StartRun"
#define WS_CMD_ABORT_RUN "AbortRun"
#define WS_CMD_SELECT_PROFILE "SelectProfile"
#define WS_CMD_SAVE_PROFILE "SaveProfile"
#define WS_CMD_OVERRIDE_SETPOINT "OverrideSetpoint"
/* UpdateSettings is one command per owner, because a command has exactly one handler:
 * SetTempCalOffset (temp_sampling), SetSafetyLimits (safety_monitor), SetControlSettings
 * (oven_control). */
#define WS_CMD_SET_CONTROL_SETTINGS "SetControlSettings"
#define WS_CMD_SET_SAFETY_LIMITS "SetSafetyLimits"

/* Per-system queue budgets (project_understanding.md §3.3). */
#define WS_TEMP_SAMPLING_QUEUE_DEPTH 8u
#define WS_TEMP_SAMPLING_QUEUE_PAYLOAD 16u

#define WS_SAFETY_MONITOR_QUEUE_DEPTH 8u
#define WS_SAFETY_MONITOR_QUEUE_PAYLOAD 32u

#define WS_OVEN_CONTROL_QUEUE_DEPTH 8u
#define WS_OVEN_CONTROL_QUEUE_PAYLOAD 128u /* one whole profile, so a save is never partial */
#define WS_OVEN_CONTROL_EVENT_DEPTH 8u
#define WS_OVEN_CONTROL_EVENT_PAYLOAD 32u

/* ---------------------------------------------------------------------------
 * Role-aware actor contract (project_understanding.md §3.4).
 * Present in every command/audit event from Phase 2; enforcement wires in P6.
 * --------------------------------------------------------------------------- */

typedef enum {
    WS_ROLE_GUEST = 0,
    WS_ROLE_OPERATOR = 1,
    WS_ROLE_ADMIN = 2,
    WS_ROLE_SYSTEM = 3,
} ws_actor_role_t;

typedef struct {
    uint8_t role; /**< ws_actor_role_t */
    uint8_t account_id; /**< 0 = guest/system; non-zero = signed-in account (P6). */
} ws_actor_t;

/* ---------------------------------------------------------------------------
 * Temperature sampling event & command payloads.
 * --------------------------------------------------------------------------- */

typedef enum {
    WS_TEMP_VALID = 0,
    WS_TEMP_FAULT_OPEN = 1,
    WS_TEMP_FAULT_SHORT = 2,
    WS_TEMP_FAULT_NOISE = 3,
    WS_TEMP_FAULT_SPI_COMM = 4,
} ws_temp_sample_validity_t;

typedef struct {
    ws_temp_centi_c_t temp_centi_c; /**< Filtered thermocouple temp in C * 100. */
    ws_temp_centi_c_t internal_centi_c; /**< Cold-junction temp in C * 100. */
    ws_time_ms_t sample_time_ms; /**< Monotonic sample timestamp (ms since boot). */
    uint8_t validity; /**< ws_temp_sample_validity_t */
    uint8_t fault_flags; /**< Raw MAX31855 D[2:0] flags (SCV | SCG | OC). */
    uint16_t reserved;
    ws_temp_centi_c_t raw_temp_centi_c; /**< Same filtered reading without the user offset. */
} ws_temp_sample_msg_t;

typedef struct {
    ws_temp_centi_c_t cal_offset_centi_c; /**< Signed thermocouple offset in C * 100. */
    ws_actor_t actor; /**< Caller role/account (enforcement in P6). */
    uint16_t reserved;
} ws_set_temp_cal_cmd_t;

/** @brief The answer to an accepted SetTempCalOffset. */
typedef struct {
    ws_temp_centi_c_t cal_offset_centi_c;
    ws_actor_t actor;
    uint16_t reserved;
    ws_time_ms_t event_time_ms;
} ws_temp_cal_changed_msg_t;

/* ---------------------------------------------------------------------------
 * Safety monitor fault codes, events, and commands (testing_spec.md F1-F5, F15, F16).
 * --------------------------------------------------------------------------- */

typedef enum {
    WS_FAULT_NONE = 0,
    WS_FAULT_SENSOR_OPEN = 1, /**< F1: MAX31855 OC open thermocouple */
    WS_FAULT_SENSOR_SHORT = 2, /**< F1: MAX31855 SCG/SCV shorted thermocouple */
    WS_FAULT_SENSOR_NOISE = 3, /**< F1: MAX31855 framing/bus/spike noise */
    WS_FAULT_SPI_COMM = 4, /**< F1: SPI bus timeout/busy/error */
    WS_FAULT_SENSOR_STALE = 5, /**< F2: no valid sample within stale timeout */
    WS_FAULT_RUNAWAY_DETECTED = 6, /**< F3: slope > limit while heating (requires ResetFault) */
    WS_FAULT_OVERTEMP = 7, /**< F4: measured temp > max threshold */
    WS_FAULT_OUTPUT_TIMEOUT = 8, /**< F5: output commanded ON without window refresh */
    WS_FAULT_NO_TEMP_RISE = 9, /**< F15: high duty but no temperature rise (requires ResetFault) */
    WS_FAULT_UNCOMMANDED_HEAT = 10, /**< F16: heating while commanded OFF (requires ResetFault) */
} ws_fault_code_t;

/** @brief Highest valid ws_fault_code_t; keep in step with the enum. */
#define WS_FAULT_LAST WS_FAULT_UNCOMMANDED_HEAT

typedef struct {
    uint16_t fault_code; /**< ws_fault_code_t */
    uint8_t severity; /**< ws_severity_t */
    uint8_t requires_reset; /**< 1 = explicit ResetFault required (e.g. F3 runaway). */
    ws_actor_t actor; /**< System on FaultRaised; requester on FaultCleared. */
    uint16_t reserved;
    int32_t detail_value; /**< Temp (centi-C), slope (centi-C/min), or elapsed ms at trip. */
    ws_time_ms_t event_time_ms; /**< Monotonic event timestamp (ms since boot). */
} ws_fault_event_t;

typedef struct {
    uint16_t fault_code; /**< WS_FAULT_NONE = all eligible active faults, else specific code. */
    ws_actor_t actor; /**< Caller role/account (enforcement in P6). */
} ws_fault_cmd_t;

/** @brief The safety limits a user may change, but only to something stricter than the build. */
typedef struct {
    ws_temp_centi_c_t max_temp_centi_c; /**< F4 trip in C * 100. */
    ws_temp_centi_c_t max_runaway_slope_centi_c_per_min; /**< F3 trip in C * 100 per minute. */
    uint32_t sensor_stale_timeout_ms; /**< F2 trip. */
} ws_safety_limits_t;

typedef struct {
    ws_safety_limits_t limits;
    ws_actor_t actor;
    uint16_t reserved;
} ws_set_safety_limits_cmd_t;

/** @brief The answer to an accepted SetSafetyLimits; oven_control fits its profile limits to it. */
typedef struct {
    ws_safety_limits_t limits;
    ws_actor_t actor;
    uint16_t reserved;
    ws_time_ms_t event_time_ms;
} ws_safety_limits_changed_msg_t;

/* ---------------------------------------------------------------------------
 * Heater control-window heartbeat seam (F5 — produced by oven_control in P3).
 * --------------------------------------------------------------------------- */

typedef struct {
    uint8_t output_commanded_on; /**< 1 = heating, also through a short pause at duty 0. */
    uint8_t duty_percent; /**< 0..100 commanded output duty. */
    uint16_t window_ms; /**< Control window duration in ms (e.g. 2000 ms). */
    ws_time_ms_t update_time_ms; /**< Monotonic timestamp of this window update. */
} ws_heater_window_msg_t;

/* ---------------------------------------------------------------------------
 * Reflow profiles and runs (oven_control).
 * --------------------------------------------------------------------------- */

typedef enum {
    WS_PHASE_NONE = 0, /**< No run. Never valid inside a profile. */
    WS_PHASE_PREHEAT = 1,
    WS_PHASE_SOAK = 2,
    WS_PHASE_REFLOW = 3,
    WS_PHASE_COOL = 4, /**< Added to every run by the engine. Never valid inside a profile. */
} ws_profile_phase_t;

#define WS_PROFILE_MAX_SEGMENTS 8u
#define WS_PROFILE_NAME_SIZE 16u /* including the terminating NUL */

/** @brief Profile ids. 0 is never valid, so a zeroed command cannot start the oven. */
#define WS_PROFILE_ID_NONE 0u
#define WS_PROFILE_ID_SAC305 1u /**< Built in, read-only. */
#define WS_PROFILE_ID_SN63PB37 2u /**< Built in, read-only. */
#define WS_PROFILE_ID_RAM 3u /**< The one editable slot. Empty until SaveProfile fills it. */

/** @brief Ramp the setpoint to target, wait for the oven to arrive, then hold. */
typedef struct {
    ws_temp_centi_c_t target_centi_c;
    uint16_t ramp_centi_c_per_s;
    uint16_t hold_s; /**< Counted from when the oven arrives. */
    uint8_t phase; /**< ws_profile_phase_t: preheat, soak or reflow. */
    uint8_t reserved[3];
} ws_profile_segment_t;

/** @brief The heating part of a run. Cooling is not stored: the engine always adds it. */
typedef struct {
    uint8_t id;
    uint8_t segment_count; /**< 1..WS_PROFILE_MAX_SEGMENTS */
    uint16_t reserved;
    char name[WS_PROFILE_NAME_SIZE];
    ws_profile_segment_t segments[WS_PROFILE_MAX_SEGMENTS];
} ws_profile_t;

/** @brief Error codes of oven_control, also carried by CommandRejected. */
typedef enum {
    WS_OVEN_CONTROL_OK = 0,
    WS_OVEN_CONTROL_BAD_CONFIG,
    WS_OVEN_CONTROL_NOT_RUNNING, /**< The system itself is not started. */
    WS_OVEN_CONTROL_BAD_COMMAND, /**< Payload has the wrong size. */
    WS_OVEN_CONTROL_PROFILE_INVALID, /**< Unknown, empty, read-only, or a refused save. */
    WS_OVEN_CONTROL_PROFILE_OUT_OF_RANGE, /**< It exists, but the limits in force rule it out. */
    WS_OVEN_CONTROL_RUN_STATE_CONFLICT, /**< Not possible while a run is (or is not) active. */
    WS_OVEN_CONTROL_SENSOR_NOT_READY, /**< No fresh valid temperature. */
    WS_OVEN_CONTROL_HEAT_NOT_ALLOWED, /**< safety_monitor holds the heater OFF. */
    WS_OVEN_CONTROL_VALUE_OUT_OF_RANGE, /**< Override target, gain or window is not allowed. */
    WS_OVEN_CONTROL_NOT_PERMITTED, /**< Only an admin may do this. */
} ws_oven_control_err_t;
WS_ERROR_TYPE(ws_oven_control_err_t, ws_oven_control_error_t);

typedef enum {
    WS_ABORT_NONE = 0,
    WS_ABORT_REQUESTED, /**< AbortRun command. */
    WS_ABORT_SAFETY, /**< A fault was raised, or safety_monitor holds the heater OFF. */
    WS_ABORT_SENSOR_LOST, /**< No fresh temperature reaches oven_control. */
    WS_ABORT_TOO_SLOW, /**< The oven did not reach a segment target in time. */
    WS_ABORT_COOL_TIMEOUT, /**< The oven did not cool down in time. */
    WS_ABORT_STOPPED, /**< oven_control was stopped during the run. */
    WS_ABORT_OUTPUT_INHIBITED, /**< The heater driver is latched OFF although safety allows heat. */
    WS_ABORT_OUTPUT_FAULT, /**< The heater driver could not carry out a command. */
} ws_abort_reason_t;

/** @brief StartRun and SelectProfile. */
typedef struct {
    uint8_t profile_id;
    uint8_t tuning; /**< StartRun only: 1 = PID gains may change during this run (admin only). */
    ws_actor_t actor; /**< Caller role/account (sign-in arrives in P6). */
} ws_profile_cmd_t;

typedef struct {
    ws_actor_t actor;
} ws_abort_run_cmd_t;

typedef struct {
    ws_actor_t actor;
    uint16_t reserved;
    ws_profile_t profile; /**< id must be WS_PROFILE_ID_RAM. */
} ws_save_profile_cmd_t;

/** @brief Change the target of the current segment, for this run and this segment only. */
typedef struct {
    ws_temp_centi_c_t target_centi_c; /**< Ignored when @ref clear is set. */
    uint8_t clear; /**< 1 = back to the target of the profile. */
    uint8_t reserved;
    ws_actor_t actor;
} ws_override_setpoint_cmd_t;

/** @brief PID gains in thousandths. The output is permille of duty, the error is in C. */
typedef struct {
    uint32_t kp_milli; /**< permille per C */
    uint32_t ki_milli; /**< permille per C and second */
    uint32_t kd_milli; /**< permille per (C per second) */
} ws_pid_gains_t;

typedef struct {
    ws_pid_gains_t gains;
    uint16_t window_ms; /**< Heater control window. */
    ws_actor_t actor;
} ws_set_control_settings_cmd_t;

typedef struct {
    uint8_t profile_id;
    uint8_t segment_count; /**< Heating segments; the cool phase comes on top. */
    ws_actor_t actor;
    uint8_t tuning; /**< 1 = PID gains may change during this run. */
    uint8_t reserved[3];
    ws_temp_centi_c_t start_centi_c;
    ws_time_ms_t event_time_ms;
} ws_run_started_msg_t;

typedef struct {
    uint8_t profile_id;
    uint8_t segment_index; /**< Equals segment_count in the cool phase. */
    uint8_t phase; /**< ws_profile_phase_t */
    uint8_t reserved;
    ws_temp_centi_c_t target_centi_c;
    ws_time_ms_t event_time_ms;
} ws_phase_changed_msg_t;

typedef struct {
    uint8_t profile_id;
    uint8_t reserved[3];
    ws_temp_centi_c_t peak_centi_c; /**< Hottest reading during the run. */
    uint32_t duration_ms;
    ws_time_ms_t event_time_ms;
} ws_run_completed_msg_t;

typedef struct {
    uint8_t profile_id;
    uint8_t segment_index;
    ws_actor_t actor; /**< Who sent AbortRun, else the system. */
    uint8_t reason; /**< ws_abort_reason_t */
    uint8_t reserved;
    uint16_t fault_code; /**< ws_fault_code_t behind WS_ABORT_SAFETY, if known. */
    ws_temp_centi_c_t temp_centi_c; /**< Last known temperature. */
    uint32_t duration_ms;
    ws_time_ms_t event_time_ms;
} ws_run_aborted_msg_t;

/** @brief Also ended by the next PhaseChanged, and by the end of the run. */
typedef struct {
    uint8_t profile_id;
    uint8_t segment_index;
    uint8_t active; /**< 0 = the target of the profile applies again. */
    uint8_t reserved;
    ws_temp_centi_c_t target_centi_c; /**< The target that applies now. */
    ws_actor_t actor;
    uint16_t reserved2;
    ws_time_ms_t event_time_ms;
} ws_setpoint_overridden_msg_t;

typedef struct {
    ws_pid_gains_t gains;
    uint16_t window_ms;
    ws_actor_t actor;
    ws_time_ms_t event_time_ms;
} ws_control_settings_changed_msg_t;

/** @brief ProfileSelected and ProfileSaved. */
typedef struct {
    uint8_t profile_id;
    uint8_t reserved;
    ws_actor_t actor;
    ws_time_ms_t event_time_ms;
} ws_profile_event_t;

/** @brief The answer to a refused command; carries that command's correlation id. */
typedef struct {
    const char *command; /**< Static literal command name. */
    uint8_t error; /**< Error code of the system named in the header's source. */
    uint8_t reserved;
    ws_actor_t actor;
    ws_time_ms_t event_time_ms;
} ws_command_rejected_msg_t;

/* ---------------------------------------------------------------------------
 * System health change broadcast payload.
 * --------------------------------------------------------------------------- */

typedef struct {
    const char *system_name; /**< Static literal system name. */
    uint8_t state; /**< ws_health_t */
    uint8_t reserved[3];
    ws_time_ms_t event_time_ms;
} ws_health_changed_msg_t;

/* Enforce §3.3 per-system queue payload budgets at compile time. */
_Static_assert(sizeof(ws_set_temp_cal_cmd_t) <= WS_TEMP_SAMPLING_QUEUE_PAYLOAD,
               "ws_set_temp_cal_cmd_t exceeds temp_sampling 16 B queue budget");
_Static_assert(sizeof(ws_temp_sample_msg_t) <= WS_SAFETY_MONITOR_QUEUE_PAYLOAD,
               "ws_temp_sample_msg_t exceeds safety_monitor 32 B queue budget");
_Static_assert(sizeof(ws_fault_event_t) <= WS_SAFETY_MONITOR_QUEUE_PAYLOAD,
               "ws_fault_event_t exceeds safety_monitor 32 B queue budget");
_Static_assert(sizeof(ws_fault_cmd_t) <= WS_SAFETY_MONITOR_QUEUE_PAYLOAD,
               "ws_fault_cmd_t exceeds safety_monitor 32 B queue budget");
_Static_assert(sizeof(ws_heater_window_msg_t) <= WS_SAFETY_MONITOR_QUEUE_PAYLOAD,
               "ws_heater_window_msg_t exceeds safety_monitor 32 B queue budget");
_Static_assert(sizeof(ws_health_changed_msg_t) <= WS_SAFETY_MONITOR_QUEUE_PAYLOAD,
               "ws_health_changed_msg_t exceeds safety_monitor 32 B queue budget");
_Static_assert(sizeof(ws_set_safety_limits_cmd_t) <= WS_SAFETY_MONITOR_QUEUE_PAYLOAD,
               "ws_set_safety_limits_cmd_t exceeds safety_monitor 32 B queue budget");
_Static_assert(sizeof(ws_save_profile_cmd_t) <= WS_OVEN_CONTROL_QUEUE_PAYLOAD,
               "ws_save_profile_cmd_t exceeds oven_control 128 B queue budget");
_Static_assert(sizeof(ws_profile_cmd_t) <= WS_OVEN_CONTROL_QUEUE_PAYLOAD,
               "ws_profile_cmd_t exceeds oven_control 128 B queue budget");
_Static_assert(sizeof(ws_abort_run_cmd_t) <= WS_OVEN_CONTROL_QUEUE_PAYLOAD,
               "ws_abort_run_cmd_t exceeds oven_control 128 B queue budget");
_Static_assert(sizeof(ws_override_setpoint_cmd_t) <= WS_OVEN_CONTROL_QUEUE_PAYLOAD,
               "ws_override_setpoint_cmd_t exceeds oven_control 128 B queue budget");
_Static_assert(sizeof(ws_set_control_settings_cmd_t) <= WS_OVEN_CONTROL_QUEUE_PAYLOAD,
               "ws_set_control_settings_cmd_t exceeds oven_control 128 B queue budget");
_Static_assert(sizeof(ws_safety_limits_changed_msg_t) <= WS_OVEN_CONTROL_EVENT_PAYLOAD,
               "ws_safety_limits_changed_msg_t exceeds oven_control 32 B event budget");
_Static_assert(sizeof(ws_temp_sample_msg_t) <= WS_OVEN_CONTROL_EVENT_PAYLOAD,
               "ws_temp_sample_msg_t exceeds oven_control 32 B event budget");
_Static_assert(sizeof(ws_fault_event_t) <= WS_OVEN_CONTROL_EVENT_PAYLOAD,
               "ws_fault_event_t exceeds oven_control 32 B event budget");
/* The planned listeners (gui, run_logger) have 32 B slots. */
_Static_assert(sizeof(ws_run_started_msg_t) <= 32u, "ws_run_started_msg_t exceeds 32 B");
_Static_assert(sizeof(ws_phase_changed_msg_t) <= 32u, "ws_phase_changed_msg_t exceeds 32 B");
_Static_assert(sizeof(ws_run_completed_msg_t) <= 32u, "ws_run_completed_msg_t exceeds 32 B");
_Static_assert(sizeof(ws_profile_event_t) <= 32u, "ws_profile_event_t exceeds 32 B");
_Static_assert(sizeof(ws_run_aborted_msg_t) <= 32u, "ws_run_aborted_msg_t exceeds 32 B");
_Static_assert(sizeof(ws_setpoint_overridden_msg_t) <= 32u, "ws_setpoint_overridden_msg_t > 32 B");
_Static_assert(sizeof(ws_control_settings_changed_msg_t) <= 32u,
               "ws_control_settings_changed_msg_t exceeds 32 B");
_Static_assert(sizeof(ws_temp_cal_changed_msg_t) <= 32u, "ws_temp_cal_changed_msg_t exceeds 32 B");
_Static_assert(sizeof(ws_command_rejected_msg_t) <= 32u, "ws_command_rejected_msg_t exceeds 32 B");

/** @brief Bounds-checked byte copy for fixed-size bus payloads (avoids unsafe memcpy). */
static inline bool ws_copy_bytes(void *dst, size_t dst_cap, const void *src, size_t len)
{
    if (dst == NULL || src == NULL || len > dst_cap) {
        return false;
    }
    uint8_t *d = (uint8_t *)dst;
    const uint8_t *s = (const uint8_t *)src;
    for (size_t i = 0u; i < len; ++i) {
        d[i] = s[i];
    }
    return true;
}

/** @brief Human-readable name for a ws_fault_code_t value. */
static inline const char *ws_fault_code_str(ws_fault_code_t code)
{
    switch (code) {
    case WS_FAULT_NONE:
        return "NONE";
    case WS_FAULT_SENSOR_OPEN:
        return "SENSOR_OPEN";
    case WS_FAULT_SENSOR_SHORT:
        return "SENSOR_SHORT";
    case WS_FAULT_SENSOR_NOISE:
        return "SENSOR_NOISE";
    case WS_FAULT_SPI_COMM:
        return "SPI_COMM";
    case WS_FAULT_SENSOR_STALE:
        return "SENSOR_STALE";
    case WS_FAULT_RUNAWAY_DETECTED:
        return "RUNAWAY_DETECTED";
    case WS_FAULT_OVERTEMP:
        return "OVERTEMP";
    case WS_FAULT_OUTPUT_TIMEOUT:
        return "OUTPUT_TIMEOUT";
    case WS_FAULT_NO_TEMP_RISE:
        return "NO_TEMP_RISE";
    case WS_FAULT_UNCOMMANDED_HEAT:
        return "UNCOMMANDED_HEAT";
    default:
        return "UNKNOWN";
    }
}

#ifdef __cplusplus
}
#endif

#endif /* WS_REFLOW_EVENTS_H */
