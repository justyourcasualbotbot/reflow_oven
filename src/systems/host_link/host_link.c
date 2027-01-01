/**
 * @file host_link.c
 * @brief Host link system implementation (P3.S3.T1). See host_link.h.
 */
#include <host_link.h>
#include <reflow_queue.h>

static const char *const k_system_name = "host_link";
static const char *const k_system_version = "0.1.0";

/** Everything but the two messages that never stop: telemetry already holds their values. */
static const char *const k_events[] = {
    WS_EVT_RUN_STARTED,
    WS_EVT_PHASE_CHANGED,
    WS_EVT_RUN_COMPLETED,
    WS_EVT_RUN_ABORTED,
    WS_EVT_SETPOINT_OVERRIDDEN,
    WS_EVT_PROFILE_SELECTED,
    WS_EVT_PROFILE_SAVED,
    WS_EVT_FAULT_RAISED,
    WS_EVT_FAULT_CLEARED,
    WS_EVT_COMMAND_REJECTED,
    WS_EVT_CONTROL_SETTINGS_CHANGED,
    WS_EVT_SAFETY_LIMITS_CHANGED,
    WS_EVT_TEMP_CAL_CHANGED,
    WS_EVT_HEALTH_CHANGED,
    WS_EVT_LINK_STATUS_CHANGED,
};
#define EVENT_COUNT ((uint16_t)(sizeof(k_events) / sizeof(k_events[0])))

#define TODO_INFO 0x01u
#define TODO_SETTINGS 0x02u
#define TODO_PROFILE(id) (uint8_t)(0x04u << ((id) - 1u))
#define TODO_ALL                                                                                   \
    (uint8_t)(TODO_INFO | TODO_SETTINGS | TODO_PROFILE(WS_PROFILE_ID_SAC305) |                     \
              TODO_PROFILE(WS_PROFILE_ID_SN63PB37) | TODO_PROFILE(WS_PROFILE_ID_RAM))

/** More than can arrive between two steps, so a broken line cannot keep the main loop here. */
#define MAX_READS_PER_STEP 64u

static ws_time_ms_t s_now_ms(const ws_host_link_t *sys)
{
    return (ws_time_ms_t)(sys->cfg.now_us() / UINT64_C(1000));
}

static void s_publish(ws_host_link_t *sys, const char *type, uint32_t correlation_id,
                      const void *payload, size_t len)
{
    const ws_msg_header_t hdr = {
        .type = type,
        .source = k_system_name,
        .correlation_id = correlation_id,
    };
    (void)ws_bus_publish(sys->cfg.bus, &hdr, payload, (uint16_t)len);
}

static void s_update_health(ws_host_link_t *sys, ws_health_t state, const char *detail)
{
    const bool changed = sys->health.state != state;
    sys->health = (ws_health_status_t){ .state = state, .detail = detail };
    if (changed) {
        const ws_health_changed_msg_t msg = {
            .system_name = k_system_name,
            .state = (uint8_t)state,
            .event_time_ms = s_now_ms(sys),
        };
        s_publish(sys, WS_EVT_HEALTH_CHANGED, 0u, &msg, sizeof(msg));
    }
}

static void s_set_state(ws_host_link_t *sys, ws_link_state_t state, ws_time_ms_t now_ms)
{
    if (sys->state == state) {
        return;
    }
    const bool was_lost = sys->state == WS_LINK_LOST;
    sys->state = state;
    const ws_link_status_msg_t msg = {
        .state = (uint8_t)state,
        .silent_ms = (state == WS_LINK_LOST || was_lost) ? now_ms - sys->last_heard_ms : 0u,
        .event_time_ms = now_ms,
    };
    s_publish(sys, WS_EVT_LINK_STATUS_CHANGED, 0u, &msg, sizeof(msg));
}

/* ---------------------------------------------------------------------------
 * From the computer.
 * --------------------------------------------------------------------------- */

static bool s_send(ws_host_link_t *sys, const ws_proto_header_t *header, const void *message);

