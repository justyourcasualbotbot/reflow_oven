/**
 * @file oven_control.c
 * @brief Oven control system implementation (P3.S2.T1).
 *
 * Physically HAL-free, and has no path to the heater.
 */
#include <stddef.h>
#include <string.h>

#include <oven_control.h>
#include <reflow_queue.h>

static const char *const k_system_name = "oven_control";
static const char *const k_system_version = "0.1.0";

static const char *const k_subscribed_events[] = {
    WS_EVT_TEMPERATURE_SAMPLED,
    WS_EVT_FAULT_RAISED,
};

static const char *const k_commands[] = {
    WS_CMD_START_RUN,
    WS_CMD_ABORT_RUN,
    WS_CMD_SELECT_PROFILE,
    WS_CMD_SAVE_PROFILE,
};

static const ws_actor_t k_system_actor = { .role = (uint8_t)WS_ROLE_SYSTEM, .account_id = 0u };

static ws_time_ms_t s_now_ms(const ws_oven_control_t *sys)
{
    return (ws_time_ms_t)(sys->cfg.now_us() / UINT64_C(1000));
}

static void s_publish(ws_oven_control_t *sys, const char *type, uint32_t correlation_id,
                      const void *payload, uint16_t len)
{
    const ws_msg_header_t hdr = {
        .type = type,
        .source = k_system_name,
        .timestamp_us = 0u,
        .correlation_id = correlation_id,
        .expects_response = false,
    };
    (void)ws_bus_publish(sys->cfg.bus, &hdr, payload, len);
}

static void s_update_health(ws_oven_control_t *sys, ws_health_t state, const char *detail,
                            ws_time_ms_t now_ms)
{
    const bool changed = (sys->health.state != state);
    sys->health = (ws_health_status_t){ .state = state, .detail = detail };
    if (changed) {
        const ws_health_changed_msg_t msg = {
            .system_name = k_system_name,
            .state = (uint8_t)state,
            .event_time_ms = now_ms,
        };
        s_publish(sys, WS_EVT_HEALTH_CHANGED, 0u, &msg, (uint16_t)sizeof(msg));
    }
}

static void s_reject(ws_oven_control_t *sys, const ws_msg_header_t *cmd, ws_oven_control_err_t code,
                     ws_actor_t actor, ws_time_ms_t now_ms)
{
    const ws_command_rejected_msg_t msg = {
        .command = cmd->type,
        .error = (uint8_t)code,
        .actor = actor,
        .event_time_ms = now_ms,
    };
    s_publish(sys, WS_EVT_COMMAND_REJECTED, cmd->correlation_id, &msg, (uint16_t)sizeof(msg));
}

/** Look up a profile that may be used now. @p out is NULL unless the result is OK. */
static ws_oven_control_err_t s_find_profile(const ws_oven_control_t *sys, uint8_t id,
                                            const ws_profile_t **out)
{
    const ws_profile_t *profile =
        (id == WS_PROFILE_ID_RAM) ? &sys->ram_profile : ws_profile_builtin(id);
    *out = NULL;
    if (profile == NULL || profile->id != id) {
        return WS_OVEN_CONTROL_PROFILE_INVALID; /* unknown id, or the RAM slot is empty */
    }
    if (!ws_profile_is_valid(profile, &sys->cfg.limits)) {
        return WS_OVEN_CONTROL_PROFILE_OUT_OF_RANGE;
    }
    *out = profile;
    return WS_OVEN_CONTROL_OK;
}

static bool s_temp_fresh(const ws_oven_control_t *sys, ws_time_ms_t now_ms)
{
    /* A sample stamped just after this step read the clock is fresh, not 49 days old. */
    const uint32_t age_ms = (uint32_t)(now_ms - sys->temp_time_ms);
    return sys->temp_valid && (age_ms > (uint32_t)INT32_MAX || age_ms < sys->cfg.sample_timeout_ms);
}

static bool s_heat_allowed(const ws_oven_control_t *sys)
{
    return sys->cfg.heat_allowed(sys->cfg.heat_allowed_ctx);
}

/* ---------------------------------------------------------------------------
 * Run lifecycle.
 * --------------------------------------------------------------------------- */

