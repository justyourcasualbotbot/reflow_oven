/**
 * @file temp_sampling.c
 * @brief Temperature sampling system implementation (P2.S2.T2).
 *
 * Physically HAL-free. Owns an 8 x 16 B DropOldest inbound queue, runs a
 * moving-average filter over MAX31855 readings, classifies open/short/noise/SPI
 * faults, and broadcasts TemperatureSampled + HealthChanged events on ws-bus.
 */
#include <stddef.h>
#include <string.h>

#include <reflow_queue.h>
#include <temp_sampling.h>

static const char *const k_system_name = "temp_sampling";
static const char *const k_system_version = "0.1.0";
static const char *const k_no_events[] = { NULL };

ws_max31855_error_t ws_temp_read_max31855(void *ctx, ws_max31855_reading_t *out)
{
    return ws_max31855_read((ws_max31855_t *)ctx, out);
}

static ws_time_ms_t s_now_ms(const ws_temp_sampling_t *sys)
{
    return (ws_time_ms_t)(sys->cfg.now_us() / UINT64_C(1000));
}

static void s_reset_filter(ws_temp_sampling_t *sys)
{
    sys->filter_head = 0u;
    sys->filter_count = 0u;
    sys->has_valid_sample = false;
    sys->consecutive_spikes = 0u;
}

static ws_temp_centi_c_t s_filter_push(ws_temp_sampling_t *sys, ws_temp_centi_c_t sample)
{
    const uint8_t win = sys->cfg.filter_window;
    sys->filter_ring[sys->filter_head] = sample;
    sys->filter_head = (uint8_t)((sys->filter_head + 1u) % win);
    if (sys->filter_count < win) {
        sys->filter_count += 1u;
    }

    int64_t sum = 0;
    for (uint8_t i = 0u; i < sys->filter_count; ++i) {
        sum += (int64_t)sys->filter_ring[i];
    }
    /* Symmetric integer rounding to nearest centi-degree. */
    const int64_t count = (int64_t)sys->filter_count;
    const int64_t half = count / 2;
    return (ws_temp_centi_c_t)((sum >= 0) ? ((sum + half) / count) : ((sum - half) / count));
}