static void s_reject(ws_host_link_t *sys, const ws_proto_header_t *cmd, ws_host_link_err_t why,
                     const ws_actor_t *actor)
{
    const ws_command_rejected_msg_t msg = {
        .command = ws_proto_type_name(cmd->type),
        .error = (uint8_t)why,
        .actor = (actor != NULL) ? *actor : (ws_actor_t){ .role = (uint8_t)WS_ROLE_GUEST },
        .event_time_ms = s_now_ms(sys),
    };
    /* Over the bus, so a later run log sees it too. It comes back through our own event queue. */
    s_publish(sys, WS_EVT_COMMAND_REJECTED, cmd->correlation_id, &msg, sizeof(msg));
}

static bool s_actor_allowed(const ws_actor_t *actor)
{
    return actor != NULL && actor->role <= (uint8_t)WS_ROLE_ADMIN;
}

/** Was this very command passed on already? An AbortRun only counts as done once the run is over.
 */
static bool s_is_repeated(const ws_host_link_t *sys, const ws_proto_header_t *cmd)
{
    return cmd->correlation_id != 0u && cmd->correlation_id == sys->last_command_id &&
           cmd->type == sys->last_command_type &&
           (cmd->type != (uint8_t)WS_PROTO_ABORT_RUN || sys->step_abort ||
            !sys->cfg.source.run_active());
}

static ws_host_link_err_t s_pass_on(ws_host_link_t *sys, const ws_proto_header_t *cmd,
                                    const ws_proto_message_t *message)
{
    const bool is_abort = cmd->type == (uint8_t)WS_PROTO_ABORT_RUN;
    const ws_time_ms_t now_ms = s_now_ms(sys);
    if (is_abort) {
        if (sys->step_abort) {
            return WS_HOST_LINK_BUSY;
        }
    } else if (cmd->correlation_id == 0u) {
        return WS_HOST_LINK_FRAME_MALFORMED; /* could not be told from a repetition */
    } else if (!sys->told_time ||
               (uint32_t)(now_ms - cmd->time_ms) > (uint32_t)(now_ms - sys->oldest_time_ms)) {
        return WS_HOST_LINK_STALE_COMMAND; /* also a time that lies ahead: from before a restart */
    } else if (sys->step_commands >= WS_HOST_LINK_COMMANDS_PER_STEP) {
        return WS_HOST_LINK_BUSY;
    }
    const ws_msg_header_t hdr = {
        .type = ws_proto_type_name(cmd->type),
        .source = ws_proto_endpoint_name(WS_PROTO_HOST),
        .correlation_id = cmd->correlation_id,
        .expects_response = (cmd->flags & WS_PROTO_FLAG_EXPECTS_RESPONSE) != 0u,
    };
    if (WS_FAILED(ws_bus_publish(sys->cfg.bus, &hdr, message,
                                 (uint16_t)ws_proto_message_size(cmd->type)))) {
        return WS_HOST_LINK_BUSY;
    }
    if (is_abort) {
        sys->step_abort = true;
    } else {
        sys->step_commands += 1u;
    }
    if (cmd->correlation_id != 0u) {
        sys->last_command_id = cmd->correlation_id;
        sys->last_command_type = cmd->type;
    }
    return WS_HOST_LINK_OK;
}

static void s_handle_command(ws_host_link_t *sys, const ws_proto_frame_t *frame)
{
    const ws_proto_header_t *cmd = &frame->header;
    ws_proto_message_t message;
    if (!ws_proto_is_command(cmd->type)) {
        s_reject(sys, cmd, WS_HOST_LINK_UNKNOWN_COMMAND, NULL);
        return;
    }
    if (!ws_proto_decode(frame, &message)) {
        s_reject(sys, cmd, WS_HOST_LINK_FRAME_MALFORMED, NULL);
        return;
    }
    const ws_actor_t *actor = ws_proto_actor(cmd->type, &message);
    if (!s_actor_allowed(actor)) {
        s_reject(sys, cmd, WS_HOST_LINK_BAD_ACTOR, NULL);
        return;
    }
    if (!s_is_repeated(sys, cmd)) {
        const ws_host_link_err_t why = s_pass_on(sys, cmd, &message);
        if (why != WS_HOST_LINK_OK) {
            s_reject(sys, cmd, why, actor);
            return;
        }
    }
    const ws_proto_ack_t ack = { .type = cmd->type };
    const ws_proto_header_t answer = {
        .type = WS_PROTO_ACK,
        .source = WS_PROTO_HOST_LINK,
        .correlation_id = cmd->correlation_id,
        .time_ms = s_now_ms(sys),
    };
    (void)s_send(sys, &answer, &ack); /* if it does not fit, the computer asks again */
}