static void s_publish_phase(ws_oven_control_t *sys, ws_time_ms_t now_ms)
{
    const ws_phase_changed_msg_t msg = {
        .profile_id = sys->engine.profile.id,
        .segment_index = sys->engine.segment_index,
        .phase = (uint8_t)ws_profile_engine_phase(&sys->engine),
        .target_centi_c = ws_profile_engine_target(&sys->engine),
        .event_time_ms = now_ms,
    };
    s_publish(sys, WS_EVT_PHASE_CHANGED, 0u, &msg, (uint16_t)sizeof(msg));
}

/** End the run. Also reports a run that the engine has already ended itself. */
static void s_abort_run(ws_oven_control_t *sys, ws_abort_reason_t reason, uint16_t fault_code,
                        ws_actor_t actor, uint32_t correlation_id, ws_time_ms_t now_ms)
{
    ws_profile_engine_abort(&sys->engine);
    const ws_run_aborted_msg_t msg = {
        .profile_id = sys->engine.profile.id,
        .segment_index = sys->engine.segment_index,
        .actor = actor,
        .reason = (uint8_t)reason,
        .fault_code = fault_code,
        .temp_centi_c = sys->temp_centi_c,
        .duration_ms = (uint32_t)(now_ms - sys->engine.run_start_ms),
        .event_time_ms = now_ms,
    };
    s_publish(sys, WS_EVT_RUN_ABORTED, correlation_id, &msg, (uint16_t)sizeof(msg));
}

static void s_advance_run(ws_oven_control_t *sys, ws_time_ms_t now_ms)
{
    if (!sys->engine.active) {
        return;
    }
    if (!s_heat_allowed(sys)) {
        s_abort_run(sys, WS_ABORT_SAFETY, (uint16_t)WS_FAULT_NONE, k_system_actor, 0u, now_ms);
        return;
    }
    if (!s_temp_fresh(sys, now_ms)) {
        s_abort_run(sys, WS_ABORT_SENSOR_LOST, (uint16_t)WS_FAULT_NONE, k_system_actor, 0u, now_ms);
        return;
    }
    switch (ws_profile_engine_step(&sys->engine, sys->temp_centi_c, now_ms)) {
    case WS_PROFILE_STEP_SEGMENT_CHANGED:
        s_publish_phase(sys, now_ms);
        break;
    case WS_PROFILE_STEP_COMPLETED: {
        const ws_run_completed_msg_t msg = {
            .profile_id = sys->engine.profile.id,
            .peak_centi_c = sys->engine.peak_centi_c,
            .duration_ms = (uint32_t)(now_ms - sys->engine.run_start_ms),
            .event_time_ms = now_ms,
        };
        s_publish(sys, WS_EVT_RUN_COMPLETED, 0u, &msg, (uint16_t)sizeof(msg));
        break;
    }
    case WS_PROFILE_STEP_TOO_SLOW:
        s_abort_run(sys, WS_ABORT_TOO_SLOW, (uint16_t)WS_FAULT_NONE, k_system_actor, 0u, now_ms);
        break;
    case WS_PROFILE_STEP_COOL_TIMEOUT:
        s_abort_run(sys, WS_ABORT_COOL_TIMEOUT, (uint16_t)WS_FAULT_NONE, k_system_actor, 0u,
                    now_ms);
        break;
    case WS_PROFILE_STEP_NONE:
    default:
        break;
    }
}

/* ---------------------------------------------------------------------------
 * Inbound messages.
 * --------------------------------------------------------------------------- */

static void s_handle_start(ws_oven_control_t *sys, const ws_msg_header_t *hdr,
                           const ws_profile_cmd_t *cmd, ws_time_ms_t now_ms)
{
    const ws_profile_t *profile = NULL;
    ws_oven_control_err_t refusal = s_find_profile(sys, cmd->profile_id, &profile);
    if (sys->engine.active) {
        refusal = WS_OVEN_CONTROL_RUN_STATE_CONFLICT;
    } else if (refusal != WS_OVEN_CONTROL_OK) {
        /* keep the reason found above */
    } else if (!s_temp_fresh(sys, now_ms)) {
        refusal = WS_OVEN_CONTROL_SENSOR_NOT_READY;
    } else if (!s_heat_allowed(sys)) {
        refusal = WS_OVEN_CONTROL_HEAT_NOT_ALLOWED;
    } else {
        refusal = ws_profile_engine_start(&sys->engine, &sys->cfg.limits, profile,
                                          sys->temp_centi_c, now_ms)
                      .code;
    }
    if (refusal != WS_OVEN_CONTROL_OK) {
        s_reject(sys, hdr, refusal, cmd->actor, now_ms);
        return;
    }
    sys->selected_id = cmd->profile_id;
    const ws_run_started_msg_t msg = {
        .profile_id = cmd->profile_id,
        .segment_count = sys->engine.profile.segment_count,
        .actor = cmd->actor,
        .start_centi_c = sys->temp_centi_c,
        .event_time_ms = now_ms,
    };
    s_publish(sys, WS_EVT_RUN_STARTED, hdr->correlation_id, &msg, (uint16_t)sizeof(msg));
    s_publish_phase(sys, now_ms);
}

