/**
 * @file safety_monitor.c
 * @brief Independent safety watchdog system implementation (P2.S3.T1 / P2.S3.T2).
 *
 * Physically HAL-free. Subscribes to TemperatureSampled and HeaterWindowUpdated,
 * registers single-handler ClearFault / ResetFault / SetSafetyLimits commands on its
 * 8 x 32 B DropOldest inbound queue, enforces F1-F5, F15 and F16, and forces heater
 * output OFF via its injected actuator callback.
 */
#include <limits.h>
#include <stddef.h>
#include <string.h>

#include <reflow_queue.h>
#include <safety_monitor.h>

/** Faults that only ResetFault may clear (F3, F15, F16). */
#define WS_SAFETY_LATCHING_FAULTS                                                                  \
    ((1u << (unsigned)WS_FAULT_RUNAWAY_DETECTED) | (1u << (unsigned)WS_FAULT_NO_TEMP_RISE) |       \
     (1u << (unsigned)WS_FAULT_UNCOMMANDED_HEAT))

static const char *const k_system_name = "safety_monitor";
static const char *const k_system_version = "0.1.0";

static const char *const k_subscribed_events[] = {
    WS_EVT_TEMPERATURE_SAMPLED,
    WS_EVT_HEATER_WINDOW_UPDATED,
};

static const char *const k_commands[] = {
    WS_CMD_CLEAR_FAULT,
    WS_CMD_RESET_FAULT,
    WS_CMD_SET_SAFETY_LIMITS,
};

static ws_time_ms_t s_now_ms(const ws_safety_monitor_t *sys)
{
    return (ws_time_ms_t)(sys->cfg.now_us() / UINT64_C(1000));
}

/**
 * Milliseconds from @p then to @p now. Publishers may stamp a message after this step read the
 * clock, so a slightly newer time counts as "just now" instead of wrapping to 49 days.
 */
static uint32_t s_elapsed_ms(ws_time_ms_t now, ws_time_ms_t then)
{
    const uint32_t delta = (uint32_t)(now - then);
    return (delta > (uint32_t)INT32_MAX) ? 0u : delta;
}

static uint16_t s_fault_bit(ws_fault_code_t code)
{
    if (code == WS_FAULT_NONE || (unsigned)code > (unsigned)WS_FAULT_LAST) {
        return 0u;
    }
    return (uint16_t)(1u << (unsigned)code);
}

static void s_force_off(ws_safety_monitor_t *sys)
{
    if (sys->cfg.force_output_off != NULL) {
        sys->cfg.force_output_off(sys->cfg.force_output_off_ctx);
        sys->force_off_count += 1u;
    }
    sys->output_held = true;
}

static void s_release_output(ws_safety_monitor_t *sys)
{
    if (sys->cfg.release_output != NULL) {
        sys->cfg.release_output(sys->cfg.release_output_ctx);
    }
    sys->output_held = false;
}

static void s_restart_idle_check(ws_safety_monitor_t *sys, ws_time_ms_t now_ms)
{
    sys->heater_off_since_ms = now_ms;
    sys->idle_grace_over = false;
    sys->idle_anchor_count = 0u;
}

static void s_set_heater_off(ws_safety_monitor_t *sys, ws_time_ms_t now_ms)
{
    if (sys->heater_commanded_on) {
        s_restart_idle_check(sys, now_ms);
    }
    sys->heater_commanded_on = false;
    sys->heater_duty_percent = 0u;
    sys->slope_base_valid = false;
}

static void s_update_health(ws_safety_monitor_t *sys, ws_health_t state, const char *detail,
                            ws_time_ms_t now_ms)
{
    const bool changed = (sys->health.state != state);
    sys->health.state = state;
    sys->health.detail = detail;
    if (changed && sys->initialized && sys->cfg.bus != NULL) {
        const ws_health_changed_msg_t payload = {
            .system_name = k_system_name,
            .state = (uint8_t)state,
            .reserved = { 0u, 0u, 0u },
            .event_time_ms = now_ms,
        };
        const ws_msg_header_t hdr = {
            .type = WS_EVT_HEALTH_CHANGED,
            .source = k_system_name,
            .timestamp_us = 0u,
            .correlation_id = 0u,
            .expects_response = false,
        };
        (void)ws_bus_publish(sys->cfg.bus, &hdr, &payload, (uint16_t)sizeof(payload));
    }
}