static void s_handle_frame(ws_host_link_t *sys, const ws_proto_frame_t *frame)
{
    if (frame->header.source != (uint8_t)WS_PROTO_HOST) {
        sys->bad_frames += 1u; /* our own echo, or a second oven on the line */
        return;
    }
    const uint8_t type = frame->header.type;
    ws_proto_message_t message;
    if ((type == (uint8_t)WS_PROTO_KEEP_ALIVE || type == (uint8_t)WS_PROTO_GET_STATUS) &&
        !ws_proto_decode(frame, &message)) {
        sys->bad_frames += 1u;
        return;
    }
    const ws_time_ms_t now_ms = s_now_ms(sys);
    if (sys->state != WS_LINK_UP) {
        sys->last_telemetry_ms = now_ms - sys->cfg.telemetry_period_ms;
        sys->last_settings_ms = now_ms - sys->cfg.settings_period_ms;
        sys->waiting_since_ms = now_ms; /* a line that nobody reads is not stuck */
        s_set_state(sys, WS_LINK_UP, now_ms);
    }
    sys->last_heard_ms = now_ms;

    if (type == (uint8_t)WS_PROTO_GET_STATUS) {
        if (s_actor_allowed(ws_proto_actor(type, &message))) {
            sys->status_todo = TODO_ALL;
        } else {
            s_reject(sys, &frame->header, WS_HOST_LINK_BAD_ACTOR, NULL);
        }
    } else if (type != (uint8_t)WS_PROTO_KEEP_ALIVE) {
        s_handle_command(sys, frame);
    }
}

static void s_receive(ws_host_link_t *sys)
{
    const ws_time_ms_t now_ms = s_now_ms(sys);
    if ((uint32_t)(now_ms - sys->oldest_time_ms) > sys->cfg.command_max_age_ms) {
        sys->oldest_time_ms = now_ms - sys->cfg.command_max_age_ms;
    }
    uint8_t buf[64];
    ws_proto_frame_t frame;
    sys->step_commands = 0u;
    sys->step_abort = false;
    for (size_t reads = 0u; reads < MAX_READS_PER_STEP; ++reads) {
        const size_t n = sys->cfg.line.read(buf, sizeof(buf));
        for (size_t i = 0u; i < n; ++i) {
            switch (ws_proto_rx_push(&sys->rx, buf[i], &frame)) {
            case WS_PROTO_RX_FRAME:
                s_handle_frame(sys, &frame);
                break;
            case WS_PROTO_RX_MALFORMED:
            case WS_PROTO_RX_CRC_MISMATCH:
                sys->bad_frames += 1u;
                break;
            case WS_PROTO_RX_NOTHING:
            default:
                break;
            }
        }
        if (n < sizeof(buf)) {
            break;
        }
    }
    sys->rx_lost = (uint16_t)(sys->rx_lost + sys->cfg.line.take_lost());
}

/* ---------------------------------------------------------------------------
 * To the computer.
 * --------------------------------------------------------------------------- */

static bool s_send(ws_host_link_t *sys, const ws_proto_header_t *header, const void *message)
{
    ws_proto_header_t numbered = *header;
    numbered.target = WS_PROTO_HOST;
    numbered.sequence = sys->sequence;
    uint8_t out[WS_PROTO_MAX_FRAME];
    const size_t len = ws_proto_encode(&numbered, message, out, sizeof(out));
    if (len == 0u || !sys->cfg.line.send(out, len)) {
        return false;
    }
    sys->sequence += 1u;
    return true;
}

