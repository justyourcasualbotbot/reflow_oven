/**
 * @file ui_sim.c
 * @brief The real application on a simulated oven, driven by text lines. Host only.
 *
 * This is the engine behind the browser simulator (scripts/test.sh --sim-ui). It reads one command
 * per line from stdin and answers with JSON lines on stdout, ending with {"type":"done"}. Simulated
 * time only passes in `step <ms>`, so a script always gets the same result. tests/sim/ui/bridge.py
 * paces it and connects it to the browser.
 *
 * Every value it reports comes from the firmware, and only the firmware accepts or refuses a
 * command. See s_execute() for the command list.
 */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <app_test_hooks.h>
#include <reflow_events.h>
#include <temp_sampling.h>

#include "app_on_oven.h"

#define MAX_WORDS 16u
#define MAX_STEP_MS 60000u
#define SLOPE_TURNS 50u /* the slope on screen covers 5 s */
#define STALL_MS 5000u /* long enough for F5 */
#define PUSH_ABOVE_C 10.0f /* a runaway or overtemp push stops this far above the F4 limit */

typedef struct {
    app_on_oven_t bench;
    ws_actor_t actor;
    uint32_t stall_ms; /**< The main loop hangs for this much longer. */
    uint32_t button_turns; /**< The abort button is still held for this many turns. */
    uint32_t last_point_s; /**< Last whole second that was reported. */
    bool runaway;
    bool overtemp;
    float cool_to_c; /**< After a repair, cool quickly to this. 0 = no. */

    /* What the screen needs to remember, taken from events. */
    const char *outcome; /**< How the last run ended, or "IDLE". */
    uint32_t run_ms;
    ws_temp_centi_c_t peak_centi_c;
    ws_temp_sample_msg_t sample;
    ws_temp_centi_c_t cal_centi_c;
    uint8_t temp_health;

    ws_temp_centi_c_t slope_ring[SLOPE_TURNS];
    uint32_t slope_count;

    uint16_t check_mask; /**< Faults present when ClearFault or ResetFault was sent. */
} ui_sim_t;

static ui_sim_t s_ui;
static ws_queue_t s_obs;
WS_BUS_QUEUE_STORAGE(s_obs_storage, 64u, 32u);

typedef struct {
    const char *label;
    const char *text;
} fault_info_t;

static const fault_info_t k_fault[] = {
    [WS_FAULT_NONE] = { "", "" },
    [WS_FAULT_SENSOR_OPEN] = { "F1", "Thermocouple wire is open" },
    [WS_FAULT_SENSOR_SHORT] = { "F1", "Thermocouple is shorted" },
    [WS_FAULT_SENSOR_NOISE] = { "F1", "Reading jumped more than the oven can" },
    [WS_FAULT_SPI_COMM] = { "F1", "No answer from the MAX31855" },
    [WS_FAULT_SENSOR_STALE] = { "F2", "No valid reading in time" },
    [WS_FAULT_RUNAWAY_DETECTED] = { "F3", "Heating faster than the limit" },
    [WS_FAULT_OVERTEMP] = { "F4", "Hotter than the limit" },
    [WS_FAULT_OUTPUT_TIMEOUT] = { "F5", "Control loop stopped refreshing the heater" },
    [WS_FAULT_NO_TEMP_RISE] = { "F15", "High duty but the temperature does not rise" },
    [WS_FAULT_UNCOMMANDED_HEAT] = { "F16", "Heating while the heater is commanded OFF" },
};
_Static_assert(sizeof(k_fault) / sizeof(k_fault[0]) == (size_t)WS_FAULT_LAST + 1u,
               "describe every fault code");

static const char *const k_phase[] = { "IDLE", "PREHEAT", "SOAK", "REFLOW", "COOL" };
static const char *const k_role[] = { "GUEST", "OPERATOR", "ADMIN", "SYSTEM" };
static const char *const k_validity[] = { "VALID", "OPEN", "SHORT", "NOISE", "SPI_COMM" };
static const char *const k_health[] = {
    [WS_HEALTH_HEALTHY] = "HEALTHY",
    [WS_HEALTH_DEGRADED] = "DEGRADED",
    [WS_HEALTH_STOPPED] = "STOPPED",
    [WS_HEALTH_FAILED] = "FAILED",
};
static const char *const k_abort[] = {
    [WS_ABORT_NONE] = "NONE",
    [WS_ABORT_REQUESTED] = "REQUESTED",
    [WS_ABORT_SAFETY] = "SAFETY",
    [WS_ABORT_SENSOR_LOST] = "SENSOR_LOST",
    [WS_ABORT_TOO_SLOW] = "TOO_SLOW",
    [WS_ABORT_COOL_TIMEOUT] = "COOL_TIMEOUT",
    [WS_ABORT_STOPPED] = "STOPPED",
    [WS_ABORT_OUTPUT_INHIBITED] = "OUTPUT_INHIBITED",
    [WS_ABORT_OUTPUT_FAULT] = "OUTPUT_FAULT",
};
static const char *const k_oven_err[] = {
    [WS_OVEN_CONTROL_OK] = "OK",
    [WS_OVEN_CONTROL_BAD_CONFIG] = "BAD_CONFIG",
    [WS_OVEN_CONTROL_NOT_RUNNING] = "NOT_RUNNING",
    [WS_OVEN_CONTROL_BAD_COMMAND] = "BAD_COMMAND",
    [WS_OVEN_CONTROL_PROFILE_INVALID] = "PROFILE_INVALID",
    [WS_OVEN_CONTROL_PROFILE_OUT_OF_RANGE] = "PROFILE_OUT_OF_RANGE",
    [WS_OVEN_CONTROL_RUN_STATE_CONFLICT] = "RUN_STATE_CONFLICT",
    [WS_OVEN_CONTROL_SENSOR_NOT_READY] = "SENSOR_NOT_READY",
    [WS_OVEN_CONTROL_HEAT_NOT_ALLOWED] = "HEAT_NOT_ALLOWED",
    [WS_OVEN_CONTROL_VALUE_OUT_OF_RANGE] = "VALUE_OUT_OF_RANGE",
    [WS_OVEN_CONTROL_NOT_PERMITTED] = "NOT_PERMITTED",
};
static const char *const k_temp_err[] = {
    [WS_TEMP_SAMPLING_OK] = "OK",
    [WS_TEMP_SAMPLING_BAD_CONFIG] = "BAD_CONFIG",
    [WS_TEMP_SAMPLING_NOT_RUNNING] = "NOT_RUNNING",
    [WS_TEMP_SAMPLING_BUS_FAILED] = "BUS_FAILED",
    [WS_TEMP_SAMPLING_BAD_COMMAND] = "BAD_COMMAND",
    [WS_TEMP_SAMPLING_CAL_OUT_OF_RANGE] = "CAL_OUT_OF_RANGE",
    [WS_TEMP_SAMPLING_SETTINGS_LOCKED] = "SETTINGS_LOCKED",
};
static const char *const k_safety_err[] = {
    [WS_SAFETY_OK] = "OK",
    [WS_SAFETY_BAD_CONFIG] = "BAD_CONFIG",
    [WS_SAFETY_NOT_RUNNING] = "NOT_RUNNING",
    [WS_SAFETY_BAD_COMMAND] = "BAD_COMMAND",
    [WS_SAFETY_LIMIT_OUT_OF_RANGE] = "LIMIT_OUT_OF_RANGE",
    [WS_SAFETY_SETTINGS_LOCKED] = "SETTINGS_LOCKED",
};