static void s_raise_fault(ws_safety_monitor_t *sys, ws_fault_code_t code, bool requires_reset,
                          int32_t detail_value, ws_time_ms_t now_ms)
{
    const uint16_t bit = s_fault_bit(code);
    if (bit == 0u) {
        return;
    }

    /* Always enforce hardware-safe output OFF and clear heating state on every trip. */
    s_set_heater_off(sys, now_ms);
    s_force_off(sys);

    if ((sys->active_fault_mask & bit) != 0u) {
        return;
    }

    sys->active_fault_mask |= bit;
    if (requires_reset) {
        sys->reset_required_mask |= bit;
    }
    sys->trip_count += 1u;

    const ws_fault_event_t ev = {
        .fault_code = (uint16_t)code,
        .severity = (uint8_t)WS_SEVERITY_FATAL,
        .requires_reset = requires_reset ? 1u : 0u,
        .actor = { .role = (uint8_t)WS_ROLE_SYSTEM, .account_id = 0u },
        .reserved = 0u,
        .detail_value = detail_value,
        .event_time_ms = now_ms,
    };
    const ws_msg_header_t hdr = {
        .type = WS_EVT_FAULT_RAISED,
        .source = k_system_name,
        .timestamp_us = 0u,
        .correlation_id = 0u,
        .expects_response = false,
    };
    (void)ws_bus_publish(sys->cfg.bus, &hdr, &ev, (uint16_t)sizeof(ev));
    s_update_health(sys, WS_HEALTH_DEGRADED, ws_fault_code_str(code), now_ms);
}

static bool s_can_clear_fault(const ws_safety_monitor_t *sys, ws_fault_code_t code, bool is_reset,
                              ws_time_ms_t now_ms)
{
    const uint16_t bit = s_fault_bit(code);
    if (bit == 0u || (sys->active_fault_mask & bit) == 0u) {
        return false;
    }

    /* F3: Latched faults require explicit ResetFault (ClearFault is refused). */
    if (!is_reset && (sys->reset_required_mask & bit) != 0u) {
        return false;
    }

    switch (code) {
    case WS_FAULT_SENSOR_OPEN:
    case WS_FAULT_SENSOR_SHORT:
    case WS_FAULT_SENSOR_NOISE:
    case WS_FAULT_SPI_COMM:
        /* F1: Clear only after a fresh valid sample has arrived. */
        return sys->sensor_currently_valid &&
               (s_elapsed_ms(now_ms, sys->last_valid_sample_ms) < sys->cfg.sensor_stale_timeout_ms);

    case WS_FAULT_SENSOR_STALE:
        /* F2: Clear only after a fresh non-stale valid sample has arrived. */
        return sys->sensor_currently_valid &&
               (s_elapsed_ms(now_ms, sys->last_valid_sample_ms) < sys->cfg.sensor_stale_timeout_ms);

    case WS_FAULT_OVERTEMP:
        /* F4: Clear only after a FRESH valid sample confirms temp <= max threshold. */
        return sys->sensor_currently_valid && sys->has_valid_temp &&
               (s_elapsed_ms(now_ms, sys->last_valid_sample_ms) <
                sys->cfg.sensor_stale_timeout_ms) &&
               (sys->last_valid_temp_centi_c <= sys->cfg.max_temp_centi_c);

    case WS_FAULT_RUNAWAY_DETECTED:
    case WS_FAULT_NO_TEMP_RISE:
    case WS_FAULT_UNCOMMANDED_HEAT:
        /* F3, F15, F16: Clearable only via ResetFault (checked above) once heater is OFF. */
        return is_reset && !sys->heater_commanded_on;

    case WS_FAULT_OUTPUT_TIMEOUT:
        /* F5: Clearable once heater is no longer commanded ON. */
        return !sys->heater_commanded_on;

    case WS_FAULT_NONE:
    default:
        return false;
    }
}

static void s_handle_clear_or_reset(ws_safety_monitor_t *sys, const ws_msg_header_t *cmd_hdr,
                                    const ws_fault_cmd_t *cmd, bool is_reset, ws_time_ms_t now_ms)
{
    const ws_fault_code_t target = (ws_fault_code_t)cmd->fault_code;

    for (unsigned code_u = (unsigned)WS_FAULT_SENSOR_OPEN; code_u <= (unsigned)WS_FAULT_LAST;
         ++code_u) {
        const ws_fault_code_t code = (ws_fault_code_t)code_u;
        if (target != WS_FAULT_NONE && target != code) {
            continue;
        }
        if (!s_can_clear_fault(sys, code, is_reset, now_ms)) {
            continue;
        }

        const uint16_t bit = s_fault_bit(code);
        sys->active_fault_mask &= (uint16_t)(~bit);
        sys->reset_required_mask &= (uint16_t)(~bit);
        sys->clear_count += 1u;

        const ws_fault_event_t ev = {
            .fault_code = (uint16_t)code,
            .severity = (uint8_t)WS_SEVERITY_RECOVERABLE,
            .requires_reset = 0u,
            .actor = cmd->actor,
            .reserved = 0u,
            .detail_value = 0,
            .event_time_ms = now_ms,
        };
        const ws_msg_header_t hdr = {
            .type = WS_EVT_FAULT_CLEARED,
            .source = k_system_name,
            .timestamp_us = 0u,
            .correlation_id = cmd_hdr->correlation_id,
            .expects_response = false,
        };
        (void)ws_bus_publish(sys->cfg.bus, &hdr, &ev, (uint16_t)sizeof(ev));
    }

    if (sys->active_fault_mask == 0u) {
        s_update_health(sys, WS_HEALTH_HEALTHY, "all safety checks clear", now_ms);
    }
}