static bool s_send_own(ws_host_link_t *sys, ws_proto_type_t type, const void *message)
{
    const ws_proto_header_t header = {
        .type = (uint8_t)type,
        .source = WS_PROTO_HOST_LINK,
        .time_ms = s_now_ms(sys),
    };
    return s_send(sys, &header, message);
}

/** False while an event is still waiting for room on the line. */
static bool s_send_events(ws_host_link_t *sys, ws_time_ms_t now_ms)
{
    for (;;) {
        if (sys->waiting) {
            if (!s_send(sys, &sys->waiting_header, &sys->waiting_event)) {
                return false;
            }
            sys->waiting = false;
        }
        ws_msg_header_t hdr = { 0 };
        uint16_t len = 0u;
        if (WS_FAILED(ws_bus_receive(&sys->event_queue, &hdr, &sys->waiting_event,
                                     (uint16_t)sizeof(sys->waiting_event), &len))) {
            return true;
        }
        const uint8_t type = ws_proto_type_id(hdr.type);
        if (type == WS_PROTO_NONE || len != ws_proto_message_size(type)) {
            continue;
        }
        if (type == WS_PROTO_PROFILE_SAVED) {
            sys->status_todo |= TODO_PROFILE(WS_PROFILE_ID_RAM);
        }
        sys->waiting_header = (ws_proto_header_t){
            .type = type,
            .source = ws_proto_endpoint_id(hdr.source),
            .correlation_id = hdr.correlation_id,
            .time_ms = (ws_time_ms_t)(hdr.timestamp_us / UINT64_C(1000)),
        };
        sys->waiting_since_ms = now_ms;
        sys->waiting = true;
    }
}

static bool s_send_settings(ws_host_link_t *sys)
{
    ws_proto_settings_t settings = { 0 };
    sys->cfg.source.settings(&settings);
    return s_send_own(sys, WS_PROTO_SETTINGS, &settings);
}

static void s_send_status(ws_host_link_t *sys)
{
    if ((sys->status_todo & TODO_INFO) != 0u) {
        if (!s_send_own(sys, WS_PROTO_DEVICE_INFO, &sys->cfg.info)) {
            return;
        }
        sys->status_todo &= (uint8_t)~TODO_INFO;
    }
    if ((sys->status_todo & TODO_SETTINGS) != 0u) {
        if (!s_send_settings(sys)) {
            return;
        }
        sys->status_todo &= (uint8_t)~TODO_SETTINGS;
    }
    for (uint8_t id = WS_PROFILE_ID_SAC305; id <= WS_PROFILE_ID_RAM; ++id) {
        ws_profile_t profile = { 0 };
        if ((sys->status_todo & TODO_PROFILE(id)) == 0u) {
            continue;
        }
        if (sys->cfg.source.profile(id, &profile) && !s_send_own(sys, WS_PROTO_PROFILE, &profile)) {
            return;
        }
        sys->status_todo &= (uint8_t)~TODO_PROFILE(id);
    }
}

static void s_send_due(ws_host_link_t *sys, ws_time_ms_t now_ms)
{
    if ((uint32_t)(now_ms - sys->last_settings_ms) >= sys->cfg.settings_period_ms &&
        s_send_settings(sys)) {
        sys->last_settings_ms = now_ms;
    }
    if ((uint32_t)(now_ms - sys->last_telemetry_ms) >= sys->cfg.telemetry_period_ms) {
        ws_proto_telemetry_t telemetry = { 0 };
        sys->cfg.source.telemetry(&telemetry);
        telemetry.bad_frames = sys->bad_frames;
        telemetry.rx_lost = sys->rx_lost;
        sys->last_telemetry_ms = now_ms; /* full line: skip it, the next one is newer */
        if (s_send_own(sys, WS_PROTO_TELEMETRY, &telemetry) && !sys->told_time) {
            sys->told_time = true;
            sys->oldest_time_ms = now_ms;
        }
    }
}

/* ---------------------------------------------------------------------------
 * ws_isystem_t vtable implementation.
 * --------------------------------------------------------------------------- */