static void s_publish_profile_event(ws_oven_control_t *sys, const char *type,
                                    const ws_msg_header_t *hdr, uint8_t id, ws_actor_t actor,
                                    ws_time_ms_t now_ms)
{
    const ws_profile_event_t msg = { .profile_id = id, .actor = actor, .event_time_ms = now_ms };
    s_publish(sys, type, hdr->correlation_id, &msg, (uint16_t)sizeof(msg));
}

static void s_handle_select(ws_oven_control_t *sys, const ws_msg_header_t *hdr,
                            const ws_profile_cmd_t *cmd, ws_time_ms_t now_ms)
{
    const ws_profile_t *profile = NULL;
    const ws_oven_control_err_t found = s_find_profile(sys, cmd->profile_id, &profile);
    if (sys->engine.active) {
        s_reject(sys, hdr, WS_OVEN_CONTROL_RUN_STATE_CONFLICT, cmd->actor, now_ms);
    } else if (found != WS_OVEN_CONTROL_OK) {
        s_reject(sys, hdr, found, cmd->actor, now_ms);
    } else {
        sys->selected_id = cmd->profile_id;
        s_publish_profile_event(sys, WS_EVT_PROFILE_SELECTED, hdr, cmd->profile_id, cmd->actor,
                                now_ms);
    }
}

static void s_handle_save(ws_oven_control_t *sys, const ws_msg_header_t *hdr,
                          const ws_save_profile_cmd_t *cmd, ws_time_ms_t now_ms)
{
    if (sys->engine.active) {
        s_reject(sys, hdr, WS_OVEN_CONTROL_RUN_STATE_CONFLICT, cmd->actor, now_ms);
    } else if (cmd->profile.id != WS_PROFILE_ID_RAM ||
               !ws_profile_is_valid(&cmd->profile, &sys->cfg.limits)) {
        s_reject(sys, hdr, WS_OVEN_CONTROL_PROFILE_INVALID, cmd->actor, now_ms);
    } else {
        sys->ram_profile = cmd->profile;
        s_publish_profile_event(sys, WS_EVT_PROFILE_SAVED, hdr, cmd->profile.id, cmd->actor,
                                now_ms);
    }
}

static void s_handle_abort(ws_oven_control_t *sys, const ws_msg_header_t *hdr,
                           const ws_abort_run_cmd_t *cmd, ws_time_ms_t now_ms)
{
    if (!sys->engine.active) {
        s_reject(sys, hdr, WS_OVEN_CONTROL_RUN_STATE_CONFLICT, cmd->actor, now_ms);
        return;
    }
    s_abort_run(sys, WS_ABORT_REQUESTED, (uint16_t)WS_FAULT_NONE, cmd->actor, hdr->correlation_id,
                now_ms);
}

static void s_handle_sample(ws_oven_control_t *sys, const ws_temp_sample_msg_t *msg)
{
    sys->temp_valid = (msg->validity == (uint8_t)WS_TEMP_VALID);
    if (sys->temp_valid) {
        sys->temp_centi_c = msg->temp_centi_c;
        sys->temp_time_ms = msg->sample_time_ms;
    }
}

/** Copy a payload into its struct, but only if the size is exactly right. */
static bool s_decode(void *out, size_t out_size, const uint8_t *buf, uint16_t len)
{
    return len == out_size && ws_copy_bytes(out, out_size, buf, len);
}