static void s_answer(ws_safety_monitor_t *sys, const char *type, uint32_t correlation_id,
                     const void *payload, uint16_t len)
{
    const ws_msg_header_t hdr = {
        .type = type,
        .source = k_system_name,
        .correlation_id = correlation_id,
    };
    (void)ws_bus_publish(sys->cfg.bus, &hdr, payload, len);
}

static bool s_limits_allowed(const ws_safety_monitor_t *sys, const ws_safety_limits_t *want)
{
    const ws_safety_limits_t *lo = &sys->cfg.limit_floor;
    const ws_safety_limits_t *hi = &sys->ceiling;
    return want->max_temp_centi_c > 0 && want->max_temp_centi_c >= lo->max_temp_centi_c &&
           want->max_temp_centi_c <= hi->max_temp_centi_c &&
           want->max_runaway_slope_centi_c_per_min > 0 &&
           want->max_runaway_slope_centi_c_per_min >= lo->max_runaway_slope_centi_c_per_min &&
           want->max_runaway_slope_centi_c_per_min <= hi->max_runaway_slope_centi_c_per_min &&
           want->sensor_stale_timeout_ms != 0u &&
           want->sensor_stale_timeout_ms >= lo->sensor_stale_timeout_ms &&
           want->sensor_stale_timeout_ms <= hi->sensor_stale_timeout_ms;
}

/** All three limits change together or not at all, so no half-applied set is ever in force. */
static void s_handle_set_limits(ws_safety_monitor_t *sys, const ws_msg_header_t *hdr,
                                const uint8_t *buf, uint16_t len, ws_time_ms_t now_ms)
{
    ws_set_safety_limits_cmd_t cmd = { 0 };
    ws_safety_err_t refusal = WS_SAFETY_OK;
    if (len != (uint16_t)sizeof(cmd) || !ws_copy_bytes(&cmd, sizeof(cmd), buf, sizeof(cmd))) {
        cmd.actor.role = (uint8_t)WS_ROLE_SYSTEM; /* it does not say who sent it */
        refusal = WS_SAFETY_BAD_COMMAND;
    } else if (sys->cfg.settings_locked != NULL &&
               sys->cfg.settings_locked(sys->cfg.settings_locked_ctx)) {
        refusal = WS_SAFETY_SETTINGS_LOCKED;
    } else if (!s_limits_allowed(sys, &cmd.limits)) {
        refusal = WS_SAFETY_LIMIT_OUT_OF_RANGE;
    }
    if (refusal != WS_SAFETY_OK) {
        const ws_command_rejected_msg_t msg = {
            .command = WS_CMD_SET_SAFETY_LIMITS,
            .error = (uint8_t)refusal,
            .actor = cmd.actor,
            .event_time_ms = now_ms,
        };
        s_answer(sys, WS_EVT_COMMAND_REJECTED, hdr->correlation_id, &msg, (uint16_t)sizeof(msg));
        return;
    }
    sys->cfg.max_temp_centi_c = cmd.limits.max_temp_centi_c;
    sys->cfg.max_runaway_slope_centi_c_per_min = cmd.limits.max_runaway_slope_centi_c_per_min;
    sys->cfg.sensor_stale_timeout_ms = cmd.limits.sensor_stale_timeout_ms;
    const ws_safety_limits_changed_msg_t msg = {
        .limits = cmd.limits,
        .actor = cmd.actor,
        .event_time_ms = now_ms,
    };
    s_answer(sys, WS_EVT_SAFETY_LIMITS_CHANGED, hdr->correlation_id, &msg, (uint16_t)sizeof(msg));
    /* F4 at once, instead of with the next sample. */
    if (sys->sensor_currently_valid && sys->last_valid_temp_centi_c > sys->cfg.max_temp_centi_c) {
        s_raise_fault(sys, WS_FAULT_OVERTEMP, false, sys->last_valid_temp_centi_c, now_ms);
    }
}

/** F3: temperature climbs faster than the limit while the heater is commanded ON. */
static void s_check_runaway(ws_safety_monitor_t *sys, ws_temp_centi_c_t temp,
                            ws_time_ms_t sample_ms, ws_time_ms_t now_ms)
{
    if (!sys->heater_commanded_on) {
        return;
    }
    if (sys->slope_base_valid) {
        const uint32_t dt_ms = s_elapsed_ms(sample_ms, sys->slope_base_ms);
        if (dt_ms == 0u || dt_ms < sys->cfg.runaway_window_ms) {
            return;
        }
        const int64_t delta = (int64_t)temp - (int64_t)sys->slope_base_temp_centi_c;
        const int64_t slope_per_min = (delta * INT64_C(60000)) / (int64_t)dt_ms;
        if (slope_per_min > (int64_t)sys->cfg.max_runaway_slope_centi_c_per_min) {
            const int32_t clamped =
                (slope_per_min > (int64_t)INT32_MAX) ? INT32_MAX : (int32_t)slope_per_min;
            s_raise_fault(sys, WS_FAULT_RUNAWAY_DETECTED, true, clamped, now_ms);
            return;
        }
    }
    sys->slope_base_temp_centi_c = temp;
    sys->slope_base_ms = sample_ms;
    sys->slope_base_valid = true;
}