static bool s_cfg_valid(const ws_host_link_cfg_t *cfg)
{
    return cfg != NULL && cfg->bus != NULL && cfg->now_us != NULL && cfg->line.read != NULL &&
           cfg->line.send != NULL && cfg->line.take_lost != NULL &&
           cfg->source.run_active != NULL && cfg->source.telemetry != NULL &&
           cfg->source.settings != NULL && cfg->source.profile != NULL && cfg->timeout_ms != 0u &&
           cfg->command_max_age_ms != 0u && cfg->telemetry_period_ms != 0u &&
           cfg->settings_period_ms != 0u;
}

static ws_system_error_t s_init_failed(ws_host_link_t *sys, const char *message)
{
    if (sys != NULL) {
        sys->health = (ws_health_status_t){ .state = WS_HEALTH_FAILED, .detail = message };
    }
    return WS_ERR(ws_system_error_t, WS_SYSTEM_INIT_FAILED, WS_SEVERITY_FATAL, message,
                  "host_link.initialize");
}

static ws_system_error_t s_sys_initialize(void *self, const void *cfg,
                                          const uint8_t *user_overrides, size_t user_overrides_len)
{
    ws_host_link_t *sys = (ws_host_link_t *)self;
    if (sys != NULL && sys->running) {
        return WS_ERR(ws_system_error_t, WS_SYSTEM_INVALID_STATE, WS_SEVERITY_RECOVERABLE,
                      "host_link still running", "host_link.initialize");
    }
    if (sys != NULL) {
        sys->initialized = false; /* start() stays refused unless everything below works */
    }
    if (user_overrides != NULL || user_overrides_len != 0u) {
        return s_init_failed(sys, "host_link has no saved settings");
    }
    if (cfg != NULL && WS_FAILED(ws_host_link_setup(sys, (const ws_host_link_cfg_t *)cfg))) {
        return s_init_failed(sys, "host_link config rejected");
    }
    if (sys == NULL || !s_cfg_valid(&sys->cfg)) {
        return s_init_failed(sys, "host_link config invalid");
    }

    sys->q_storage = (ws_queue_storage_t){
        .headers = sys->q_headers,
        .payload_lens = sys->q_lens,
        .dispatched = sys->q_dispatched,
        .payload_bytes = sys->q_payloads,
    };
    const ws_queue_cfg_t qcfg = {
        .depth = WS_HOST_LINK_QUEUE_DEPTH,
        .payload_size = WS_HOST_LINK_QUEUE_PAYLOAD,
        .overflow = WS_OVERFLOW_DROP_OLDEST,
        .filters = k_events,
        .filter_count = EVENT_COUNT,
        .storage = &sys->q_storage,
    };
    if (!ws_queue_attach(sys->cfg.bus, &qcfg, &sys->event_queue, NULL, 0u)) {
        return s_init_failed(sys, "host_link could not attach to the bus");
    }
    sys->initialized = true;
    sys->health = (ws_health_status_t){ .state = WS_HEALTH_STOPPED, .detail = "initialized" };
    return WS_ERR_OK(ws_system_error_t);
}

static ws_system_error_t s_sys_start(void *self)
{
    ws_host_link_t *sys = (ws_host_link_t *)self;
    if (sys == NULL || !sys->initialized || sys->running) {
        return WS_ERR(ws_system_error_t, WS_SYSTEM_INVALID_STATE, WS_SEVERITY_RECOVERABLE,
                      "host_link not initialized or already running", "host_link.start");
    }
    ws_queue_flush(&sys->event_queue);
    sys->rx = (ws_proto_rx_t){ 0 };
    sys->state = WS_LINK_DOWN;
    sys->waiting = false;
    sys->status_todo = 0u;
    sys->last_command_id = 0u;
    sys->told_time = false;
    sys->sequence = 0u; /* shows the computer that the oven restarted */
    sys->running = true;
    s_update_health(sys, WS_HEALTH_HEALTHY, "ready");
    return WS_ERR_OK(ws_system_error_t);
}