#define NAME_OF(table, index) s_name((table), sizeof(table) / sizeof((table)[0]), (index))

static const char *s_name(const char *const *table, size_t count, size_t index)
{
    return (index < count && table[index] != NULL) ? table[index] : "UNKNOWN";
}

static uint32_t s_now_ms(void)
{
    return (uint32_t)(ws_board_time_us() / UINT64_C(1000));
}

static double s_c(ws_temp_centi_c_t centi)
{
    return (double)centi / 100.0;
}

static const char *s_bool(bool b)
{
    return b ? "true" : "false";
}

/* ---------------------------------------------------------------------------
 * Output. Every string printed here is a literal or a profile name, so none needs escaping.
 * --------------------------------------------------------------------------- */

/** kind: cmd, event, tick (once a second), or sim. level: ok, info, warn or err. */
static void s_log_start(const char *kind, const char *level, const char *name)
{
    printf(
        "{\"type\":\"log\",\"t\":%u,\"kind\":\"%s\",\"level\":\"%s\",\"name\":\"%s\",\"text\":\"",
        (unsigned)s_now_ms(), kind, level, name);
}

static void s_log_end(void)
{
    puts("\"}");
}

static void s_note(const char *level, const char *name, const char *text)
{
    s_log_start("sim", level, name);
    printf("%s", text);
    s_log_end();
}

static void s_print_profile(const ws_profile_t *p)
{
    printf("{\"id\":%u,\"name\":\"%s\",\"segments\":[", (unsigned)p->id, p->name);
    for (uint8_t i = 0u; i < p->segment_count; ++i) {
        const ws_profile_segment_t *seg = &p->segments[i];
        printf("%s{\"phase\":\"%s\",\"target\":%.2f,\"ramp\":%.2f,\"hold\":%u}",
               (i > 0u) ? "," : "", NAME_OF(k_phase, seg->phase), s_c(seg->target_centi_c),
               (double)seg->ramp_centi_c_per_s / 100.0, (unsigned)seg->hold_s);
    }
    printf("]}");
}

/** Everything that stays the same until the next power cycle, so the page repeats no constant. */
static void s_print_boot(void)
{
    const ws_safety_monitor_t *safety = ws_app_test_safety_monitor();
    const ws_oven_control_t *oven = ws_app_test_oven_control();
    const ws_safety_cfg_t *cfg = &safety->cfg;

    printf("{\"type\":\"boot\",\"profiles\":[");
    s_print_profile(ws_profile_builtin(WS_PROFILE_ID_SAC305));
    printf(",");
    s_print_profile(ws_profile_builtin(WS_PROFILE_ID_SN63PB37));
    printf("],\"ram_id\":%u,\"max_segments\":%u,\"faults\":[", (unsigned)WS_PROFILE_ID_RAM,
           (unsigned)WS_PROFILE_MAX_SEGMENTS);
    for (unsigned i = 1u; i <= (unsigned)WS_FAULT_LAST; ++i) {
        printf("%s{\"code\":%u,\"label\":\"%s\",\"name\":\"%s\",\"text\":\"%s\"}",
               (i > 1u) ? "," : "", i, k_fault[i].label, ws_fault_code_str((ws_fault_code_t)i),
               k_fault[i].text);
    }
    printf("],\"limit_min\":[%.0f,%.0f,%u],\"limit_max\":[%.0f,%.0f,%u]",
           s_c(cfg->limit_floor.max_temp_centi_c),
           s_c(cfg->limit_floor.max_runaway_slope_centi_c_per_min),
           (unsigned)cfg->limit_floor.sensor_stale_timeout_ms,
           s_c(safety->ceiling.max_temp_centi_c),
           s_c(safety->ceiling.max_runaway_slope_centi_c_per_min),
           (unsigned)safety->ceiling.sensor_stale_timeout_ms);
    printf(",\"fixed\":{\"f5_ms\":%u,\"f15_c\":%.0f,\"f15_ms\":%u,\"f15_duty\":%u,"
           "\"f16_c\":%.0f,\"f16_ms\":%u,\"f16_grace_ms\":%u}",
           (unsigned)cfg->output_timeout_ms, s_c(cfg->no_rise_min_centi_c),
           (unsigned)cfg->no_rise_window_ms, (unsigned)cfg->no_rise_duty_percent,
           s_c(cfg->idle_rise_max_centi_c), (unsigned)cfg->idle_rise_window_ms,
           (unsigned)cfg->idle_rise_grace_ms);
    printf(",\"window_min\":%u,\"window_max\":%u,\"cal_max\":%.0f,\"cool_c\":%.0f,"
           "\"max_hold_s\":%u,\"min_ramp\":%.2f,\"power_w\":%.0f}\n",
           (unsigned)oven->cfg.window_min_ms, (unsigned)oven->cfg.window_max_ms,
           s_c(WS_TEMP_CAL_LIMIT_CENTI_C), s_c(oven->cfg.limits.cool_done_centi_c),
           (unsigned)oven->cfg.limits.max_hold_s,
           (double)oven->cfg.limits.min_ramp_centi_c_per_s / 100.0,
           (double)s_ui.bench.oven.power_w);
}