static void s_update_health(ws_temp_sampling_t *sys, ws_health_t state, const char *detail,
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

static void s_answer(ws_temp_sampling_t *sys, const char *type, uint32_t correlation_id,
                     const void *payload, uint16_t len)
{
    const ws_msg_header_t hdr = {
        .type = type,
        .source = k_system_name,
        .correlation_id = correlation_id,
    };
    (void)ws_bus_publish(sys->cfg.bus, &hdr, payload, len);
}

static void s_handle_set_cal(ws_temp_sampling_t *sys, const ws_msg_header_t *hdr,
                             const uint8_t *buf, uint16_t len)
{
    ws_set_temp_cal_cmd_t cmd = { 0 };
    ws_temp_sampling_err_t refusal = WS_TEMP_SAMPLING_OK;
    if (len != (uint16_t)sizeof(cmd) || !ws_copy_bytes(&cmd, sizeof(cmd), buf, sizeof(cmd))) {
        cmd.actor.role = (uint8_t)WS_ROLE_SYSTEM; /* it does not say who sent it */
        refusal = WS_TEMP_SAMPLING_BAD_COMMAND;
    } else if (sys->cfg.settings_locked != NULL &&
               sys->cfg.settings_locked(sys->cfg.settings_locked_ctx)) {
        refusal = WS_TEMP_SAMPLING_SETTINGS_LOCKED;
    } else if (cmd.cal_offset_centi_c < -WS_TEMP_CAL_LIMIT_CENTI_C ||
               cmd.cal_offset_centi_c > WS_TEMP_CAL_LIMIT_CENTI_C) {
        refusal = WS_TEMP_SAMPLING_CAL_OUT_OF_RANGE;
    }
    if (refusal != WS_TEMP_SAMPLING_OK) {
        const ws_command_rejected_msg_t msg = {
            .command = WS_CMD_SET_TEMP_CAL,
            .error = (uint8_t)refusal,
            .actor = cmd.actor,
            .event_time_ms = s_now_ms(sys),
        };
        s_answer(sys, WS_EVT_COMMAND_REJECTED, hdr->correlation_id, &msg, (uint16_t)sizeof(msg));
        return;
    }
    sys->cfg.cal_offset_centi_c = cmd.cal_offset_centi_c;
    s_reset_filter(sys);
    const ws_temp_cal_changed_msg_t msg = {
        .cal_offset_centi_c = cmd.cal_offset_centi_c,
        .actor = cmd.actor,
        .event_time_ms = s_now_ms(sys),
    };
    s_answer(sys, WS_EVT_TEMP_CAL_CHANGED, hdr->correlation_id, &msg, (uint16_t)sizeof(msg));
}

static void s_drain_inbound(ws_temp_sampling_t *sys)
{
    for (;;) {
        ws_msg_header_t hdr = { 0 };
        uint8_t buf[WS_TEMP_SAMPLING_QUEUE_PAYLOAD];
        uint16_t len = 0u;
        const ws_bus_error_t err =
            ws_bus_receive(&sys->inbound_queue, &hdr, buf, WS_TEMP_SAMPLING_QUEUE_PAYLOAD, &len);
        if (WS_FAILED(err)) {
            break;
        }
        if (hdr.type != NULL && strcmp(hdr.type, WS_CMD_SET_TEMP_CAL) == 0) {
            s_handle_set_cal(sys, &hdr, buf, len);
        }
    }
}

/* ---------------------------------------------------------------------------
 * ws_isystem_t vtable implementation.
 * --------------------------------------------------------------------------- */

static bool s_cfg_valid(const ws_temp_sampling_cfg_t *cfg)
{
    return cfg != NULL && cfg->bus != NULL && cfg->now_us != NULL && cfg->reader != NULL &&
           cfg->sample_period_ms != 0u && cfg->filter_window != 0u &&
           cfg->filter_window <= WS_TEMP_FILTER_MAX &&
           cfg->cal_offset_centi_c >= -WS_TEMP_CAL_LIMIT_CENTI_C &&
           cfg->cal_offset_centi_c <= WS_TEMP_CAL_LIMIT_CENTI_C && cfg->max_step_centi_c >= 0;
}

static ws_system_error_t s_init_failed(ws_temp_sampling_t *sys, const char *message)
{
    if (sys != NULL) {
        sys->health = (ws_health_status_t){ .state = WS_HEALTH_FAILED, .detail = message };
    }
    return WS_ERR(ws_system_error_t, WS_SYSTEM_INIT_FAILED, WS_SEVERITY_FATAL, message,
                  "temp_sampling.initialize");
}

static ws_system_error_t s_sys_initialize(void *self, const void *cfg,
                                          const uint8_t *user_overrides, size_t user_overrides_len)
{
    ws_temp_sampling_t *sys = (ws_temp_sampling_t *)self;
    if (sys != NULL && sys->running) {
        return WS_ERR(ws_system_error_t, WS_SYSTEM_INVALID_STATE, WS_SEVERITY_RECOVERABLE,
                      "temp_sampling still running", "temp_sampling.initialize");
    }
    if (sys != NULL) {
        sys->initialized = false; /* start() stays refused unless everything below works */
    }
    if (user_overrides != NULL || user_overrides_len != 0u) {
        return s_init_failed(sys, "temp_sampling has no saved settings yet");
    }
    if (cfg != NULL &&
        WS_FAILED(ws_temp_sampling_setup(sys, (const ws_temp_sampling_cfg_t *)cfg))) {
        return s_init_failed(sys, "temp_sampling config rejected");
    }
    if (sys == NULL || !s_cfg_valid(&sys->cfg)) {
        return s_init_failed(sys, "temp_sampling config invalid");
    }

    sys->q_storage = (ws_queue_storage_t){
        .headers = sys->q_headers,
        .payload_lens = sys->q_lens,
        .dispatched = sys->q_dispatched,
        .payload_bytes = sys->q_payloads,
    };
    /* Command-only inbound queue: filters != NULL, filter_count = 0. */
    const ws_queue_cfg_t qcfg = {
        .depth = WS_TEMP_SAMPLING_QUEUE_DEPTH,
        .payload_size = WS_TEMP_SAMPLING_QUEUE_PAYLOAD,
        .overflow = WS_OVERFLOW_DROP_OLDEST,
        .filters = k_no_events,
        .filter_count = 0u,
        .storage = &sys->q_storage,
    };
    static const char *const k_commands[] = { WS_CMD_SET_TEMP_CAL };
    if (!ws_queue_attach(sys->cfg.bus, &qcfg, &sys->inbound_queue, k_commands, 1u)) {
        return s_init_failed(sys, "temp_sampling could not attach to the bus");
    }

    s_reset_filter(sys);
    sys->has_sampled = false;
    sys->last_sample_ms = 0u;
    sys->last_sample = (ws_temp_sample_msg_t){ 0 };
    sys->initialized = true;
    sys->running = false;
    sys->health = (ws_health_status_t){
        .state = WS_HEALTH_STOPPED,
        .detail = "initialized",
    };
    return WS_ERR_OK(ws_system_error_t);
}

static ws_system_error_t s_sys_start(void *self)
{
    ws_temp_sampling_t *sys = (ws_temp_sampling_t *)self;
    if (sys == NULL || !sys->initialized) {
        return WS_ERR(ws_system_error_t, WS_SYSTEM_INVALID_STATE, WS_SEVERITY_RECOVERABLE,
                      "temp_sampling not initialized", "temp_sampling.start");
    }
    if (sys->running) {
        return WS_ERR(ws_system_error_t, WS_SYSTEM_INVALID_STATE, WS_SEVERITY_RECOVERABLE,
                      "temp_sampling already running", "temp_sampling.start");
    }

    ws_queue_flush(&sys->inbound_queue); /* a command from before a stop may be out of date */
    s_reset_filter(sys);
    sys->has_sampled = false;
    sys->running = true;
    s_update_health(sys, WS_HEALTH_HEALTHY, "sampling active", s_now_ms(sys));
    return WS_ERR_OK(ws_system_error_t);
}

static ws_system_error_t s_sys_stop(void *self)
{
    ws_temp_sampling_t *sys = (ws_temp_sampling_t *)self;
    if (sys == NULL || !sys->running) {
        return WS_ERR(ws_system_error_t, WS_SYSTEM_INVALID_STATE, WS_SEVERITY_RECOVERABLE,
                      "temp_sampling not running", "temp_sampling.stop");
    }
    sys->running = false;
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
    const ws_temp_sampling_t *sys = (const ws_temp_sampling_t *)self;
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

const ws_isystem_t *ws_temp_sampling_vtable(void)
{
    return &k_vtable;
}

ws_temp_sampling_error_t ws_temp_sampling_setup(ws_temp_sampling_t *sys,
                                                const ws_temp_sampling_cfg_t *cfg)
{
    if (sys == NULL || !s_cfg_valid(cfg)) {
        return WS_ERR(ws_temp_sampling_error_t, WS_TEMP_SAMPLING_BAD_CONFIG,
                      WS_SEVERITY_RECOVERABLE, "invalid temp_sampling setup config",
                      "temp_sampling.setup");
    }

    if (sys->running) {
        return WS_ERR(ws_temp_sampling_error_t, WS_TEMP_SAMPLING_BAD_CONFIG,
                      WS_SEVERITY_RECOVERABLE, "stop temp_sampling before setup",
                      "temp_sampling.setup");
    }
    if (sys->cfg.bus != cfg->bus && ws_queue_is_attached(sys->cfg.bus, &sys->inbound_queue)) {
        return WS_ERR(ws_temp_sampling_error_t, WS_TEMP_SAMPLING_BAD_CONFIG,
                      WS_SEVERITY_RECOVERABLE, "temp_sampling is attached to another bus",
                      "temp_sampling.setup");
    }

    /* Leave the rest alone: the bus may still point at the queue. */
    sys->vtable = &k_vtable;
    sys->cfg = *cfg;
    sys->initialized = false;
    sys->health = (ws_health_status_t){ .state = WS_HEALTH_STOPPED, .detail = "uninitialized" };
    return WS_ERR_OK(ws_temp_sampling_error_t);
}

ws_temp_sampling_error_t ws_temp_sampling_step(ws_temp_sampling_t *sys, bool *out_sampled)
{
    if (out_sampled != NULL) {
        *out_sampled = false;
    }
    if (sys == NULL || !sys->initialized || !sys->running) {
        return WS_ERR(ws_temp_sampling_error_t, WS_TEMP_SAMPLING_NOT_RUNNING,
                      WS_SEVERITY_RECOVERABLE, "temp_sampling not running", "temp_sampling.step");
    }

    s_drain_inbound(sys);

    const ws_time_ms_t now_ms = s_now_ms(sys);
    if (sys->has_sampled && (now_ms - sys->last_sample_ms) < sys->cfg.sample_period_ms) {
        return WS_ERR_OK(ws_temp_sampling_error_t);
    }

    ws_max31855_reading_t raw = { 0 };
    const ws_max31855_error_t rerr = sys->cfg.reader(sys->cfg.reader_ctx, &raw);

    ws_temp_sample_msg_t msg = {
        .temp_centi_c = 0,
        .internal_centi_c = raw.internal_centi_c,
        .sample_time_ms = now_ms,
        .validity = (uint8_t)WS_TEMP_VALID,
        .fault_flags = raw.fault_bits,
        .reserved = 0u,
    };

    if (WS_OK(rerr)) {
        const ws_temp_centi_c_t calibrated = raw.thermocouple_centi_c + sys->cfg.cal_offset_centi_c;
        bool is_spike = false;
        if (sys->cfg.max_step_centi_c > 0 && sys->has_valid_sample) {
            /* Check step-to-step sampling gap (has_valid_sample implies has_sampled). */
            const uint32_t sample_gap_ms = (uint32_t)(now_ms - sys->last_sample_ms);
            if (sample_gap_ms <= (sys->cfg.sample_period_ms * 2u)) {
                const int64_t diff = (int64_t)calibrated - (int64_t)sys->last_valid_raw_centi_c;
                const int64_t abs_diff = (diff < 0) ? -diff : diff;
                if (abs_diff > (int64_t)sys->cfg.max_step_centi_c) {
                    is_spike = true;
                }
            } else {
                s_reset_filter(sys);
            }
        }

        if (is_spike) {
            /* Only readings that agree with each other can be a real new plateau. Scattered
             * values are interference, however many arrive in a row. */
            const int64_t drift = (int64_t)calibrated - (int64_t)sys->spike_candidate_centi_c;
            const int64_t abs_drift = (drift < 0) ? -drift : drift;
            const bool agrees =
                (sys->consecutive_spikes > 0u) && (abs_drift <= (int64_t)sys->cfg.max_step_centi_c);
            sys->consecutive_spikes = agrees ? (uint8_t)(sys->consecutive_spikes + 1u) : 1u;
            sys->spike_candidate_centi_c = calibrated;
            if (sys->consecutive_spikes >= WS_TEMP_SPIKE_REBASE_COUNT) {
                /* Sustained plateau shift rather than transient EMI: re-anchor cleanly. */
                s_reset_filter(sys);
                is_spike = false;
            }
        }

        if (is_spike) {
            msg.validity = (uint8_t)WS_TEMP_FAULT_NOISE;
            msg.temp_centi_c = calibrated;
            s_update_health(sys, WS_HEALTH_DEGRADED, "sensor noise spike rejected", now_ms);
        } else {
            msg.validity = (uint8_t)WS_TEMP_VALID;
            msg.temp_centi_c = s_filter_push(sys, calibrated);
            sys->last_valid_raw_centi_c = calibrated;
            sys->has_valid_sample = true;
            sys->consecutive_spikes = 0u;
            s_update_health(sys, WS_HEALTH_HEALTHY, "sampling active", now_ms);
        }
        /* Lets safety_monitor judge the reading without trusting the user offset. */
        msg.raw_temp_centi_c = msg.temp_centi_c - sys->cfg.cal_offset_centi_c;
    } else {
        switch (rerr.code) {
        case WS_MAX31855_SENSOR_OPEN:
            msg.validity = (uint8_t)WS_TEMP_FAULT_OPEN;
            s_reset_filter(sys);
            s_update_health(sys, WS_HEALTH_DEGRADED, "thermocouple open", now_ms);
            break;
        case WS_MAX31855_SENSOR_SHORT:
            msg.validity = (uint8_t)WS_TEMP_FAULT_SHORT;
            s_reset_filter(sys);
            s_update_health(sys, WS_HEALTH_DEGRADED, "thermocouple short", now_ms);
            break;
        case WS_MAX31855_SPI_COMM:
            msg.validity = (uint8_t)WS_TEMP_FAULT_SPI_COMM;
            s_reset_filter(sys);
            s_update_health(sys, WS_HEALTH_DEGRADED, "SPI comm failure", now_ms);
            break;
        case WS_MAX31855_SENSOR_NOISE:
        case WS_MAX31855_BAD_CONFIG:
        default:
            msg.validity = (uint8_t)WS_TEMP_FAULT_NOISE;
            s_reset_filter(sys);
            s_update_health(sys, WS_HEALTH_DEGRADED, "sensor frame noise", now_ms);
            break;
        }
    }

    sys->has_sampled = true;
    sys->last_sample_ms = now_ms;
    sys->last_sample = msg;

    const ws_msg_header_t hdr = {
        .type = WS_EVT_TEMPERATURE_SAMPLED,
        .source = k_system_name,
        .timestamp_us = 0u,
        .correlation_id = 0u,
        .expects_response = false,
    };
    if (WS_FAILED(ws_bus_publish(sys->cfg.bus, &hdr, &msg, (uint16_t)sizeof(msg)))) {
        return WS_ERR(ws_temp_sampling_error_t, WS_TEMP_SAMPLING_BUS_FAILED, WS_SEVERITY_DEGRADED,
                      "failed to publish TemperatureSampled", "temp_sampling.step");
    }

    if (out_sampled != NULL) {
        *out_sampled = true;
    }
    return WS_ERR_OK(ws_temp_sampling_error_t);
}

bool ws_temp_sampling_last_sample(const ws_temp_sampling_t *sys, ws_temp_sample_msg_t *out)
{
    if (sys == NULL || !sys->has_sampled) {
        return false;
    }
    if (out != NULL) {
        *out = sys->last_sample;
    }
    return true;
}

ws_temp_centi_c_t ws_temp_sampling_cal_offset(const ws_temp_sampling_t *sys)
{
    return (sys != NULL) ? sys->cfg.cal_offset_centi_c : 0;
}