/**
 * F15: high duty must raise the temperature. Catches a probe that fell out, which still reads a
 * valid room temperature while the control loop pushes full power.
 */
static void s_check_no_rise(ws_safety_monitor_t *sys, ws_temp_centi_c_t temp,
                            ws_time_ms_t sample_ms, ws_time_ms_t now_ms)
{
    if (sys->cfg.no_rise_window_ms == 0u || !sys->heater_commanded_on ||
        sys->heater_duty_percent < sys->cfg.no_rise_duty_percent) {
        sys->rise_base_valid = false;
        return;
    }
    if (sys->rise_base_valid) {
        const int64_t rise = (int64_t)temp - (int64_t)sys->rise_base_centi_c;
        if (rise < (int64_t)sys->cfg.no_rise_min_centi_c) {
            if (s_elapsed_ms(sample_ms, sys->rise_base_ms) >= sys->cfg.no_rise_window_ms) {
                s_raise_fault(sys, WS_FAULT_NO_TEMP_RISE, true, (int32_t)rise, now_ms);
            }
            return; /* keep the base: the rise is still owed */
        }
    }
    sys->rise_base_centi_c = temp;
    sys->rise_base_ms = sample_ms;
    sys->rise_base_valid = true;
}

/**
 * F16: the temperature must not climb while the heater is commanded OFF. Catches an SSR or driver
 * transistor that failed ON. The reading is compared with the coolest one in a sliding window, so
 * a slow climb adds up and no rise can hide across a window boundary.
 */
static void s_check_uncommanded_heat(ws_safety_monitor_t *sys, ws_temp_centi_c_t temp,
                                     ws_time_ms_t sample_ms, ws_time_ms_t now_ms)
{
    if (sys->cfg.idle_rise_window_ms == 0u || sys->heater_commanded_on) {
        sys->idle_anchor_count = 0u;
        return;
    }
    if (!sys->idle_grace_over) {
        if (s_elapsed_ms(now_ms, sys->heater_off_since_ms) < sys->cfg.idle_rise_grace_ms) {
            return;
        }
        sys->idle_grace_over = true;
    }

    ws_temp_centi_c_t coolest = temp;
    for (uint8_t i = 1u; i <= sys->idle_anchor_count; ++i) {
        const uint8_t slot = (uint8_t)((sys->idle_anchor_next + WS_SAFETY_IDLE_ANCHORS - i) %
                                       WS_SAFETY_IDLE_ANCHORS);
        if (sys->idle_anchor_centi_c[slot] < coolest) {
            coolest = sys->idle_anchor_centi_c[slot];
        }
    }
    const int64_t rise = (int64_t)temp - (int64_t)coolest;
    if (rise >= (int64_t)sys->cfg.idle_rise_max_centi_c) {
        s_raise_fault(sys, WS_FAULT_UNCOMMANDED_HEAT, true, (int32_t)rise, now_ms);
        sys->idle_anchor_count = 0u; /* after a reset, measure from here */
        return;
    }

    /* Compare first, then replace the oldest anchor. With the window split into one part fewer
     * than there are anchors, the oldest one is always at least a full window old by then. */
    const uint32_t parts = WS_SAFETY_IDLE_ANCHORS - 1u;
    const uint32_t spacing_ms = (sys->cfg.idle_rise_window_ms / parts) +
                                (((sys->cfg.idle_rise_window_ms % parts) != 0u) ? 1u : 0u);
    if (sys->idle_anchor_count == 0u || (uint32_t)(sample_ms - sys->idle_anchor_ms) >= spacing_ms) {
        sys->idle_anchor_centi_c[sys->idle_anchor_next] = temp;
        sys->idle_anchor_next = (uint8_t)((sys->idle_anchor_next + 1u) % WS_SAFETY_IDLE_ANCHORS);
        if (sys->idle_anchor_count < WS_SAFETY_IDLE_ANCHORS) {
            sys->idle_anchor_count += 1u;
        }
        sys->idle_anchor_ms = sample_ms;
    }
}