static double s_slope_c_per_s(void)
{
    if (s_ui.slope_count < 2u) {
        return 0.0;
    }
    const uint32_t span = (s_ui.slope_count < SLOPE_TURNS) ? s_ui.slope_count : SLOPE_TURNS;
    const ws_temp_centi_c_t newest = s_ui.slope_ring[(s_ui.slope_count - 1u) % SLOPE_TURNS];
    const ws_temp_centi_c_t oldest = s_ui.slope_ring[(s_ui.slope_count - span) % SLOPE_TURNS];
    return s_c(newest - oldest) * 1000.0 / (double)((span - 1u) * WS_CFG_TEMP_SAMPLE_PERIOD_MS);
}

static bool s_profile_usable(const ws_oven_control_t *oven, uint8_t id)
{
    ws_profile_t copy = { 0 };
    return ws_oven_control_get_profile(oven, id, &copy);
}

static void s_print_injections(void)
{
    const app_on_oven_t *b = &s_ui.bench;
    const struct {
        const char *name;
        bool active;
    } k_list[] = {
        { "open", b->probe_open },       { "short", b->probe_short },
        { "stale", b->sensor_dead },     { "fallout", b->probe_fell_out },
        { "stall", s_ui.stall_ms > 0u }, { "stuck", b->heater_stuck_on },
        { "runaway", s_ui.runaway },     { "overtemp", s_ui.overtemp },
    };
    bool first = true;
    printf(",\"inject\":[");
    for (size_t i = 0u; i < sizeof(k_list) / sizeof(k_list[0]); ++i) {
        if (k_list[i].active) {
            printf("%s\"%s\"", first ? "" : ",", k_list[i].name);
            first = false;
        }
    }
    printf("]");
}

static void s_print_frame(bool point)
{
    const ws_oven_control_t *oven = ws_app_test_oven_control();
    const ws_safety_monitor_t *safety = ws_app_test_safety_monitor();
    const ws_oven_control_status_t st = ws_oven_control_status(oven);
    const ws_safety_limits_t lim = ws_safety_monitor_limits(safety);

    if (st.run_active) {
        s_ui.run_ms = s_now_ms() - oven->engine.run_start_ms;
        s_ui.peak_centi_c = oven->engine.peak_centi_c;
    }
    printf("{\"type\":\"frame\",\"t\":%u,\"pt\":%s,\"temp\":%.2f,\"raw\":%.2f,\"validity\":\"%s\"",
           (unsigned)s_now_ms(), s_bool(point), s_c(s_ui.sample.temp_centi_c),
           s_c(s_ui.sample.raw_temp_centi_c), NAME_OF(k_validity, s_ui.sample.validity));
    printf(",\"slope\":%.3f,\"chamber\":%.2f,\"element\":%.2f,\"room\":%.1f", s_slope_c_per_s(),
           (double)s_ui.bench.oven.chamber_c, (double)s_ui.bench.oven.element_c,
           (double)s_ui.bench.oven.room_c);
    printf(",\"ssr\":%s,\"ssr_on_ms\":%u,\"duty\":%.1f,\"window\":%u", s_bool(ws_board_ssr_is_on()),
           (unsigned)s_ui.bench.ssr_on_ms, (double)st.duty_permille / 10.0, (unsigned)st.window_ms);
    printf(",\"run\":%s,\"heating\":%s,\"state\":\"%s\",\"tuning\":%s", s_bool(st.run_active),
           s_bool(st.wants_heat), st.run_active ? NAME_OF(k_phase, st.phase) : s_ui.outcome,
           s_bool(st.tuning));
    printf(",\"profile\":%u,\"selected\":%u,\"segment\":%u,\"run_ms\":%u,\"peak\":%.2f",
           (unsigned)st.profile_id, (unsigned)st.selected_id, (unsigned)st.segment_index,
           (unsigned)s_ui.run_ms, s_c(s_ui.peak_centi_c));
    if (st.run_active) {
        printf(",\"set\":%.2f,\"target\":%.2f", s_c(st.setpoint_centi_c),
               s_c(ws_profile_engine_target(&oven->engine)));
    }
    printf(",\"overridden\":%s,\"mask\":%u,\"latched\":%u", s_bool(st.overridden),
           (unsigned)ws_safety_monitor_active_mask(safety), (unsigned)safety->reset_required_mask);
    printf(",\"gains\":[%u,%u,%u],\"cal\":%.2f,\"limits\":[%.2f,%.2f,%u]",
           (unsigned)st.gains.kp_milli, (unsigned)st.gains.ki_milli, (unsigned)st.gains.kd_milli,
           s_c(s_ui.cal_centi_c), s_c(lim.max_temp_centi_c),
           s_c(lim.max_runaway_slope_centi_c_per_min), (unsigned)lim.sensor_stale_timeout_ms);
    printf(",\"max_target\":%.2f,\"max_ramp\":%.2f,\"usable\":[%s,%s,%s]",
           s_c(oven->limits.max_target_centi_c),
           (double)oven->limits.max_ramp_centi_c_per_s / 100.0,
           s_bool(s_profile_usable(oven, WS_PROFILE_ID_SAC305)),
           s_bool(s_profile_usable(oven, WS_PROFILE_ID_SN63PB37)),
           s_bool(s_profile_usable(oven, WS_PROFILE_ID_RAM)));
    printf(
        ",\"health\":{\"temp_sampling\":\"%s\",\"oven_control\":\"%s\",\"safety_monitor\":\"%s\"}",
        NAME_OF(k_health, s_ui.temp_health), NAME_OF(k_health, oven->health.state),
        NAME_OF(k_health, safety->health.state));
    s_print_injections();
    printf(",\"role\":\"%s\"}\n", NAME_OF(k_role, s_ui.actor.role));
}

/* ---------------------------------------------------------------------------
 * Bus events.
 * --------------------------------------------------------------------------- */

/** Copy the payload of the event at hand into @p dst; false if it has another size. */
#define EVENT_AS(dst) (len == sizeof(dst) && ws_copy_bytes(&(dst), sizeof(dst), buf, len))

