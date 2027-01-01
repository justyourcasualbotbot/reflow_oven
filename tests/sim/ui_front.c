/**
 * @file ui_front.c
 * @brief Shared front end of the simulator and the real board's tool. See ui_front.h. Host only.
 */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <isystem.h>

#include "ui_front.h"

static uint32_t (*s_clock_ms)(void);
static bool s_plain;

static const ui_fault_t k_fault[] = {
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
static const char *const k_link_err[] = {
    [WS_HOST_LINK_OK] = "OK",
    [WS_HOST_LINK_BAD_CONFIG] = "BAD_CONFIG",
    [WS_HOST_LINK_NOT_RUNNING] = "NOT_RUNNING",
    [WS_HOST_LINK_FRAME_MALFORMED] = "FRAME_MALFORMED",
    [WS_HOST_LINK_CRC_MISMATCH] = "CRC_MISMATCH",
    [WS_HOST_LINK_TX_TIMEOUT] = "TX_TIMEOUT",
    [WS_HOST_LINK_LINK_LOST] = "LINK_LOST",
    [WS_HOST_LINK_UNKNOWN_COMMAND] = "UNKNOWN_COMMAND",
    [WS_HOST_LINK_BUSY] = "BUSY",
    [WS_HOST_LINK_BAD_ACTOR] = "BAD_ACTOR",
    [WS_HOST_LINK_STALE_COMMAND] = "STALE_COMMAND",
};

#define NAME_OF(table, index) s_name((table), sizeof(table) / sizeof((table)[0]), (index))

static const char *s_name(const char *const *table, size_t count, size_t index)
{
    return (index < count && table[index] != NULL) ? table[index] : "UNKNOWN";
}

static double s_c(ws_temp_centi_c_t centi)
{
    return (double)centi / 100.0;
}

static const char *s_bool(bool b)
{
    return b ? "true" : "false";
}

void ui_init(uint32_t (*clock_ms)(void), bool plain_text)
{
    s_clock_ms = clock_ms;
    s_plain = plain_text;
}

const ui_fault_t *ui_fault(ws_fault_code_t code)
{
    return &k_fault[((unsigned)code <= (unsigned)WS_FAULT_LAST) ? (unsigned)code : 0u];
}

const char *ui_phase_name(uint8_t phase)
{
    return NAME_OF(k_phase, phase);
}

const char *ui_validity_name(uint8_t validity)
{
    return (validity == WS_PROTO_NO_SAMPLE) ? "NO SAMPLE" : NAME_OF(k_validity, validity);
}

/* ---------------------------------------------------------------------------
 * Log lines.
 * --------------------------------------------------------------------------- */

/** The text may hold anything a board sends, so make it safe inside a JSON string. */
static void s_print_escaped(const char *text)
{
    for (const char *p = text; *p != '\0'; ++p) {
        if (*p == '"' || *p == '\\') {
            (void)putchar('\\');
        }
        (void)putchar((*p >= ' ' && *p <= '~') ? *p : '?');
    }
}

void ui_log_text(uint32_t t_ms, const char *kind, const char *level, const char *name,
                 const char *text)
{
    if (s_plain) {
        if (strcmp(kind, "tick") != 0) {
            printf("%9.1f s  %-22s %s\n", (double)t_ms / 1000.0, name, text);
        }
        return;
    }
    printf(
        "{\"type\":\"log\",\"t\":%u,\"kind\":\"%s\",\"level\":\"%s\",\"name\":\"%s\",\"text\":\"",
        (unsigned)t_ms, kind, level, name);
    s_print_escaped(text);
    puts("\"}");
}

void ui_format(char *out, size_t size, const char *format, ...)
{
    va_list args;
    va_start(args, format);
    /* Bounded by size. The suggested vsnprintf_s does not exist in glibc, and the va_list is set.
     */
    (void)vsnprintf(out, size, format, args); /* NOLINT(clang-analyzer-*) */
    va_end(args);
}

uint32_t ui_now(void)
{
    return s_clock_ms();
}

void ui_print_profile(const ws_profile_t *p)
{
    printf("{\"id\":%u,\"name\":\"", (unsigned)p->id);
    s_print_escaped(p->name);
    printf("\",\"segments\":[");
    for (uint8_t i = 0u; i < p->segment_count && i < WS_PROFILE_MAX_SEGMENTS; ++i) {
        const ws_profile_segment_t *seg = &p->segments[i];
        printf("%s{\"phase\":\"%s\",\"target\":%.2f,\"ramp\":%.2f,\"hold\":%u}",
               (i > 0u) ? "," : "", NAME_OF(k_phase, seg->phase), s_c(seg->target_centi_c),
               (double)seg->ramp_centi_c_per_s / 100.0, (unsigned)seg->hold_s);
    }
    printf("]}");
}

void ui_print_custom_profile(const ws_profile_t *profile)
{
    if (!s_plain) {
        printf("{\"type\":\"profile\",\"profile\":");
        ui_print_profile(profile);
        puts("}");
    }
}

/* ---------------------------------------------------------------------------
 * Events.
 * --------------------------------------------------------------------------- */

static void s_log_fault(uint32_t t_ms, uint8_t type, const ws_fault_event_t *e)
{
    const ws_fault_code_t code = (ws_fault_code_t)e->fault_code;
    const bool raised = type == WS_PROTO_FAULT_RAISED;
    char detail[48] = "";
    if (!raised) {
        ui_format(detail, sizeof(detail), " by %s", NAME_OF(k_role, e->actor.role));
    } else if (code == WS_FAULT_RUNAWAY_DETECTED) {
        ui_format(detail, sizeof(detail), " at %.0f C/min", s_c(e->detail_value));
    } else if (code == WS_FAULT_SENSOR_STALE || code == WS_FAULT_OUTPUT_TIMEOUT) {
        ui_format(detail, sizeof(detail), " after %d ms", (int)e->detail_value);
    } else if (code == WS_FAULT_OVERTEMP) {
        ui_format(detail, sizeof(detail), " at %.1f C", s_c(e->detail_value));
    }
    ui_log_at(t_ms, "event", raised ? "err" : "ok", ws_proto_type_name(type), "%s %s (code %u)%s%s",
              ui_fault(code)->label, ws_fault_code_str(code), (unsigned)code, detail,
              (e->requires_reset != 0u) ? ", latched: needs ResetFault" : "");
}

static bool s_log_run(uint32_t t_ms, uint8_t type, const ws_proto_message_t *m, ui_result_t *result)
{
    const char *name = ws_proto_type_name(type);
    if (type == WS_PROTO_RUN_STARTED) {
        const ws_run_started_msg_t *e = &m->run_started;
        ui_log_at(t_ms, "event", "ok", name,
                  "profile %u, %u heating segments, tuning %u, from %.1f C, by %s",
                  (unsigned)e->profile_id, (unsigned)e->segment_count, (unsigned)e->tuning,
                  s_c(e->start_centi_c), NAME_OF(k_role, e->actor.role));
    } else if (type == WS_PROTO_PHASE_CHANGED) {
        const ws_phase_changed_msg_t *e = &m->phase_changed;
        char segment[24] = "";
        if (e->phase != (uint8_t)WS_PHASE_COOL) {
            ui_format(segment, sizeof(segment), "segment %u, ", (unsigned)e->segment_index + 1u);
        }
        ui_log_at(t_ms, "event", "info", name, "%s%s, target %.1f C", segment,
                  NAME_OF(k_phase, e->phase), s_c(e->target_centi_c));
    } else if (type == WS_PROTO_RUN_COMPLETED) {
        const ws_run_completed_msg_t *e = &m->run_completed;
        *result = (ui_result_t){ "COMPLETED", e->duration_ms, e->peak_centi_c };
        ui_log_at(t_ms, "event", "ok", name, "peak %.1f C after %u s", s_c(e->peak_centi_c),
                  (unsigned)(e->duration_ms / 1000u));
    } else if (type == WS_PROTO_RUN_ABORTED) {
        const ws_run_aborted_msg_t *e = &m->run_aborted;
        char fault[32] = "";
        if (e->fault_code != 0u) {
            ui_format(fault, sizeof(fault), " (%s)",
                      ws_fault_code_str((ws_fault_code_t)e->fault_code));
        }
        result->outcome = "ABORTED";
        result->run_ms = e->duration_ms;
        ui_log_at(t_ms, "event", "err", name, "%s%s at %.1f C after %u s, by %s",
                  NAME_OF(k_abort, e->reason), fault, s_c(e->temp_centi_c),
                  (unsigned)(e->duration_ms / 1000u), NAME_OF(k_role, e->actor.role));
    } else if (type == WS_PROTO_SETPOINT_OVERRIDDEN) {
        const ws_setpoint_overridden_msg_t *e = &m->setpoint_overridden;
        ui_log_at(t_ms, "event", "warn", name, "segment %u, %s %.1f C, by %s",
                  (unsigned)e->segment_index + 1u, (e->active != 0u) ? "target now" : "back to",
                  s_c(e->target_centi_c), NAME_OF(k_role, e->actor.role));
    } else {
        return false;
    }
    return true;
}

static bool s_log_settings(uint32_t t_ms, uint8_t type, const ws_proto_message_t *m)
{
    const char *name = ws_proto_type_name(type);
    if (type == WS_PROTO_CONTROL_SETTINGS_CHANGED) {
        const ws_control_settings_changed_msg_t *e = &m->control_settings_changed;
        ui_log_at(t_ms, "event", "ok", name, "Kp %u, Ki %u, Kd %u, window %u ms, by %s",
                  (unsigned)e->gains.kp_milli, (unsigned)e->gains.ki_milli,
                  (unsigned)e->gains.kd_milli, (unsigned)e->window_ms,
                  NAME_OF(k_role, e->actor.role));
    } else if (type == WS_PROTO_SAFETY_LIMITS_CHANGED) {
        const ws_safety_limits_changed_msg_t *e = &m->safety_limits_changed;
        ui_log_at(t_ms, "event", "ok", name, "F4 %.0f C, F3 %.0f C/min, F2 %u ms, by %s",
                  s_c(e->limits.max_temp_centi_c), s_c(e->limits.max_runaway_slope_centi_c_per_min),
                  (unsigned)e->limits.sensor_stale_timeout_ms, NAME_OF(k_role, e->actor.role));
    } else if (type == WS_PROTO_TEMP_CAL_CHANGED) {
        const ws_temp_cal_changed_msg_t *e = &m->temp_cal_changed;
        ui_log_at(t_ms, "event", "ok", name, "offset %+.2f C, by %s", s_c(e->cal_offset_centi_c),
                  NAME_OF(k_role, e->actor.role));
    } else if (type == WS_PROTO_PROFILE_SAVED || type == WS_PROTO_PROFILE_SELECTED) {
        ui_log_at(t_ms, "event", "ok", name, "profile %u, by %s",
                  (unsigned)m->profile_event.profile_id,
                  NAME_OF(k_role, m->profile_event.actor.role));
    } else {
        return false;
    }
    return true;
}

static void s_log_rejection(uint32_t t_ms, const char *source, const ws_command_rejected_msg_t *e)
{
    const char *why = NAME_OF(k_oven_err, e->error);
    if (strcmp(source, "temp_sampling") == 0) {
        why = NAME_OF(k_temp_err, e->error);
    } else if (strcmp(source, "safety_monitor") == 0) {
        why = NAME_OF(k_safety_err, e->error);
    } else if (strcmp(source, "host_link") == 0) {
        why = NAME_OF(k_link_err, e->error);
    }
    ui_log_at(t_ms, "event", "warn", WS_EVT_COMMAND_REJECTED, "%s: %s, from %s", e->command, why,
              source);
}

static void s_log_link(uint32_t t_ms, const ws_link_status_msg_t *e)
{
    static const char *const k_state[] = { "DOWN", "UP", "LOST" };
    char silent[48] = "";
    if (e->silent_ms > 0u) {
        ui_format(silent, sizeof(silent), " after %.1f s of silence",
                  (double)e->silent_ms / 1000.0);
    }
    ui_log_at(t_ms, "event",
              (e->state == (uint8_t)WS_LINK_UP)     ? "ok"
              : (e->state == (uint8_t)WS_LINK_LOST) ? "warn"
                                                    : "info",
              WS_EVT_LINK_STATUS_CHANGED, "%s%s", NAME_OF(k_state, e->state), silent);
}

bool ui_log_event(uint32_t t_ms, uint8_t type, const char *source, const ws_proto_message_t *m,
                  ui_result_t *result)
{
    if (type == WS_PROTO_FAULT_RAISED || type == WS_PROTO_FAULT_CLEARED) {
        s_log_fault(t_ms, type, &m->fault_event);
    } else if (type == WS_PROTO_COMMAND_REJECTED) {
        s_log_rejection(t_ms, source, &m->command_rejected);
    } else if (type == WS_PROTO_HEALTH_CHANGED) {
        ui_log_at(t_ms, "event",
                  (m->health_changed.state == (uint8_t)WS_HEALTH_HEALTHY) ? "ok" : "warn",
                  WS_EVT_HEALTH_CHANGED, "%s is %s", m->health_changed.system_name,
                  NAME_OF(k_health, m->health_changed.state));
    } else if (type == WS_PROTO_LINK_STATUS_CHANGED) {
        s_log_link(t_ms, &m->link_status);
    } else {
        return s_log_run(t_ms, type, m, result) || s_log_settings(t_ms, type, m);
    }
    return true;
}

void ui_log_faults_left(uint16_t before, uint16_t left, uint16_t latched)
{
    if (before == 0u) {
        ui_log("sim", "info", "Faults", "There was no fault to clear.");
    } else if (left == 0u) {
        return;
    } else if ((left & (uint16_t)~latched) == 0u && left == before) {
        ui_log("sim", "warn", "Faults", "Still latched. This fault needs ResetFault.");
    } else {
        ui_log("sim", "warn", "Faults",
               "Not all faults cleared. Remove the cause, then try again.");
    }
}

/* ---------------------------------------------------------------------------
 * Live values.
 * --------------------------------------------------------------------------- */

#define SLOPE_SIZE (sizeof(((ui_slope_t *)NULL)->temp) / sizeof(ws_temp_centi_c_t))

void ui_slope_add(ui_slope_t *slope, uint32_t t_ms, uint8_t validity, ws_temp_centi_c_t temp)
{
    if (validity != (uint8_t)WS_TEMP_VALID) {
        slope->count = 0u;
        return;
    }
    slope->temp[slope->count % SLOPE_SIZE] = temp;
    slope->t_ms[slope->count % SLOPE_SIZE] = t_ms;
    slope->count += 1u;
}

static double s_slope_c_per_s(const ui_slope_t *slope)
{
    const uint32_t span = (slope->count < SLOPE_SIZE) ? slope->count : (uint32_t)SLOPE_SIZE;
    if (span < 2u) {
        return 0.0;
    }
    const size_t newest = (slope->count - 1u) % SLOPE_SIZE;
    const size_t oldest = (slope->count - span) % SLOPE_SIZE;
    const uint32_t ms = slope->t_ms[newest] - slope->t_ms[oldest];
    return (ms == 0u) ? 0.0 : s_c(slope->temp[newest] - slope->temp[oldest]) * 1000.0 / (double)ms;
}

static void s_print_plain_frame(const ui_frame_t *f, const char *state)
{
    const ws_proto_telemetry_t *t = f->telemetry;
    printf("%9.1f s  %7.2f C %-9s %-9s SSR %-3s duty %5.1f %%  faults 0x%04X",
           (double)f->t_ms / 1000.0, s_c(t->temp_centi_c), ui_validity_name(t->validity), state,
           ((t->flags & WS_PROTO_TLM_SSR_ON) != 0u) ? "ON" : "OFF", (double)t->duty_permille / 10.0,
           (unsigned)t->fault_mask);
    if ((t->flags & WS_PROTO_TLM_RUN_ACTIVE) != 0u) {
        printf("  set %.1f C", s_c(t->setpoint_centi_c));
    }
    puts("");
}

void ui_print_frame(const ui_frame_t *f)
{
    const ws_proto_telemetry_t *t = f->telemetry;
    const ws_proto_settings_t *set = f->settings;
    const bool run = (t->flags & WS_PROTO_TLM_RUN_ACTIVE) != 0u;
    if (run) {
        f->result->run_ms = t->run_ms;
        f->result->peak_centi_c = t->peak_centi_c;
    }
    const char *state = run ? NAME_OF(k_phase, t->phase) : f->result->outcome;
    if (s_plain) {
        if (f->point) {
            s_print_plain_frame(f, state);
        }
        return;
    }
    printf("{\"type\":\"frame\",\"t\":%u,\"pt\":%s,\"temp\":%.2f,\"raw\":%.2f,\"cjc\":%.2f,"
           "\"validity\":\"%s\",\"slope\":%.3f",
           (unsigned)f->t_ms, s_bool(f->point), s_c(t->temp_centi_c), s_c(t->raw_centi_c),
           s_c(t->internal_centi_c), ui_validity_name(t->validity), s_slope_c_per_s(f->slope));
    printf(",\"ssr\":%s,\"ssr_on_ms\":%u,\"duty\":%.1f,\"window\":%u",
           s_bool((t->flags & WS_PROTO_TLM_SSR_ON) != 0u), (unsigned)f->ssr_on_ms,
           (double)t->duty_permille / 10.0, (unsigned)set->window_ms);
    printf(",\"run\":%s,\"heating\":%s,\"state\":\"%s\",\"tuning\":%s", s_bool(run),
           s_bool((t->flags & WS_PROTO_TLM_WANTS_HEAT) != 0u), state,
           s_bool((t->flags & WS_PROTO_TLM_TUNING) != 0u));
    printf(",\"profile\":%u,\"selected\":%u,\"segment\":%u,\"run_ms\":%u,\"peak\":%.2f",
           (unsigned)t->profile_id, (unsigned)t->selected_id, (unsigned)t->segment_index,
           (unsigned)f->result->run_ms, s_c(f->result->peak_centi_c));
    if (run) {
        printf(",\"set\":%.2f,\"target\":%.2f", s_c(t->setpoint_centi_c), s_c(t->target_centi_c));
    }
    printf(",\"overridden\":%s,\"mask\":%u,\"latched\":%u",
           s_bool((t->flags & WS_PROTO_TLM_OVERRIDDEN) != 0u), (unsigned)t->fault_mask,
           (unsigned)t->latched_mask);
    printf(",\"gains\":[%u,%u,%u],\"cal\":%.2f,\"limits\":[%.2f,%.2f,%u]",
           (unsigned)set->gains.kp_milli, (unsigned)set->gains.ki_milli,
           (unsigned)set->gains.kd_milli, s_c(set->cal_offset_centi_c),
           s_c(set->limits.max_temp_centi_c), s_c(set->limits.max_runaway_slope_centi_c_per_min),
           (unsigned)set->limits.sensor_stale_timeout_ms);
    printf(",\"max_target\":%.2f,\"max_ramp\":%.2f,\"usable\":[%s,%s,%s]",
           s_c(set->max_target_centi_c), (double)set->max_ramp_centi_c_per_s / 100.0,
           s_bool((set->usable_profiles & (1u << WS_PROFILE_ID_SAC305)) != 0u),
           s_bool((set->usable_profiles & (1u << WS_PROFILE_ID_SN63PB37)) != 0u),
           s_bool((set->usable_profiles & (1u << WS_PROFILE_ID_RAM)) != 0u));
    printf(
        ",\"health\":{\"temp_sampling\":\"%s\",\"oven_control\":\"%s\",\"safety_monitor\":\"%s\","
        "\"host_link\":\"%s\"}",
        NAME_OF(k_health, t->temp_health), NAME_OF(k_health, t->oven_health),
        NAME_OF(k_health, t->safety_health), f->link_health);
    if (f->print_more != NULL) {
        f->print_more();
    }
    printf(",\"role\":\"%s\"}\n", NAME_OF(k_role, f->actor.role));
}

/* ---------------------------------------------------------------------------
 * Commands.
 * --------------------------------------------------------------------------- */

void ui_split(char *line, ui_words_t *w)
{
    w->count = 0u;
    char *p = line;
    while (*p != '\0' && w->count < UI_MAX_WORDS) {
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

bool ui_is(const ui_words_t *w, size_t index, const char *text)
{
    return index < w->count && strcmp(w->word[index], text) == 0;
}

bool ui_number(const char *text, double min, double max, double *out)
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

static uint8_t s_profile_id(const ui_words_t *w, size_t index)
{
    if (ui_is(w, index, "sac305") || ui_is(w, index, "1")) {
        return WS_PROFILE_ID_SAC305;
    }
    if (ui_is(w, index, "sn63") || ui_is(w, index, "sn63pb37") || ui_is(w, index, "2")) {
        return WS_PROFILE_ID_SN63PB37;
    }
    if (ui_is(w, index, "ram") || ui_is(w, index, "3")) {
        return WS_PROFILE_ID_RAM;
    }
    return WS_PROFILE_ID_NONE;
}

static bool s_start_or_select(const ui_words_t *w, ws_actor_t actor, ui_command_t *out)
{
    const bool start = ui_is(w, 0u, "start");
    const bool tuning = start && ui_is(w, 2u, "tuning");
    const ws_profile_cmd_t cmd = {
        .profile_id = s_profile_id(w, 1u),
        .tuning = tuning ? 1u : 0u,
        .actor = actor,
    };
    if (cmd.profile_id == WS_PROFILE_ID_NONE || w->count != (tuning ? 3u : 2u)) {
        return false;
    }
    out->type = start ? WS_PROTO_START_RUN : WS_PROTO_SELECT_PROFILE;
    out->message.profile_cmd = cmd;
    ui_log("cmd", "info", ws_proto_type_name(out->type), "profile %u%s, by %s",
           (unsigned)cmd.profile_id, tuning ? ", tuning run" : "", NAME_OF(k_role, actor.role));
    return true;
}

static bool s_override(const ui_words_t *w, ws_actor_t actor, ui_command_t *out)
{
    ws_override_setpoint_cmd_t cmd = { .actor = actor };
    double c = 0.0;
    if (w->count != 2u) {
        return false;
    }
    if (ui_is(w, 1u, "clear")) {
        cmd.clear = 1u;
    } else if (ui_number(w->word[1], -10000.0, 10000.0, &c)) {
        cmd.target_centi_c = s_scaled(c, 100.0);
    } else {
        return false;
    }
    out->type = WS_PROTO_OVERRIDE_SETPOINT;
    out->message.override_setpoint = cmd;
    if (cmd.clear != 0u) {
        ui_log("cmd", "info", WS_CMD_OVERRIDE_SETPOINT, "clear, by %s",
               NAME_OF(k_role, actor.role));
    } else {
        ui_log("cmd", "info", WS_CMD_OVERRIDE_SETPOINT, "%.1f C, by %s", s_c(cmd.target_centi_c),
               NAME_OF(k_role, actor.role));
    }
    return true;
}

static bool s_fault_cmd(const ui_words_t *w, ws_actor_t actor, ui_command_t *out)
{
    double code = 0.0;
    if (w->count > 2u || (w->count == 2u && !ui_number(w->word[1], 0.0, 65535.0, &code))) {
        return false;
    }
    const ws_fault_cmd_t cmd = { .fault_code = (uint16_t)code, .actor = actor };
    out->type = ui_is(w, 0u, "reset_fault") ? WS_PROTO_RESET_FAULT : WS_PROTO_CLEAR_FAULT;
    out->message.fault_cmd = cmd;
    char which[16] = "all";
    if (cmd.fault_code != 0u) {
        ui_format(which, sizeof(which), "code %u", (unsigned)cmd.fault_code);
    }
    ui_log("cmd", "info", ws_proto_type_name(out->type), "%s, by %s", which,
           NAME_OF(k_role, actor.role));
    return true;
}

static bool s_pid(const ui_words_t *w, ws_actor_t actor, ui_command_t *out)
{
    double v[4] = { 0.0 };
    if (w->count != 5u) {
        return false;
    }
    for (size_t i = 0u; i < 4u; ++i) {
        if (!ui_number(w->word[i + 1u], 0.0, (i == 3u) ? 65535.0 : 4294967295.0, &v[i])) {
            return false;
        }
    }
    const ws_set_control_settings_cmd_t cmd = {
        .gains = { .kp_milli = (uint32_t)v[0],
                   .ki_milli = (uint32_t)v[1],
                   .kd_milli = (uint32_t)v[2] },
        .window_ms = (uint16_t)v[3],
        .actor = actor,
    };
    out->type = WS_PROTO_SET_CONTROL_SETTINGS;
    out->message.set_control_settings = cmd;
    ui_log("cmd", "info", WS_CMD_SET_CONTROL_SETTINGS, "Kp %u, Ki %u, Kd %u, window %u ms, by %s",
           (unsigned)cmd.gains.kp_milli, (unsigned)cmd.gains.ki_milli, (unsigned)cmd.gains.kd_milli,
           (unsigned)cmd.window_ms, NAME_OF(k_role, actor.role));
    return true;
}

static bool s_cal(const ui_words_t *w, ws_actor_t actor, ui_command_t *out)
{
    double c = 0.0;
    if (w->count != 2u || !ui_number(w->word[1], -10000.0, 10000.0, &c)) {
        return false;
    }
    out->type = WS_PROTO_SET_TEMP_CAL;
    out->message.set_temp_cal = (ws_set_temp_cal_cmd_t){
        .cal_offset_centi_c = s_scaled(c, 100.0),
        .actor = actor,
    };
    ui_log("cmd", "info", WS_CMD_SET_TEMP_CAL, "%+.2f C, by %s", c, NAME_OF(k_role, actor.role));
    return true;
}

static bool s_limits(const ui_words_t *w, ws_actor_t actor, ui_command_t *out)
{
    double temp = 0.0;
    double slope = 0.0;
    double stale = 0.0;
    if (w->count != 4u || !ui_number(w->word[1], 0.0, 100000.0, &temp) ||
        !ui_number(w->word[2], 0.0, 100000.0, &slope) ||
        !ui_number(w->word[3], 0.0, 4294967295.0, &stale)) {
        return false;
    }
    out->type = WS_PROTO_SET_SAFETY_LIMITS;
    out->message.set_safety_limits = (ws_set_safety_limits_cmd_t){
        .limits = { .max_temp_centi_c = s_scaled(temp, 100.0),
                    .max_runaway_slope_centi_c_per_min = s_scaled(slope, 100.0),
                    .sensor_stale_timeout_ms = (uint32_t)stale },
        .actor = actor,
    };
    ui_log("cmd", "info", WS_CMD_SET_SAFETY_LIMITS, "F4 %.0f C, F3 %.0f C/min, F2 %u ms, by %s",
           temp, slope, (unsigned)stale, NAME_OF(k_role, actor.role));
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
    if (!ui_number(part[1], -10000.0, 10000.0, &target) || !ui_number(part[2], 0.0, 655.0, &ramp) ||
        !ui_number(part[3], 0.0, 65535.0, &hold)) {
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

static bool s_save(const ui_words_t *w, ws_actor_t actor, ui_command_t *out)
{
    ws_save_profile_cmd_t cmd = {
        .actor = actor,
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
    out->type = WS_PROTO_SAVE_PROFILE;
    out->message.save_profile = cmd;
    ui_log("cmd", "info", WS_CMD_SAVE_PROFILE, "profile %u, %u segments, by %s",
           (unsigned)cmd.profile.id, (unsigned)cmd.profile.segment_count,
           NAME_OF(k_role, actor.role));
    return true;
}

bool ui_parse_command(const ui_words_t *w, ws_actor_t actor, ui_command_t *out)
{
    *out = (ui_command_t){ .type = WS_PROTO_NONE };
    if (ui_is(w, 0u, "start") || ui_is(w, 0u, "select")) {
        return s_start_or_select(w, actor, out);
    }
    if (ui_is(w, 0u, "override")) {
        return s_override(w, actor, out);
    }
    if (ui_is(w, 0u, "clear_fault") || ui_is(w, 0u, "reset_fault")) {
        return s_fault_cmd(w, actor, out);
    }
    if (ui_is(w, 0u, "pid")) {
        return s_pid(w, actor, out);
    }
    if (ui_is(w, 0u, "cal")) {
        return s_cal(w, actor, out);
    }
    if (ui_is(w, 0u, "limits")) {
        return s_limits(w, actor, out);
    }
    if (ui_is(w, 0u, "save")) {
        return s_save(w, actor, out);
    }
    if (ui_is(w, 0u, "abort") && w->count == 1u) {
        out->type = WS_PROTO_ABORT_RUN;
        out->message.abort_run.actor = actor;
        ui_log("cmd", "info", WS_CMD_ABORT_RUN, "by %s", NAME_OF(k_role, actor.role));
        return true;
    }
    return false;
}

bool ui_parse_role(const ui_words_t *w, ws_actor_t *actor)
{
    static const char *const k_word[] = { "guest", "operator", "admin" };
    for (uint8_t role = WS_ROLE_GUEST; role <= (uint8_t)WS_ROLE_ADMIN; ++role) {
        if (w->count == 2u && ui_is(w, 0u, "role") && ui_is(w, 1u, k_word[role])) {
            *actor = (ws_actor_t){ .role = role, .account_id = role };
            return true;
        }
    }
    return false;
}