static void s_handle_temp_sample(ws_safety_monitor_t *sys, const ws_temp_sample_msg_t *msg,
                                 ws_time_ms_t now_ms)
{
    if (msg->validity != (uint8_t)WS_TEMP_VALID) {
        sys->sensor_currently_valid = false;
        sys->slope_base_valid = false;
        sys->rise_base_valid = false;
        sys->idle_anchor_count = 0u;
        switch ((ws_temp_sample_validity_t)msg->validity) {
        case WS_TEMP_FAULT_OPEN:
            s_raise_fault(sys, WS_FAULT_SENSOR_OPEN, false, (int32_t)msg->fault_flags, now_ms);
            break;
        case WS_TEMP_FAULT_SHORT:
            s_raise_fault(sys, WS_FAULT_SENSOR_SHORT, false, (int32_t)msg->fault_flags, now_ms);
            break;
        case WS_TEMP_FAULT_SPI_COMM:
            s_raise_fault(sys, WS_FAULT_SPI_COMM, false, 0, now_ms);
            break;
        case WS_TEMP_FAULT_NOISE:
        default:
            s_raise_fault(sys, WS_FAULT_SENSOR_NOISE, false, msg->temp_centi_c, now_ms);
            break;
        }
        return;
    }

    /* A user offset must never move a trip point, so limits use the hotter reading and rates use
     * the uncalibrated one (which also ignores the step when the offset is edited). */
    const ws_temp_centi_c_t raw = msg->raw_temp_centi_c;
    const ws_temp_centi_c_t hottest = (msg->temp_centi_c > raw) ? msg->temp_centi_c : raw;

    /* Reject stale queued samples so they cannot mask staleness or overwrite cool/slope state. */
    const uint32_t sample_age_ms = s_elapsed_ms(now_ms, msg->sample_time_ms);
    if (sample_age_ms >= sys->cfg.sensor_stale_timeout_ms) {
        /* Defensive fail-safe: even a delayed overtemp sample trips F4 immediately. */
        if (hottest > sys->cfg.max_temp_centi_c) {
            s_raise_fault(sys, WS_FAULT_OVERTEMP, false, hottest, now_ms);
        }
        return;
    }

    const ws_time_ms_t sample_ms = (ws_time_ms_t)(now_ms - sample_age_ms);
    sys->last_valid_sample_ms = sample_ms;
    sys->sensor_currently_valid = true;
    sys->has_valid_temp = true;
    sys->last_valid_temp_centi_c = hottest;

    /* F3 runs before F4: a surge through both limits must also latch the reset-only fault. */
    s_check_runaway(sys, raw, sample_ms, now_ms);
    if (hottest > sys->cfg.max_temp_centi_c) {
        s_raise_fault(sys, WS_FAULT_OVERTEMP, false, hottest, now_ms);
    }
    s_check_no_rise(sys, raw, sample_ms, now_ms);
    s_check_uncommanded_heat(sys, raw, sample_ms, now_ms);
}

static void s_handle_heater_window(ws_safety_monitor_t *sys, const ws_heater_window_msg_t *msg,
                                   ws_time_ms_t now_ms)
{
    if (msg->output_commanded_on != 0u) {
        if (sys->active_fault_mask != 0u) {
            /* Never allow heating while any safety fault is active. */
            s_set_heater_off(sys, now_ms);
            s_force_off(sys);
            return;
        }
        const uint32_t update_age_ms = s_elapsed_ms(now_ms, msg->update_time_ms);
        if (update_age_ms >= sys->cfg.output_timeout_ms) {
            /* F5: A delayed HeaterWindowUpdated already past output_timeout_ms trips immediately.
             */
            const int32_t detail =
                (update_age_ms > (uint32_t)INT32_MAX) ? INT32_MAX : (int32_t)update_age_ms;
            s_raise_fault(sys, WS_FAULT_OUTPUT_TIMEOUT, false, detail, now_ms);
            return;
        }
        if (!sys->heater_commanded_on) {
            sys->heater_commanded_on = true;
            sys->slope_base_valid = false;
            sys->rise_base_valid = false;
        }
        sys->heater_duty_percent = msg->duty_percent;
        sys->last_window_update_ms = (ws_time_ms_t)(now_ms - update_age_ms);
    } else {
        s_set_heater_off(sys, now_ms);
    }
}

/* ---------------------------------------------------------------------------
 * ws_isystem_t vtable implementation.
 * --------------------------------------------------------------------------- */

static bool s_cfg_valid(const ws_safety_cfg_t *cfg)
{
    if (cfg == NULL || cfg->bus == NULL || cfg->now_us == NULL || cfg->force_output_off == NULL ||
        cfg->max_temp_centi_c <= 0 || cfg->max_runaway_slope_centi_c_per_min <= 0 ||
        cfg->runaway_window_ms == 0u || cfg->sensor_stale_timeout_ms == 0u ||
        cfg->output_timeout_ms == 0u) {
        return false;
    }
    if (cfg->no_rise_window_ms != 0u &&
        (cfg->no_rise_min_centi_c <= 0 || cfg->no_rise_duty_percent == 0u ||
         cfg->no_rise_duty_percent > 100u)) {
        return false;
    }
    return (cfg->idle_rise_window_ms == 0u) ||
           (cfg->idle_rise_window_ms >= WS_SAFETY_IDLE_ANCHORS && cfg->idle_rise_max_centi_c > 0);
}