static bool s_log_fault_event(const char *type, const uint8_t *buf, uint16_t len)
{
    ws_fault_event_t e = { 0 };
    if (!EVENT_AS(e)) {
        return false;
    }
    const bool raised = strcmp(type, WS_EVT_FAULT_RAISED) == 0;
    const ws_fault_code_t code = (ws_fault_code_t)e.fault_code;
    s_log_start("event", raised ? "err" : "ok", type);
    printf("%s %s (code %u)", (code <= WS_FAULT_LAST) ? k_fault[code].label : "?",
           ws_fault_code_str(code), (unsigned)code);
    if (!raised) {
        printf(" by %s", NAME_OF(k_role, e.actor.role));
    } else if (code == WS_FAULT_RUNAWAY_DETECTED) {
        printf(" at %.0f C/min", s_c(e.detail_value));
    } else if (code == WS_FAULT_SENSOR_STALE || code == WS_FAULT_OUTPUT_TIMEOUT) {
        printf(" after %d ms", (int)e.detail_value);
    } else if (code == WS_FAULT_OVERTEMP) {
        printf(" at %.1f C", s_c(e.detail_value));
    }
    if (e.requires_reset != 0u) {
        printf(", latched: needs ResetFault");
    }
    s_log_end();
    return true;
}

static bool s_log_run_event(const char *type, const uint8_t *buf, uint16_t len)
{
    if (strcmp(type, WS_EVT_RUN_STARTED) == 0) {
        ws_run_started_msg_t e = { 0 };
        if (!EVENT_AS(e)) {
            return false;
        }
        s_log_start("event", "ok", type);
        printf("profile %u, %u heating segments, tuning %u, from %.1f C, by %s",
               (unsigned)e.profile_id, (unsigned)e.segment_count, (unsigned)e.tuning,
               s_c(e.start_centi_c), NAME_OF(k_role, e.actor.role));
    } else if (strcmp(type, WS_EVT_PHASE_CHANGED) == 0) {
        ws_phase_changed_msg_t e = { 0 };
        if (!EVENT_AS(e)) {
            return false;
        }
        s_log_start("event", "info", type);
        if (e.phase != (uint8_t)WS_PHASE_COOL) {
            printf("segment %u, ", (unsigned)e.segment_index + 1u);
        }
        printf("%s, target %.1f C", NAME_OF(k_phase, e.phase), s_c(e.target_centi_c));
    } else if (strcmp(type, WS_EVT_RUN_COMPLETED) == 0) {
        ws_run_completed_msg_t e = { 0 };
        if (!EVENT_AS(e)) {
            return false;
        }
        s_ui.outcome = "COMPLETED";
        s_ui.run_ms = e.duration_ms;
        s_ui.peak_centi_c = e.peak_centi_c;
        s_log_start("event", "ok", type);
        printf("peak %.1f C after %u s", s_c(e.peak_centi_c), (unsigned)(e.duration_ms / 1000u));
    } else if (strcmp(type, WS_EVT_RUN_ABORTED) == 0) {
        ws_run_aborted_msg_t e = { 0 };
        if (!EVENT_AS(e)) {
            return false;
        }
        s_ui.outcome = "ABORTED";
        s_ui.run_ms = e.duration_ms;
        s_log_start("event", "err", type);
        printf("%s", NAME_OF(k_abort, e.reason));
        if (e.fault_code != 0u) {
            printf(" (%s)", ws_fault_code_str((ws_fault_code_t)e.fault_code));
        }
        printf(" at %.1f C after %u s, by %s", s_c(e.temp_centi_c),
               (unsigned)(e.duration_ms / 1000u), NAME_OF(k_role, e.actor.role));
    } else {
        ws_setpoint_overridden_msg_t e = { 0 };
        if (strcmp(type, WS_EVT_SETPOINT_OVERRIDDEN) != 0 || !EVENT_AS(e)) {
            return false;
        }
        s_log_start("event", "warn", type);
        printf("segment %u, %s %.1f C, by %s", (unsigned)e.segment_index + 1u,
               (e.active != 0u) ? "target now" : "back to", s_c(e.target_centi_c),
               NAME_OF(k_role, e.actor.role));
    }
    s_log_end();
    return true;
}

static bool s_log_settings_event(const char *type, const uint8_t *buf, uint16_t len)
{
    if (strcmp(type, WS_EVT_CONTROL_SETTINGS_CHANGED) == 0) {
        ws_control_settings_changed_msg_t e = { 0 };
        if (!EVENT_AS(e)) {
            return false;
        }
        s_log_start("event", "ok", type);
        printf("Kp %u, Ki %u, Kd %u, window %u ms, by %s", (unsigned)e.gains.kp_milli,
               (unsigned)e.gains.ki_milli, (unsigned)e.gains.kd_milli, (unsigned)e.window_ms,
               NAME_OF(k_role, e.actor.role));
    } else if (strcmp(type, WS_EVT_SAFETY_LIMITS_CHANGED) == 0) {
        ws_safety_limits_changed_msg_t e = { 0 };
        if (!EVENT_AS(e)) {
            return false;
        }
        s_log_start("event", "ok", type);
        printf("F4 %.0f C, F3 %.0f C/min, F2 %u ms, by %s", s_c(e.limits.max_temp_centi_c),
               s_c(e.limits.max_runaway_slope_centi_c_per_min),
               (unsigned)e.limits.sensor_stale_timeout_ms, NAME_OF(k_role, e.actor.role));
    } else {
        ws_temp_cal_changed_msg_t e = { 0 };
        if (strcmp(type, WS_EVT_TEMP_CAL_CHANGED) != 0 || !EVENT_AS(e)) {
            return false;
        }
        s_ui.cal_centi_c = e.cal_offset_centi_c;
        s_log_start("event", "ok", type);
        printf("offset %+.2f C, by %s", s_c(e.cal_offset_centi_c), NAME_OF(k_role, e.actor.role));
    }
    s_log_end();
    return true;
}

static bool s_log_profile_event(const char *type, const uint8_t *buf, uint16_t len)
{
    const bool saved = strcmp(type, WS_EVT_PROFILE_SAVED) == 0;
    ws_profile_event_t e = { 0 };
    if ((!saved && strcmp(type, WS_EVT_PROFILE_SELECTED) != 0) || !EVENT_AS(e)) {
        return false;
    }
    s_log_start("event", "ok", type);
    printf("profile %u, by %s", (unsigned)e.profile_id, NAME_OF(k_role, e.actor.role));
    s_log_end();
    if (saved) {
        printf("{\"type\":\"profile\",\"profile\":");
        s_print_profile(&ws_app_test_oven_control()->ram_profile);
        puts("}");
    }
    return true;
}

