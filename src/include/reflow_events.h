/**
 * @file reflow_events.h
 * @brief The oven's messages (reflow_messages.h) plus what only the firmware's bus needs.
 *
 * Queue budgets per docs/project_understanding.md §3.3: temp_sampling 8x16 B, safety_monitor
 * 8x32 B, oven_control 8x128 B commands + 8x32 B events, host_link 16x64 B.
 */
#ifndef WS_REFLOW_EVENTS_H
#define WS_REFLOW_EVENTS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <isystem.h>
#include <reflow_messages.h>
#include <ws/error/error.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Per-system queue budgets (project_understanding.md §3.3). */
#define WS_TEMP_SAMPLING_QUEUE_DEPTH 8u
#define WS_TEMP_SAMPLING_QUEUE_PAYLOAD 16u

#define WS_SAFETY_MONITOR_QUEUE_DEPTH 8u
#define WS_SAFETY_MONITOR_QUEUE_PAYLOAD 32u

#define WS_OVEN_CONTROL_QUEUE_DEPTH 8u
#define WS_OVEN_CONTROL_QUEUE_PAYLOAD 128u /* one whole profile, so a save is never partial */
#define WS_OVEN_CONTROL_EVENT_DEPTH 8u
#define WS_OVEN_CONTROL_EVENT_PAYLOAD 32u

#define WS_HOST_LINK_QUEUE_DEPTH 16u
#define WS_HOST_LINK_QUEUE_PAYLOAD 64u

/* A computer may not fill the queues of the systems it commands: the abort button and the messages
 * safety_monitor watches over need room in every turn. AbortRun does not count here; one more of
 * those fits in every turn. */
#define WS_HOST_LINK_COMMANDS_PER_STEP 4u
_Static_assert(WS_OVEN_CONTROL_QUEUE_DEPTH >= WS_HOST_LINK_COMMANDS_PER_STEP + 2u,
               "no room for AbortRun from the computer and from the button");
_Static_assert(WS_SAFETY_MONITOR_QUEUE_DEPTH >= WS_HOST_LINK_COMMANDS_PER_STEP + 4u,
               "no room for a turn's TemperatureSampled and HeaterWindowUpdated");

WS_ERROR_TYPE(ws_oven_control_err_t, ws_oven_control_error_t);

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
_Static_assert(sizeof(ws_safety_limits_changed_msg_t) <= 32u,
               "ws_safety_limits_changed_msg_t exceeds 32 B");
_Static_assert(sizeof(ws_temp_cal_changed_msg_t) <= 32u, "ws_temp_cal_changed_msg_t exceeds 32 B");
_Static_assert(sizeof(ws_command_rejected_msg_t) <= 32u, "ws_command_rejected_msg_t exceeds 32 B");
_Static_assert(sizeof(ws_link_status_msg_t) <= 32u, "ws_link_status_msg_t exceeds 32 B");
_Static_assert(sizeof(ws_health_changed_msg_t) <= 32u, "ws_health_changed_msg_t exceeds 32 B");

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

#ifdef __cplusplus
}
#endif

#endif /* WS_REFLOW_EVENTS_H */