static void s_handle_command(ws_oven_control_t *sys, const ws_msg_header_t *hdr, const uint8_t *buf,
                             uint16_t len, ws_time_ms_t now_ms)
{
    if (strcmp(hdr->type, WS_CMD_START_RUN) == 0) {
        ws_profile_cmd_t cmd = { 0 };
        if (s_decode(&cmd, sizeof(cmd), buf, len)) {
            s_handle_start(sys, hdr, &cmd, now_ms);
            return;
        }
    } else if (strcmp(hdr->type, WS_CMD_ABORT_RUN) == 0) {
        ws_abort_run_cmd_t cmd = { 0 };
        if (s_decode(&cmd, sizeof(cmd), buf, len)) {
            s_handle_abort(sys, hdr, &cmd, now_ms);
            return;
        }
    } else if (strcmp(hdr->type, WS_CMD_SELECT_PROFILE) == 0) {
        ws_profile_cmd_t cmd = { 0 };
        if (s_decode(&cmd, sizeof(cmd), buf, len)) {
            s_handle_select(sys, hdr, &cmd, now_ms);
            return;
        }
    } else if (strcmp(hdr->type, WS_CMD_SAVE_PROFILE) == 0) {
        ws_save_profile_cmd_t cmd = { 0 };
        if (s_decode(&cmd, sizeof(cmd), buf, len)) {
            s_handle_save(sys, hdr, &cmd, now_ms);
            return;
        }
    } else {
        return;
    }
    s_reject(sys, hdr, WS_OVEN_CONTROL_BAD_COMMAND, k_system_actor, now_ms);
}

static void s_handle_event(ws_oven_control_t *sys, const ws_msg_header_t *hdr, const uint8_t *buf,
                           uint16_t len, ws_time_ms_t now_ms)
{
    if (strcmp(hdr->type, WS_EVT_TEMPERATURE_SAMPLED) == 0) {
        ws_temp_sample_msg_t msg = { 0 };
        if (s_decode(&msg, sizeof(msg), buf, len)) {
            s_handle_sample(sys, &msg);
        }
    } else if (strcmp(hdr->type, WS_EVT_FAULT_RAISED) == 0) {
        /* heat_allowed() alone would miss a fault that was raised and cleared between two steps. */
        ws_fault_event_t msg = { 0 };
        if (s_decode(&msg, sizeof(msg), buf, len) && sys->engine.active) {
            s_abort_run(sys, WS_ABORT_SAFETY, msg.fault_code, k_system_actor, 0u, now_ms);
        }
    }
}

/** Hand every message waiting in @p queue to @p handle. */
static void s_drain(ws_oven_control_t *sys, ws_queue_t *queue,
                    void (*handle)(ws_oven_control_t *, const ws_msg_header_t *, const uint8_t *,
                                   uint16_t, ws_time_ms_t),
                    ws_time_ms_t now_ms)
{
    ws_msg_header_t hdr = { 0 };
    uint8_t buf[WS_OVEN_CONTROL_QUEUE_PAYLOAD];
    _Static_assert(WS_OVEN_CONTROL_EVENT_PAYLOAD <= sizeof(buf), "an event would not fit");
    uint16_t len = 0u;
    while (WS_OK(ws_bus_receive(queue, &hdr, buf, (uint16_t)sizeof(buf), &len))) {
        handle(sys, &hdr, buf, len, now_ms);
    }
}

/* ---------------------------------------------------------------------------
 * ws_isystem_t vtable implementation.
 * --------------------------------------------------------------------------- */

static bool s_cfg_valid(const ws_oven_control_cfg_t *cfg)
{
    return cfg != NULL && cfg->bus != NULL && cfg->now_us != NULL && cfg->heat_allowed != NULL &&
           cfg->sample_timeout_ms != 0u && ws_profile_limits_valid(&cfg->limits);
}

static ws_system_error_t s_init_failed(ws_oven_control_t *sys, const char *message)
{
    if (sys != NULL) {
        sys->health = (ws_health_status_t){ .state = WS_HEALTH_FAILED, .detail = message };
    }
    return WS_ERR(ws_system_error_t, WS_SYSTEM_INIT_FAILED, WS_SEVERITY_FATAL, message,
                  "oven_control.initialize");
}