static bool s_log_rejection(const ws_msg_header_t *hdr, const uint8_t *buf, uint16_t len)
{
    ws_command_rejected_msg_t e = { 0 };
    if (strcmp(hdr->type, WS_EVT_COMMAND_REJECTED) != 0 || !EVENT_AS(e)) {
        return false;
    }
    const char *source = (hdr->source != NULL) ? hdr->source : "?";
    const char *why = NAME_OF(k_oven_err, e.error);
    if (strcmp(source, "temp_sampling") == 0) {
        why = NAME_OF(k_temp_err, e.error);
    } else if (strcmp(source, "safety_monitor") == 0) {
        why = NAME_OF(k_safety_err, e.error);
    }
    s_log_start("event", "warn", hdr->type);
    printf("%s: %s, from %s", e.command, why, source);
    s_log_end();
    return true;
}

static bool s_log_health_event(const char *type, const uint8_t *buf, uint16_t len)
{
    ws_health_changed_msg_t e = { 0 };
    if (strcmp(type, WS_EVT_HEALTH_CHANGED) != 0 || !EVENT_AS(e)) {
        return false;
    }
    if (strcmp(e.system_name, "temp_sampling") == 0) {
        s_ui.temp_health = e.state;
    }
    s_log_start("event", (e.state == (uint8_t)WS_HEALTH_HEALTHY) ? "ok" : "warn", type);
    printf("%s is %s", e.system_name, NAME_OF(k_health, e.state));
    s_log_end();
    return true;
}

/** The two messages that never stop. Take the values, and log only one a second. */
static bool s_take_tick_event(const char *type, const uint8_t *buf, uint16_t len, bool log_ticks)
{
    if (strcmp(type, WS_EVT_TEMPERATURE_SAMPLED) == 0) {
        ws_temp_sample_msg_t e = { 0 };
        if (!EVENT_AS(e)) {
            return false;
        }
        s_ui.sample = e;
        if (e.validity == (uint8_t)WS_TEMP_VALID) {
            s_ui.slope_ring[s_ui.slope_count % SLOPE_TURNS] = e.temp_centi_c;
            s_ui.slope_count += 1u;
        } else {
            s_ui.slope_count = 0u;
        }
        if (log_ticks) {
            s_log_start("tick", "info", type);
            printf("%.2f C, %s", s_c(e.temp_centi_c), NAME_OF(k_validity, e.validity));
            s_log_end();
        }
        return true;
    }
    ws_heater_window_msg_t e = { 0 };
    if (strcmp(type, WS_EVT_HEATER_WINDOW_UPDATED) != 0 || !EVENT_AS(e)) {
        return false;
    }
    s_log_start("tick", "info", type);
    printf("%s, duty %u %%, window %u ms", (e.output_commanded_on != 0u) ? "ON" : "OFF",
           (unsigned)e.duty_percent, (unsigned)e.window_ms);
    s_log_end();
    return true;
}

static void s_drain_events(bool log_ticks)
{
    ws_msg_header_t hdr = { 0 };
    uint8_t buf[32] = { 0 };
    uint16_t len = 0u;
    while (WS_OK(ws_bus_receive(&s_obs, &hdr, buf, sizeof(buf), &len))) {
        const bool fault = strcmp(hdr.type, WS_EVT_FAULT_RAISED) == 0 ||
                           strcmp(hdr.type, WS_EVT_FAULT_CLEARED) == 0;
        const bool known =
            s_take_tick_event(hdr.type, buf, len, log_ticks) ||
            (fault && s_log_fault_event(hdr.type, buf, len)) ||
            s_log_run_event(hdr.type, buf, len) || s_log_settings_event(hdr.type, buf, len) ||
            s_log_profile_event(hdr.type, buf, len) || s_log_rejection(&hdr, buf, len) ||
            s_log_health_event(hdr.type, buf, len);
        if (!known) {
            /* Events of later phases still show up, by name. */
            s_note("info", hdr.type, "");
        }
    }
}

/* ---------------------------------------------------------------------------
 * Time.
 * --------------------------------------------------------------------------- */

/** safety_monitor does not answer a refused ClearFault or ResetFault, so say what is left. */
static void s_check_clear(uint16_t mask_before)
{
    const ws_safety_monitor_t *safety = ws_app_test_safety_monitor();
    const uint16_t left = ws_safety_monitor_active_mask(safety);
    if (mask_before == 0u) {
        s_note("info", "Faults", "There was no fault to clear.");
    } else if (left == 0u) {
        return;
    } else if ((left & (uint16_t)~safety->reset_required_mask) == 0u && left == mask_before) {
        s_note("warn", "Faults", "Still latched. This fault needs ResetFault.");
    } else {
        s_note("warn", "Faults", "Not all faults cleared. Remove the cause, then try again.");
    }
}

static void s_turn(void)
{
    app_on_oven_t *bench = &s_ui.bench;
    const ws_safety_limits_t lim = ws_safety_monitor_limits(ws_app_test_safety_monitor());
    bench->push_c_per_s = s_ui.overtemp ? 40.0f : (s_ui.runaway ? 6.0f : 0.0f);
    bench->push_until_c = ((float)lim.max_temp_centi_c / 100.0f) + PUSH_ABOVE_C;

    if (bench->oven.chamber_c > s_ui.cool_to_c && s_ui.cool_to_c > 0.0f) {
        /* 40 C/s. A single jump would look like sensor noise to the firmware. */
        bench->oven.chamber_c -= 4.0f;
        bench->oven.element_c = bench->oven.chamber_c;
    } else {
        s_ui.cool_to_c = 0.0f;
    }

    if (s_ui.stall_ms > 0u) {
        /* Hanging: time passes and the heater interrupt runs, but the main loop does not. */
        app_on_oven_pass_time(bench, WS_CFG_TEMP_SAMPLE_PERIOD_MS);
        s_ui.stall_ms -= WS_CFG_TEMP_SAMPLE_PERIOD_MS;
        if (s_ui.stall_ms == 0u) {
            s_note("info", "SimInject", "The main loop runs again.");
        }
    } else {
        app_on_oven_press_button(s_ui.button_turns > 0u);
        s_ui.button_turns -= (s_ui.button_turns > 0u) ? 1u : 0u;
        const uint16_t mask_before = s_ui.check_mask;
        const bool check = mask_before != UINT16_MAX;
        s_ui.check_mask = UINT16_MAX;
        app_on_oven_turn(bench);
        s_drain_events(s_now_ms() / 1000u != s_ui.last_point_s);
        if (check) {
            s_check_clear(mask_before);
        }
    }
}