/** Report a failed initialize() with the output OFF, whatever state the system was in. */
static ws_system_error_t s_init_failed(ws_safety_monitor_t *sys, const ws_safety_cfg_t *cfg,
                                       const char *message)
{
    if (sys != NULL) {
        s_force_off(sys);
        sys->health = (ws_health_status_t){ .state = WS_HEALTH_FAILED, .detail = message };
    }
    if (cfg != NULL && cfg->force_output_off != NULL) {
        cfg->force_output_off(cfg->force_output_off_ctx); /* sys may not have adopted cfg yet */
    }
    return WS_ERR(ws_system_error_t, WS_SYSTEM_INIT_FAILED, WS_SEVERITY_FATAL, message,
                  "safety_monitor.initialize");
}

static ws_system_error_t s_sys_initialize(void *self, const void *cfg,
                                          const uint8_t *user_overrides, size_t user_overrides_len)
{
    ws_safety_monitor_t *sys = (ws_safety_monitor_t *)self;
    const ws_safety_cfg_t *new_cfg = (const ws_safety_cfg_t *)cfg;
    if (sys != NULL && sys->running) {
        return WS_ERR(ws_system_error_t, WS_SYSTEM_INVALID_STATE, WS_SEVERITY_RECOVERABLE,
                      "safety_monitor still running", "safety_monitor.initialize");
    }
    if (sys != NULL) {
        sys->initialized = false; /* start() stays refused unless everything below works */
    }
    if (user_overrides != NULL || user_overrides_len != 0u) {
        return s_init_failed(sys, new_cfg, "safety_monitor has no saved settings yet");
    }
    if (new_cfg != NULL && WS_FAILED(ws_safety_monitor_setup(sys, new_cfg))) {
        return s_init_failed(sys, new_cfg, "safety_monitor config rejected");
    }
    if (sys == NULL || !s_cfg_valid(&sys->cfg)) {
        return s_init_failed(sys, new_cfg, "safety_monitor config invalid");
    }

    sys->q_storage = (ws_queue_storage_t){
        .headers = sys->q_headers,
        .payload_lens = sys->q_lens,
        .dispatched = sys->q_dispatched,
        .payload_bytes = sys->q_payloads,
    };
    const ws_queue_cfg_t qcfg = {
        .depth = WS_SAFETY_MONITOR_QUEUE_DEPTH,
        .payload_size = WS_SAFETY_MONITOR_QUEUE_PAYLOAD,
        .overflow = WS_OVERFLOW_DROP_OLDEST,
        .filters = k_subscribed_events,
        .filter_count = (uint16_t)(sizeof(k_subscribed_events) / sizeof(k_subscribed_events[0])),
        .storage = &sys->q_storage,
    };
    if (!ws_queue_attach(sys->cfg.bus, &qcfg, &sys->inbound_queue, k_commands,
                         sizeof(k_commands) / sizeof(k_commands[0]))) {
        return s_init_failed(sys, new_cfg, "safety_monitor could not attach to the bus");
    }

    /* A latched fault survives an app restart; only ResetFault or an MCU reset clears it. */
    sys->active_fault_mask &= (uint16_t)(sys->reset_required_mask & WS_SAFETY_LATCHING_FAULTS);
    sys->reset_required_mask = sys->active_fault_mask;
    sys->trip_count = 0u;
    sys->clear_count = 0u;
    sys->force_off_count = 0u;
    sys->sensor_currently_valid = false;
    sys->has_valid_temp = false;
    sys->last_valid_temp_centi_c = 0;
    sys->last_valid_sample_ms = 0u;
    sys->heater_commanded_on = false;
    sys->last_window_update_ms = 0u;
    sys->slope_base_valid = false;
    sys->heater_duty_percent = 0u;
    sys->rise_base_valid = false;
    sys->idle_anchor_next = 0u;
    s_restart_idle_check(sys, 0u);
    sys->initialized = true;
    sys->running = false;
    sys->health = (ws_health_status_t){
        .state = WS_HEALTH_STOPPED,
        .detail = "initialized",
    };

    /* Default-off invariant: ensure SSR output is OFF on init. */
    s_force_off(sys);
    return WS_ERR_OK(ws_system_error_t);
}