static ws_system_error_t s_sys_initialize(void *self, const void *cfg,
                                          const uint8_t *user_overrides, size_t user_overrides_len)
{
    ws_oven_control_t *sys = (ws_oven_control_t *)self;
    if (sys != NULL && sys->running) {
        return WS_ERR(ws_system_error_t, WS_SYSTEM_INVALID_STATE, WS_SEVERITY_RECOVERABLE,
                      "oven_control still running", "oven_control.initialize");
    }
    if (sys != NULL) {
        sys->initialized = false; /* start() stays refused unless everything below works */
    }
    if (user_overrides != NULL || user_overrides_len != 0u) {
        return s_init_failed(sys, "oven_control has no saved settings yet");
    }
    if (cfg != NULL && WS_FAILED(ws_oven_control_setup(sys, (const ws_oven_control_cfg_t *)cfg))) {
        return s_init_failed(sys, "oven_control config rejected");
    }
    if (sys == NULL || !s_cfg_valid(&sys->cfg)) {
        return s_init_failed(sys, "oven_control config invalid");
    }

    sys->cmd_storage = (ws_queue_storage_t){
        .headers = sys->cmd_headers,
        .payload_lens = sys->cmd_lens,
        .dispatched = sys->cmd_dispatched,
        .payload_bytes = sys->cmd_payloads,
    };
    sys->evt_storage = (ws_queue_storage_t){
        .headers = sys->evt_headers,
        .payload_lens = sys->evt_lens,
        .dispatched = sys->evt_dispatched,
        .payload_bytes = sys->evt_payloads,
    };
    const ws_queue_cfg_t cmd_cfg = {
        .depth = WS_OVEN_CONTROL_QUEUE_DEPTH,
        .payload_size = WS_OVEN_CONTROL_QUEUE_PAYLOAD,
        .overflow = WS_OVERFLOW_REJECT,
        .filters = k_subscribed_events, /* with a count of 0: commands only */
        .filter_count = 0u,
        .storage = &sys->cmd_storage,
    };
    const ws_queue_cfg_t evt_cfg = {
        .depth = WS_OVEN_CONTROL_EVENT_DEPTH,
        .payload_size = WS_OVEN_CONTROL_EVENT_PAYLOAD,
        .overflow = WS_OVERFLOW_DROP_OLDEST,
        .filters = k_subscribed_events,
        .filter_count = (uint16_t)(sizeof(k_subscribed_events) / sizeof(k_subscribed_events[0])),
        .storage = &sys->evt_storage,
    };
    if (!ws_queue_attach(sys->cfg.bus, &cmd_cfg, &sys->cmd_queue, k_commands,
                         sizeof(k_commands) / sizeof(k_commands[0])) ||
        !ws_queue_attach(sys->cfg.bus, &evt_cfg, &sys->evt_queue, NULL, 0u)) {
        return s_init_failed(sys, "oven_control could not attach to the bus");
    }

    /* The limits may have changed: never keep showing a selection that can no longer run. */
    const ws_profile_t *selected = NULL;
    if (s_find_profile(sys, sys->selected_id, &selected) != WS_OVEN_CONTROL_OK) {
        sys->selected_id = (uint8_t)WS_PROFILE_ID_NONE;
    }
    sys->temp_valid = false;
    sys->initialized = true;
    sys->health = (ws_health_status_t){ .state = WS_HEALTH_STOPPED, .detail = "initialized" };
    return WS_ERR_OK(ws_system_error_t);
}

static ws_system_error_t s_sys_start(void *self)
{
    ws_oven_control_t *sys = (ws_oven_control_t *)self;
    if (sys == NULL || !sys->initialized) {
        return WS_ERR(ws_system_error_t, WS_SYSTEM_INVALID_STATE, WS_SEVERITY_RECOVERABLE,
                      "oven_control not initialized", "oven_control.start");
    }
    if (sys->running) {
        return WS_ERR(ws_system_error_t, WS_SYSTEM_INVALID_STATE, WS_SEVERITY_RECOVERABLE,
                      "oven_control already running", "oven_control.start");
    }
    ws_queue_flush(&sys->evt_queue);
    ws_queue_flush(&sys->cmd_queue); /* a StartRun from before a stop must not start a run */
    sys->temp_valid = false;
    sys->running = true;
    const bool builtins_ok = ws_profile_builtins_valid(&sys->cfg.limits);
    s_update_health(sys, builtins_ok ? WS_HEALTH_HEALTHY : WS_HEALTH_DEGRADED,
                    builtins_ok ? "ready" : "a default profile is set outside the allowed range",
                    s_now_ms(sys));
    return WS_ERR_OK(ws_system_error_t);
}