static void s_step(uint32_t ms)
{
    bool reported = false;
    for (uint32_t passed = 0u; passed < ms; passed += WS_CFG_TEMP_SAMPLE_PERIOD_MS) {
        s_turn();
        const uint32_t second = s_now_ms() / 1000u;
        reported = second != s_ui.last_point_s;
        if (reported) {
            s_ui.last_point_s = second;
            s_print_frame(true);
        }
    }
    if (!reported) {
        s_print_frame(false);
    }
}

/* ---------------------------------------------------------------------------
 * Commands.
 * --------------------------------------------------------------------------- */

typedef struct {
    char *word[MAX_WORDS];
    size_t count;
} words_t;

static bool s_is(const words_t *w, size_t index, const char *text)
{
    return index < w->count && strcmp(w->word[index], text) == 0;
}

/** Read a number that fits the field it goes to. Whether it is sensible is up to the firmware. */
static bool s_number(const char *text, double min, double max, double *out)
{
    char *end = NULL;
    const double v = strtod(text, &end);
    if (end == text || *end != '\0' || !(v >= min && v <= max)) {
        return false;
    }
    *out = v;
    return true;
}

static int32_t s_scaled(double value, double scale)
{
    const double v = value * scale;
    return (int32_t)(v + ((v < 0.0) ? -0.5 : 0.5));
}

static void s_send(const char *type, const void *payload, size_t len)
{
    const ws_msg_header_t hdr = { .type = type, .source = "ui_sim", .correlation_id = 1u };
    if (WS_FAILED(ws_bus_publish(ws_app_test_bus(), &hdr, payload, (uint16_t)len))) {
        s_note("err", "Bus", "The command queue is full; the command was not delivered.");
    }
}

static uint8_t s_profile_id(const words_t *w, size_t index)
{
    if (s_is(w, index, "sac305") || s_is(w, index, "1")) {
        return WS_PROFILE_ID_SAC305;
    }
    if (s_is(w, index, "sn63") || s_is(w, index, "sn63pb37") || s_is(w, index, "2")) {
        return WS_PROFILE_ID_SN63PB37;
    }
    if (s_is(w, index, "ram") || s_is(w, index, "3")) {
        return WS_PROFILE_ID_RAM;
    }
    return WS_PROFILE_ID_NONE;
}

static bool s_cmd_start_or_select(const words_t *w)
{
    const bool start = s_is(w, 0u, "start");
    const bool tuning = start && s_is(w, 2u, "tuning");
    const ws_profile_cmd_t cmd = {
        .profile_id = s_profile_id(w, 1u),
        .tuning = tuning ? 1u : 0u,
        .actor = s_ui.actor,
    };
    if (cmd.profile_id == WS_PROFILE_ID_NONE || w->count != (tuning ? 3u : 2u)) {
        return false;
    }
    s_log_start("cmd", "info", start ? WS_CMD_START_RUN : WS_CMD_SELECT_PROFILE);
    printf("profile %u%s, by %s", (unsigned)cmd.profile_id, tuning ? ", tuning run" : "",
           NAME_OF(k_role, cmd.actor.role));
    s_log_end();
    s_send(start ? WS_CMD_START_RUN : WS_CMD_SELECT_PROFILE, &cmd, sizeof(cmd));
    return true;
}

static bool s_cmd_override(const words_t *w)
{
    ws_override_setpoint_cmd_t cmd = { .actor = s_ui.actor };
    double c = 0.0;
    if (w->count != 2u) {
        return false;
    }
    if (s_is(w, 1u, "clear")) {
        cmd.clear = 1u;
    } else if (s_number(w->word[1], -10000.0, 10000.0, &c)) {
        cmd.target_centi_c = s_scaled(c, 100.0);
    } else {
        return false;
    }
    s_log_start("cmd", "info", WS_CMD_OVERRIDE_SETPOINT);
    if (cmd.clear != 0u) {
        printf("clear");
    } else {
        printf("%.1f C", s_c(cmd.target_centi_c));
    }
    printf(", by %s", NAME_OF(k_role, cmd.actor.role));
    s_log_end();
    s_send(WS_CMD_OVERRIDE_SETPOINT, &cmd, sizeof(cmd));
    return true;
}

static bool s_cmd_fault(const words_t *w)
{
    const bool reset = s_is(w, 0u, "reset_fault");
    double code = 0.0;
    if (w->count > 2u || (w->count == 2u && !s_number(w->word[1], 0.0, 65535.0, &code))) {
        return false;
    }
    const ws_fault_cmd_t cmd = { .fault_code = (uint16_t)code, .actor = s_ui.actor };
    s_ui.check_mask = ws_safety_monitor_active_mask(ws_app_test_safety_monitor());
    s_log_start("cmd", "info", reset ? WS_CMD_RESET_FAULT : WS_CMD_CLEAR_FAULT);
    if (cmd.fault_code == 0u) {
        printf("all");
    } else {
        printf("code %u", (unsigned)cmd.fault_code);
    }
    printf(", by %s", NAME_OF(k_role, cmd.actor.role));
    s_log_end();
    s_send(reset ? WS_CMD_RESET_FAULT : WS_CMD_CLEAR_FAULT, &cmd, sizeof(cmd));
    return true;
}