static ws_system_error_t s_sys_start(void *self)
{
    ws_safety_monitor_t *sys = (ws_safety_monitor_t *)self;
    if (sys == NULL || !sys->initialized) {
        return WS_ERR(ws_system_error_t, WS_SYSTEM_INVALID_STATE, WS_SEVERITY_RECOVERABLE,
                      "safety_monitor not initialized", "safety_monitor.start");
    }
    if (sys->running) {
        return WS_ERR(ws_system_error_t, WS_SYSTEM_INVALID_STATE, WS_SEVERITY_RECOVERABLE,
                      "safety_monitor already running", "safety_monitor.start");
    }

    const ws_time_ms_t now_ms = s_now_ms(sys);
    sys->last_valid_sample_ms = now_ms;
    sys->last_window_update_ms = now_ms;
    sys->heater_commanded_on = false;
    sys->slope_base_valid = false;
    sys->heater_duty_percent = 0u;
    sys->rise_base_valid = false;
    s_restart_idle_check(sys, now_ms);
    /* Readings from before a stop say nothing about now: hold the output for a new one. */
    ws_queue_flush(&sys->inbound_queue);
    sys->sensor_currently_valid = false;
    sys->has_valid_temp = false;
    sys->running = true;
    s_update_health(sys, (sys->active_fault_mask == 0u) ? WS_HEALTH_HEALTHY : WS_HEALTH_DEGRADED,
                    (sys->active_fault_mask == 0u) ? "all safety checks clear" : "fault active",
                    now_ms);
    return WS_ERR_OK(ws_system_error_t);
}

static ws_system_error_t s_sys_stop(void *self)
{
    ws_safety_monitor_t *sys = (ws_safety_monitor_t *)self;
    if (sys == NULL || !sys->running) {
        return WS_ERR(ws_system_error_t, WS_SYSTEM_INVALID_STATE, WS_SEVERITY_RECOVERABLE,
                      "safety_monitor not running", "safety_monitor.stop");
    }
    sys->running = false;
    s_set_heater_off(sys, s_now_ms(sys));
    s_force_off(sys);
    s_update_health(sys, WS_HEALTH_STOPPED, "stopped", s_now_ms(sys));
    return WS_ERR_OK(ws_system_error_t);
}

static const char *s_sys_name(const void *self)
{
    (void)self;
    return k_system_name;
}

static const char *s_sys_version(const void *self)
{
    (void)self;
    return k_system_version;
}

static ws_health_status_t s_sys_health(const void *self)
{
    const ws_safety_monitor_t *sys = (const ws_safety_monitor_t *)self;
    if (sys == NULL) {
        const ws_health_status_t failed = { .state = WS_HEALTH_FAILED, .detail = "NULL handle" };
        return failed;
    }
    return sys->health;
}

static const ws_isystem_t k_vtable = {
    .initialize = s_sys_initialize,
    .start = s_sys_start,
    .stop = s_sys_stop,
    .name = s_sys_name,
    .version = s_sys_version,
    .health = s_sys_health,
};

/* ---------------------------------------------------------------------------
 * Public API.
 * --------------------------------------------------------------------------- */

const ws_isystem_t *ws_safety_monitor_vtable(void)
{
    return &k_vtable;
}

ws_safety_limits_t ws_safety_monitor_limits(const ws_safety_monitor_t *sys)
{
    if (sys == NULL) {
        return (ws_safety_limits_t){ 0 };
    }
    return (ws_safety_limits_t){
        .max_temp_centi_c = sys->cfg.max_temp_centi_c,
        .max_runaway_slope_centi_c_per_min = sys->cfg.max_runaway_slope_centi_c_per_min,
        .sensor_stale_timeout_ms = sys->cfg.sensor_stale_timeout_ms,
    };
}

ws_safety_error_t ws_safety_monitor_setup(ws_safety_monitor_t *sys, const ws_safety_cfg_t *cfg)
{
    if (sys == NULL || !s_cfg_valid(cfg)) {
        return WS_ERR(ws_safety_error_t, WS_SAFETY_BAD_CONFIG, WS_SEVERITY_RECOVERABLE,
                      "invalid safety_monitor setup config", "safety_monitor.setup");
    }

    if (sys->running) {
        return WS_ERR(ws_safety_error_t, WS_SAFETY_BAD_CONFIG, WS_SEVERITY_RECOVERABLE,
                      "stop safety_monitor before setup", "safety_monitor.setup");
    }
    if (sys->cfg.bus != cfg->bus && ws_queue_is_attached(sys->cfg.bus, &sys->inbound_queue)) {
        return WS_ERR(ws_safety_error_t, WS_SAFETY_BAD_CONFIG, WS_SEVERITY_RECOVERABLE,
                      "safety_monitor is attached to another bus", "safety_monitor.setup");
    }

    /* Leave the rest alone: the bus may still point at the queue, and latched faults must stay. */
    sys->vtable = &k_vtable;
    sys->cfg = *cfg;
    sys->ceiling = ws_safety_monitor_limits(sys);
    sys->initialized = false;
    sys->health = (ws_health_status_t){ .state = WS_HEALTH_STOPPED, .detail = "uninitialized" };
    return WS_ERR_OK(ws_safety_error_t);
}

