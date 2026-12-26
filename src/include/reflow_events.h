/**
 * @file reflow_events.h
 * @brief Shared internal bus event/command names, payloads, and role-aware actor types.
 *
 * Compulsory names per docs/project_understanding.md §3.2, §3.4, and §10.
 * Payloads stay inside the firmware image as plain C17 structs sized to fit
 * the §3.3 per-system queue budgets (temp_sampling: 8x16 B, safety_monitor: 8x32 B).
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

/* Single-handler commands (imperative). */
#define WS_CMD_CLEAR_FAULT "ClearFault"
#define WS_CMD_RESET_FAULT "ResetFault"
#define WS_CMD_SET_TEMP_CAL "SetTempCalOffset"

/* Per-system queue budgets (project_understanding.md §3.3). */
#define WS_TEMP_SAMPLING_QUEUE_DEPTH 8u
#define WS_TEMP_SAMPLING_QUEUE_PAYLOAD 16u

#define WS_SAFETY_MONITOR_QUEUE_DEPTH 8u
#define WS_SAFETY_MONITOR_QUEUE_PAYLOAD 32u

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

/* ---------------------------------------------------------------------------
 * Heater control-window heartbeat seam (F5 — produced by oven_control in P3).
 * --------------------------------------------------------------------------- */

typedef struct {
    uint8_t output_commanded_on; /**< 1 = heater duty > 0 / active; 0 = heater idle/off. */
    uint8_t duty_percent; /**< 0..100 commanded output duty. */
    uint16_t window_ms; /**< Control window duration in ms (e.g. 2000 ms). */
    ws_time_ms_t update_time_ms; /**< Monotonic timestamp of this window update. */
} ws_heater_window_msg_t;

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