static bool s_cmd_pid(const words_t *w)
{
    double v[4] = { 0.0 };
    if (w->count != 5u) {
        return false;
    }
    for (size_t i = 0u; i < 4u; ++i) {
        if (!s_number(w->word[i + 1u], 0.0, (i == 3u) ? 65535.0 : 4294967295.0, &v[i])) {
            return false;
        }
    }
    const ws_set_control_settings_cmd_t cmd = {
        .gains = { .kp_milli = (uint32_t)v[0],
                   .ki_milli = (uint32_t)v[1],
                   .kd_milli = (uint32_t)v[2] },
        .window_ms = (uint16_t)v[3],
        .actor = s_ui.actor,
    };
    s_log_start("cmd", "info", WS_CMD_SET_CONTROL_SETTINGS);
    printf("Kp %u, Ki %u, Kd %u, window %u ms, by %s", (unsigned)cmd.gains.kp_milli,
           (unsigned)cmd.gains.ki_milli, (unsigned)cmd.gains.kd_milli, (unsigned)cmd.window_ms,
           NAME_OF(k_role, cmd.actor.role));
    s_log_end();
    s_send(WS_CMD_SET_CONTROL_SETTINGS, &cmd, sizeof(cmd));
    return true;
}

static bool s_cmd_cal(const words_t *w)
{
    double c = 0.0;
    if (w->count != 2u || !s_number(w->word[1], -10000.0, 10000.0, &c)) {
        return false;
    }
    const ws_set_temp_cal_cmd_t cmd = {
        .cal_offset_centi_c = s_scaled(c, 100.0),
        .actor = s_ui.actor,
    };
    s_log_start("cmd", "info", WS_CMD_SET_TEMP_CAL);
    printf("%+.2f C, by %s", s_c(cmd.cal_offset_centi_c), NAME_OF(k_role, cmd.actor.role));
    s_log_end();
    s_send(WS_CMD_SET_TEMP_CAL, &cmd, sizeof(cmd));
    return true;
}

static bool s_cmd_limits(const words_t *w)
{
    double temp = 0.0;
    double slope = 0.0;
    double stale = 0.0;
    if (w->count != 4u || !s_number(w->word[1], 0.0, 100000.0, &temp) ||
        !s_number(w->word[2], 0.0, 100000.0, &slope) ||
        !s_number(w->word[3], 0.0, 4294967295.0, &stale)) {
        return false;
    }
    const ws_set_safety_limits_cmd_t cmd = {
        .limits = { .max_temp_centi_c = s_scaled(temp, 100.0),
                    .max_runaway_slope_centi_c_per_min = s_scaled(slope, 100.0),
                    .sensor_stale_timeout_ms = (uint32_t)stale },
        .actor = s_ui.actor,
    };
    s_log_start("cmd", "info", WS_CMD_SET_SAFETY_LIMITS);
    printf("F4 %.0f C, F3 %.0f C/min, F2 %u ms, by %s", temp, slope, (unsigned)stale,
           NAME_OF(k_role, cmd.actor.role));
    s_log_end();
    s_send(WS_CMD_SET_SAFETY_LIMITS, &cmd, sizeof(cmd));
    return true;
}

/** Parse "soak:180:0.33:60" (phase, target C, ramp C/s, hold s). */
static bool s_parse_segment(char *text, ws_profile_segment_t *seg)
{
    char *part[4] = { text, NULL, NULL, NULL };
    for (size_t i = 1u; i < 4u; ++i) {
        char *colon = strchr(part[i - 1u], ':');
        if (colon == NULL) {
            return false;
        }
        *colon = '\0';
        part[i] = colon + 1;
    }
    double target = 0.0;
    double ramp = 0.0;
    double hold = 0.0;
    if (!s_number(part[1], -10000.0, 10000.0, &target) || !s_number(part[2], 0.0, 655.0, &ramp) ||
        !s_number(part[3], 0.0, 65535.0, &hold)) {
        return false;
    }
    *seg = (ws_profile_segment_t){
        .target_centi_c = s_scaled(target, 100.0),
        .ramp_centi_c_per_s = (uint16_t)s_scaled(ramp, 100.0),
        .hold_s = (uint16_t)hold,
    };
    if (strcmp(part[0], "preheat") == 0) {
        seg->phase = WS_PHASE_PREHEAT;
    } else if (strcmp(part[0], "soak") == 0) {
        seg->phase = WS_PHASE_SOAK;
    } else if (strcmp(part[0], "reflow") == 0) {
        seg->phase = WS_PHASE_REFLOW;
    } else {
        return false;
    }
    return true;
}

static bool s_cmd_save(const words_t *w)
{
    ws_save_profile_cmd_t cmd = {
        .actor = s_ui.actor,
        .profile = { .id = WS_PROFILE_ID_RAM, .name = "Custom" },
    };
    if (w->count < 2u || w->count - 1u > WS_PROFILE_MAX_SEGMENTS) {
        return false;
    }
    for (size_t i = 1u; i < w->count; ++i) {
        if (!s_parse_segment(w->word[i], &cmd.profile.segments[i - 1u])) {
            return false;
        }
    }
    cmd.profile.segment_count = (uint8_t)(w->count - 1u);
    s_log_start("cmd", "info", WS_CMD_SAVE_PROFILE);
    printf("profile %u, %u segments, by %s", (unsigned)cmd.profile.id,
           (unsigned)cmd.profile.segment_count, NAME_OF(k_role, cmd.actor.role));
    s_log_end();
    s_send(WS_CMD_SAVE_PROFILE, &cmd, sizeof(cmd));
    return true;
}

static bool s_cmd_inject(const words_t *w)
{
    app_on_oven_t *b = &s_ui.bench;
    const char *what = NULL;
    if (w->count != 2u) {
        return false;
    }
    if (s_is(w, 1u, "open")) {
        b->probe_open = true;
        what = "Thermocouple wire broken.";
    } else if (s_is(w, 1u, "short")) {
        b->probe_short = true;
        what = "Thermocouple shorted to ground.";
    } else if (s_is(w, 1u, "noise")) {
        b->noise_once = true;
        what = "One reading is 65 C too high.";
    } else if (s_is(w, 1u, "spi")) {
        b->spi_error_once = true;
        what = "One SPI transfer fails.";
    } else if (s_is(w, 1u, "stale")) {
        b->sensor_dead = true;
        what = "The sensor chip stops answering.";
    } else if (s_is(w, 1u, "fallout")) {
        b->probe_fell_out = true;
        what = "The probe fell out and reads the room.";
    } else if (s_is(w, 1u, "stall")) {
        s_ui.stall_ms = STALL_MS;
        what =
            "The main loop hangs for 5 s. On the board the watchdog resets the MCU after about 1 "
            "s; here the loop comes back, so F5 can be seen.";
    } else if (s_is(w, 1u, "stuck")) {
        b->heater_stuck_on = true;
        what = "The SSR is welded: the oven heats whatever the pin says.";
    } else if (s_is(w, 1u, "runaway")) {
        s_ui.runaway = true;
        what = "The oven heats 6 C/s faster than it should.";
    } else if (s_is(w, 1u, "overtemp")) {
        s_ui.overtemp = true;
        what = "The oven is pushed past the F4 limit.";
    } else {
        return false;
    }
    s_ui.cool_to_c = 0.0f;
    s_note("warn", "SimInject", what);
    return true;
}