ws_safety_error_t ws_safety_monitor_step(ws_safety_monitor_t *sys)
{
    if (sys == NULL || !sys->initialized || !sys->running) {
        return WS_ERR(ws_safety_error_t, WS_SAFETY_NOT_RUNNING, WS_SEVERITY_RECOVERABLE,
                      "safety_monitor not running", "safety_monitor.step");
    }

    const ws_time_ms_t now_ms = s_now_ms(sys);

    /* Drain all inbound events & commands (8 x 32 B DropOldest queue). */
    for (;;) {
        ws_msg_header_t hdr = { 0 };
        uint8_t buf[WS_SAFETY_MONITOR_QUEUE_PAYLOAD];
        uint16_t len = 0u;
        const ws_bus_error_t err =
            ws_bus_receive(&sys->inbound_queue, &hdr, buf, WS_SAFETY_MONITOR_QUEUE_PAYLOAD, &len);
        if (WS_FAILED(err)) {
            break;
        }
        if (hdr.type == NULL) {
            continue;
        }

        if (strcmp(hdr.type, WS_EVT_TEMPERATURE_SAMPLED) == 0 &&
            len == (uint16_t)sizeof(ws_temp_sample_msg_t)) {
            ws_temp_sample_msg_t msg = { 0 };
            if (ws_copy_bytes(&msg, sizeof(msg), buf, sizeof(msg))) {
                s_handle_temp_sample(sys, &msg, now_ms);
            }
        } else if (strcmp(hdr.type, WS_EVT_HEATER_WINDOW_UPDATED) == 0 &&
                   len == (uint16_t)sizeof(ws_heater_window_msg_t)) {
            ws_heater_window_msg_t msg = { 0 };
            if (ws_copy_bytes(&msg, sizeof(msg), buf, sizeof(msg))) {
                s_handle_heater_window(sys, &msg, now_ms);
            }
        } else if (strcmp(hdr.type, WS_CMD_CLEAR_FAULT) == 0 &&
                   len == (uint16_t)sizeof(ws_fault_cmd_t)) {
            ws_fault_cmd_t cmd = { 0 };
            if (ws_copy_bytes(&cmd, sizeof(cmd), buf, sizeof(cmd))) {
                s_handle_clear_or_reset(sys, &hdr, &cmd, false, now_ms);
            }
        } else if (strcmp(hdr.type, WS_CMD_RESET_FAULT) == 0 &&
                   len == (uint16_t)sizeof(ws_fault_cmd_t)) {
            ws_fault_cmd_t cmd = { 0 };
            if (ws_copy_bytes(&cmd, sizeof(cmd), buf, sizeof(cmd))) {
                s_handle_clear_or_reset(sys, &hdr, &cmd, true, now_ms);
            }
        } else if (strcmp(hdr.type, WS_CMD_SET_SAFETY_LIMITS) == 0) {
            s_handle_set_limits(sys, &hdr, buf, len, now_ms);
        }
    }

    /* F2: Sensor staleness watchdog. */
    const uint32_t stale_elapsed = s_elapsed_ms(now_ms, sys->last_valid_sample_ms);
    if (stale_elapsed >= sys->cfg.sensor_stale_timeout_ms) {
        sys->sensor_currently_valid = false;
        sys->slope_base_valid = false;
        s_raise_fault(sys, WS_FAULT_SENSOR_STALE, false, (int32_t)stale_elapsed, now_ms);
    }

    /* F5: Control-loop output timeout watchdog. */
    if (sys->heater_commanded_on) {
        const uint32_t out_elapsed = s_elapsed_ms(now_ms, sys->last_window_update_ms);
        if (out_elapsed >= sys->cfg.output_timeout_ms) {
            s_raise_fault(sys, WS_FAULT_OUTPUT_TIMEOUT, false, (int32_t)out_elapsed, now_ms);
        }
    }

    /* Continuously hold the output OFF unless it is allowed, and release it only from here: the
     * same context as every trip, so a release can never overtake one. */
    if (!ws_safety_monitor_is_output_allowed(sys)) {
        s_force_off(sys);
    } else if (sys->output_held) {
        s_release_output(sys);
    }

    return WS_ERR_OK(ws_safety_error_t);
}

bool ws_safety_monitor_is_output_allowed(const ws_safety_monitor_t *sys)
{
    return (sys != NULL) && sys->initialized && sys->running && (sys->active_fault_mask == 0u) &&
           sys->sensor_currently_valid && sys->has_valid_temp;
}

bool ws_safety_monitor_is_fault_active(const ws_safety_monitor_t *sys, ws_fault_code_t code)
{
    if (sys == NULL) {
        return false;
    }
    const uint16_t bit = s_fault_bit(code);
    return (bit != 0u) && ((sys->active_fault_mask & bit) != 0u);
}

uint16_t ws_safety_monitor_active_mask(const ws_safety_monitor_t *sys)
{
    return (sys != NULL) ? sys->active_fault_mask : 0u;
}

bool ws_safety_monitor_requires_reset(const ws_safety_monitor_t *sys, ws_fault_code_t code)
{
    if (sys == NULL) {
        return false;
    }
    const uint16_t bit = s_fault_bit(code);
    return (bit != 0u) && ((sys->reset_required_mask & bit) != 0u);
}