static ws_system_error_t s_sys_stop(void *self)
{
    ws_host_link_t *sys = (ws_host_link_t *)self;
    if (sys == NULL || !sys->running) {
        return WS_ERR(ws_system_error_t, WS_SYSTEM_INVALID_STATE, WS_SEVERITY_RECOVERABLE,
                      "host_link not running", "host_link.stop");
    }
    sys->running = false;
    sys->state = WS_LINK_DOWN;
    s_update_health(sys, WS_HEALTH_STOPPED, "stopped");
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
    const ws_host_link_t *sys = (const ws_host_link_t *)self;
    return (sys != NULL)
               ? sys->health
               : (ws_health_status_t){ .state = WS_HEALTH_FAILED, .detail = "NULL handle" };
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

const ws_isystem_t *ws_host_link_vtable(void)
{
    return &k_vtable;
}

ws_host_link_error_t ws_host_link_setup(ws_host_link_t *sys, const ws_host_link_cfg_t *cfg)
{
    if (sys == NULL || !s_cfg_valid(cfg) || sys->running) {
        return WS_ERR(ws_host_link_error_t, WS_HOST_LINK_BAD_CONFIG, WS_SEVERITY_RECOVERABLE,
                      "invalid host_link config, or still running", "host_link.setup");
    }
    if (sys->cfg.bus != cfg->bus && ws_queue_is_attached(sys->cfg.bus, &sys->event_queue)) {
        return WS_ERR(ws_host_link_error_t, WS_HOST_LINK_BAD_CONFIG, WS_SEVERITY_RECOVERABLE,
                      "host_link is attached to another bus", "host_link.setup");
    }
    /* Leave the rest alone: the bus may still point at the queue. */
    sys->vtable = &k_vtable;
    sys->cfg = *cfg;
    sys->initialized = false;
    sys->health = (ws_health_status_t){ .state = WS_HEALTH_STOPPED, .detail = "uninitialized" };
    return WS_ERR_OK(ws_host_link_error_t);
}

ws_link_state_t ws_host_link_state(const ws_host_link_t *sys)
{
    return (sys != NULL) ? sys->state : WS_LINK_DOWN;
}

ws_host_link_error_t ws_host_link_step(ws_host_link_t *sys)
{
    if (sys == NULL || !sys->running) {
        return WS_ERR(ws_host_link_error_t, WS_HOST_LINK_NOT_RUNNING, WS_SEVERITY_RECOVERABLE,
                      "host_link not running", "host_link.step");
    }
    s_receive(sys);

    /* Read the clock after that: it must not lie before last_heard_ms. */
    const ws_time_ms_t now_ms = s_now_ms(sys);
    const bool silent = (uint32_t)(now_ms - sys->last_heard_ms) >= sys->cfg.timeout_ms;
    const bool run_active = sys->cfg.source.run_active();
    if (sys->state == WS_LINK_UP && silent) {
        s_set_state(sys, run_active ? WS_LINK_LOST : WS_LINK_DOWN, now_ms);
        sys->status_todo = 0u;
    } else if (sys->state == WS_LINK_LOST && !run_active) {
        s_set_state(sys, WS_LINK_DOWN, now_ms);
    }

    bool stuck = false; /* an event, which must not be skipped, finds no room */
    if (sys->state == WS_LINK_UP) {
        if (s_send_events(sys, now_ms)) {
            s_send_status(sys);
            s_send_due(sys, now_ms);
        } else {
            stuck = (uint32_t)(now_ms - sys->waiting_since_ms) >= sys->cfg.timeout_ms;
        }
    }
    if (sys->state == WS_LINK_LOST) {
        s_update_health(sys, WS_HEALTH_DEGRADED, "LINK_LOST: the computer is silent during a run");
    } else if (stuck) {
        s_update_health(sys, WS_HEALTH_DEGRADED, "TX_TIMEOUT: the line takes no data");
    } else {
        s_update_health(sys, WS_HEALTH_HEALTHY, "ready");
    }
    return WS_ERR_OK(ws_host_link_error_t);
}