/** Repair everything that was injected. The faults stay until they are cleared. */
static void s_restore(void)
{
    app_on_oven_t *b = &s_ui.bench;
    b->probe_open = false;
    b->probe_short = false;
    b->sensor_dead = false;
    b->probe_fell_out = false;
    b->noise_once = false;
    b->spi_error_once = false;
    b->heater_stuck_on = false;
    s_ui.runaway = false;
    s_ui.overtemp = false;
    s_ui.stall_ms = 0u;

    /* Do not make people wait for an oven above the F4 limit. F4 looks at the reading with and
     * without the offset, so a positive offset needs a cooler oven. */
    const ws_safety_limits_t lim = ws_safety_monitor_limits(ws_app_test_safety_monitor());
    const ws_temp_centi_c_t offset = (s_ui.cal_centi_c > 0) ? s_ui.cal_centi_c : 0;
    const float limit_c = (float)(lim.max_temp_centi_c - offset) / 100.0f;
    if (b->oven.chamber_c > limit_c - 1.0f) {
        s_ui.cool_to_c = limit_c - 20.0f;
    }
    s_note("ok", "SimInject", "Sensor, heater and loop repaired. Clear or reset the faults next.");
}

static bool s_cmd_role(const words_t *w)
{
    for (uint8_t role = WS_ROLE_GUEST; role <= (uint8_t)WS_ROLE_ADMIN; ++role) {
        static const char *const k_word[] = { "guest", "operator", "admin" };
        if (w->count == 2u && s_is(w, 1u, k_word[role])) {
            s_ui.actor = (ws_actor_t){ .role = role, .account_id = role };
            s_print_frame(false);
            return true;
        }
    }
    return false;
}

static bool s_execute(const words_t *w)
{
    double ms = 0.0;
    if (s_is(w, 0u, "step")) {
        if (w->count != 2u || !s_number(w->word[1], 1.0, (double)MAX_STEP_MS, &ms)) {
            return false;
        }
        s_step((uint32_t)ms);
        return true;
    }
    if (s_is(w, 0u, "start") || s_is(w, 0u, "select")) {
        return s_cmd_start_or_select(w);
    }
    if (s_is(w, 0u, "override")) {
        return s_cmd_override(w);
    }
    if (s_is(w, 0u, "clear_fault") || s_is(w, 0u, "reset_fault")) {
        return s_cmd_fault(w);
    }
    if (s_is(w, 0u, "pid")) {
        return s_cmd_pid(w);
    }
    if (s_is(w, 0u, "cal")) {
        return s_cmd_cal(w);
    }
    if (s_is(w, 0u, "limits")) {
        return s_cmd_limits(w);
    }
    if (s_is(w, 0u, "save")) {
        return s_cmd_save(w);
    }
    if (s_is(w, 0u, "inject")) {
        return s_cmd_inject(w);
    }
    if (s_is(w, 0u, "role")) {
        return s_cmd_role(w);
    }
    if (w->count != 1u) {
        return false;
    }
    if (s_is(w, 0u, "abort")) {
        const ws_abort_run_cmd_t cmd = { .actor = s_ui.actor };
        s_log_start("cmd", "info", WS_CMD_ABORT_RUN);
        printf("by %s", NAME_OF(k_role, cmd.actor.role));
        s_log_end();
        s_send(WS_CMD_ABORT_RUN, &cmd, sizeof(cmd));
        return true;
    }
    if (s_is(w, 0u, "button")) {
        s_ui.button_turns = 2u;
        s_note("warn", "Button", "B1 pressed for 0.2 s.");
        return true;
    }
    if (s_is(w, 0u, "restore")) {
        s_restore();
        return true;
    }
    return false;
}

static void s_split(char *line, words_t *w)
{
    w->count = 0u;
    char *p = line;
    while (*p != '\0' && w->count < MAX_WORDS) {
        while (*p == ' ' || *p == '\n' || *p == '\r') {
            *p = '\0';
            p += 1;
        }
        if (*p == '\0') {
            break;
        }
        w->word[w->count] = p;
        w->count += 1u;
        while (*p != '\0' && *p != ' ' && *p != '\n' && *p != '\r') {
            p += 1;
        }
    }
}

static bool s_boot(void)
{
    app_on_oven_reset(&s_ui.bench);
    s_ui.actor = (ws_actor_t){ .role = WS_ROLE_OPERATOR, .account_id = 1u };
    s_ui.outcome = "IDLE";
    s_ui.check_mask = UINT16_MAX;
    ws_app_test_keep_running(true);
    if (WS_FAILED(ws_app_start())) {
        return false;
    }
    /* No filter: whatever the firmware announces is shown. Every event fits 32 bytes. */
    const ws_queue_cfg_t obs = {
        .depth = 64u,
        .payload_size = 32u,
        .overflow = WS_OVERFLOW_DROP_OLDEST,
        .storage = &s_obs_storage,
    };
    return WS_OK(ws_bus_subscribe(ws_app_test_bus(), &obs, &s_obs));
}

int main(void)
{
    if (!s_boot()) {
        s_note("err", "Boot", "The application did not start.");
        return 1;
    }
    s_print_boot();
    s_step(WS_CFG_TEMP_SAMPLE_PERIOD_MS);
    puts("{\"type\":\"done\"}");
    (void)fflush(stdout);

    static char s_line[512];
    while (fgets(s_line, (int)sizeof(s_line), stdin) != NULL) {
        words_t w = { 0 };
        s_split(s_line, &w);
        if (w.count > 0u && !s_execute(&w)) {
            s_note("warn", "Input", "Unknown command, or a value that is missing or not a number.");
        }
        puts("{\"type\":\"done\"}");
        (void)fflush(stdout);
    }
    (void)ws_app_stop();
    return 0;
}