static ws_system_error_t s_sys_stop(void *self)
{
    ws_oven_control_t *sys = (ws_oven_control_t *)self;
    if (sys == NULL || !sys->running) {
        return WS_ERR(ws_system_error_t, WS_SYSTEM_INVALID_STATE, WS_SEVERITY_RECOVERABLE,
                      "oven_control not running", "oven_control.stop");
    }
    const ws_time_ms_t now_ms = s_now_ms(sys);
    if (sys->engine.active) {
        s_abort_run(sys, WS_ABORT_STOPPED, (uint16_t)WS_FAULT_NONE, k_system_actor, 0u, now_ms);
    }
    sys->running = false;
    s_update_health(sys, WS_HEALTH_STOPPED, "stopped", now_ms);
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
    const ws_oven_control_t *sys = (const ws_oven_control_t *)self;
    if (sys == NULL) {
        return (ws_health_status_t){ .state = WS_HEALTH_FAILED, .detail = "NULL handle" };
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

const ws_isystem_t *ws_oven_control_vtable(void)
{
    return &k_vtable;
}

ws_oven_control_error_t ws_oven_control_setup(ws_oven_control_t *sys,
                                              const ws_oven_control_cfg_t *cfg)
{
    if (sys == NULL || !s_cfg_valid(cfg)) {
        return WS_ERR(ws_oven_control_error_t, WS_OVEN_CONTROL_BAD_CONFIG, WS_SEVERITY_RECOVERABLE,
                      "invalid oven_control setup config", "oven_control.setup");
    }
    if (sys->running) {
        return WS_ERR(ws_oven_control_error_t, WS_OVEN_CONTROL_BAD_CONFIG, WS_SEVERITY_RECOVERABLE,
                      "stop oven_control before setup", "oven_control.setup");
    }
    if (sys->cfg.bus != cfg->bus && (ws_queue_is_attached(sys->cfg.bus, &sys->cmd_queue) ||
                                     ws_queue_is_attached(sys->cfg.bus, &sys->evt_queue))) {
        return WS_ERR(ws_oven_control_error_t, WS_OVEN_CONTROL_BAD_CONFIG, WS_SEVERITY_RECOVERABLE,
                      "oven_control is attached to another bus", "oven_control.setup");
    }

    /* Leave the rest alone: the bus may still point at the queue, and the RAM profile must stay. */
    sys->vtable = &k_vtable;
    sys->cfg = *cfg;
    sys->initialized = false;
    sys->health = (ws_health_status_t){ .state = WS_HEALTH_STOPPED, .detail = "uninitialized" };
    return WS_ERR_OK(ws_oven_control_error_t);
}

ws_oven_control_error_t ws_oven_control_step(ws_oven_control_t *sys)
{
    if (sys == NULL || !sys->initialized || !sys->running) {
        return WS_ERR(ws_oven_control_error_t, WS_OVEN_CONTROL_NOT_RUNNING, WS_SEVERITY_RECOVERABLE,
                      "oven_control not running", "oven_control.step");
    }

    const ws_time_ms_t now_ms = s_now_ms(sys);
    /* Events first, so a command is judged on the newest temperature and an old fault cannot end a
     * run that starts in this step. */
    s_drain(sys, &sys->evt_queue, s_handle_event, now_ms);
    sys->temp_valid = s_temp_fresh(sys, now_ms); /* once stale, only a new sample helps */
    s_drain(sys, &sys->cmd_queue, s_handle_command, now_ms);
    s_advance_run(sys, now_ms);
    return WS_ERR_OK(ws_oven_control_error_t);
}

ws_oven_control_status_t ws_oven_control_status(const ws_oven_control_t *sys)
{
    if (sys == NULL) {
        return (ws_oven_control_status_t){ 0 };
    }
    const ws_profile_engine_t *eng = &sys->engine;
    return (ws_oven_control_status_t){
        .run_active = eng->active,
        .wants_heat = ws_profile_engine_wants_heat(eng),
        .profile_id = eng->active ? eng->profile.id : (uint8_t)WS_PROFILE_ID_NONE,
        .selected_id = sys->selected_id,
        .segment_index = eng->active ? eng->segment_index : (uint8_t)0u,
        .phase = ws_profile_engine_phase(eng),
        .setpoint_centi_c = eng->active ? eng->setpoint_centi_c : 0,
    };
}

bool ws_oven_control_get_profile(const ws_oven_control_t *sys, uint8_t id, ws_profile_t *out)
{
    const ws_profile_t *profile = NULL;
    if (sys == NULL || out == NULL || s_find_profile(sys, id, &profile) != WS_OVEN_CONTROL_OK) {
        return false;
    }
    *out = *profile;
    return true;
}
