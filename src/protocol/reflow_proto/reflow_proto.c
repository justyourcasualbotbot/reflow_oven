/**
 * @file reflow_proto.c
 * @brief Framing and the message table of the host link.
 */
#include <reflow_proto.h>

/* ---------------------------------------------------------------------------
 * The message table: every field that is sent, in wire order.
 * --------------------------------------------------------------------------- */

typedef enum {
    FIELD_U8 = 0,
    FIELD_16,
    FIELD_32,
    FIELD_TEXT, /**< char[size], sent in full, zeros after the text. */
    FIELD_COMMAND, /**< const char *, sent as the number of that message. */
    FIELD_SYSTEM, /**< const char *, sent as the number of that endpoint. */
} field_kind_t;

typedef struct {
    uint8_t offset;
    uint8_t kind; /**< field_kind_t */
    uint8_t size; /**< In the struct. */
} field_t;

typedef struct {
    const char *name;
    const field_t *fields;
    int16_t actor; /**< Offset of its ws_actor_t, or -1. */
    uint8_t type;
    uint8_t field_count;
    uint8_t size; /**< sizeof the struct. */
} message_t;

#define FIELD(s, member, k)                                                                        \
    {                                                                                              \
        offsetof(s, member), (k), sizeof(((s *)NULL)->member)                                      \
    }
#define U8(s, member) FIELD(s, member, FIELD_U8)
#define I16(s, member) FIELD(s, member, FIELD_16)
#define I32(s, member) FIELD(s, member, FIELD_32)
#define TEXT(s, member) FIELD(s, member, FIELD_TEXT)
#define ACTOR(s, member) U8(s, member.role), U8(s, member.account_id)

static const field_t k_ack[] = { U8(ws_proto_ack_t, type) };

static const field_t k_get_status[] = { ACTOR(ws_proto_get_status_t, actor) };

static const field_t k_device_info[] = {
    U8(ws_proto_device_info_t, protocol),
    TEXT(ws_proto_device_info_t, firmware),
    TEXT(ws_proto_device_info_t, board),
    TEXT(ws_proto_device_info_t, reset_cause),
};

static const field_t k_telemetry[] = {
    I32(ws_proto_telemetry_t, temp_centi_c),
    I32(ws_proto_telemetry_t, raw_centi_c),
    I32(ws_proto_telemetry_t, internal_centi_c),
    I32(ws_proto_telemetry_t, setpoint_centi_c),
    I32(ws_proto_telemetry_t, target_centi_c),
    I32(ws_proto_telemetry_t, peak_centi_c),
    I32(ws_proto_telemetry_t, run_ms),
    I16(ws_proto_telemetry_t, fault_mask),
    I16(ws_proto_telemetry_t, latched_mask),
    I16(ws_proto_telemetry_t, duty_permille),
    I16(ws_proto_telemetry_t, bad_frames),
    I16(ws_proto_telemetry_t, rx_lost),
    U8(ws_proto_telemetry_t, validity),
    U8(ws_proto_telemetry_t, flags),
    U8(ws_proto_telemetry_t, phase),
    U8(ws_proto_telemetry_t, profile_id),
    U8(ws_proto_telemetry_t, selected_id),
    U8(ws_proto_telemetry_t, segment_index),
    U8(ws_proto_telemetry_t, temp_health),
    U8(ws_proto_telemetry_t, safety_health),
    U8(ws_proto_telemetry_t, oven_health),
};

#define GAINS(s, member) I32(s, member.kp_milli), I32(s, member.ki_milli), I32(s, member.kd_milli)
#define LIMITS(s, member)                                                                          \
    I32(s, member.max_temp_centi_c), I32(s, member.max_runaway_slope_centi_c_per_min),             \
        I32(s, member.sensor_stale_timeout_ms)

static const field_t k_settings[] = {
    GAINS(ws_proto_settings_t, gains),
    LIMITS(ws_proto_settings_t, limits),
    I32(ws_proto_settings_t, cal_offset_centi_c),
    I32(ws_proto_settings_t, max_target_centi_c),
    I16(ws_proto_settings_t, max_ramp_centi_c_per_s),
    I16(ws_proto_settings_t, window_ms),
    U8(ws_proto_settings_t, usable_profiles),
};

/* All eight segments are always sent, so a profile has one fixed size. */
#define SEGMENT(s, member)                                                                         \
    U8(s, member.phase), I32(s, member.target_centi_c), I16(s, member.ramp_centi_c_per_s),         \
        I16(s, member.hold_s)
_Static_assert(WS_PROFILE_MAX_SEGMENTS == 8u, "PROFILE below lists eight segments");

static const field_t k_profile[] = {
    U8(ws_profile_t, id),
    U8(ws_profile_t, segment_count),
    TEXT(ws_profile_t, name),
    SEGMENT(ws_profile_t, segments[0]),
    SEGMENT(ws_profile_t, segments[1]),
    SEGMENT(ws_profile_t, segments[2]),
    SEGMENT(ws_profile_t, segments[3]),
    SEGMENT(ws_profile_t, segments[4]),
    SEGMENT(ws_profile_t, segments[5]),
    SEGMENT(ws_profile_t, segments[6]),
    SEGMENT(ws_profile_t, segments[7]),
};

static const field_t k_save_profile[] = {
    ACTOR(ws_save_profile_cmd_t, actor),
    U8(ws_save_profile_cmd_t, profile.id),
    U8(ws_save_profile_cmd_t, profile.segment_count),
    TEXT(ws_save_profile_cmd_t, profile.name),
    SEGMENT(ws_save_profile_cmd_t, profile.segments[0]),
    SEGMENT(ws_save_profile_cmd_t, profile.segments[1]),
    SEGMENT(ws_save_profile_cmd_t, profile.segments[2]),
    SEGMENT(ws_save_profile_cmd_t, profile.segments[3]),
    SEGMENT(ws_save_profile_cmd_t, profile.segments[4]),
    SEGMENT(ws_save_profile_cmd_t, profile.segments[5]),
    SEGMENT(ws_save_profile_cmd_t, profile.segments[6]),
    SEGMENT(ws_save_profile_cmd_t, profile.segments[7]),
};

static const field_t k_profile_cmd[] = {
    U8(ws_profile_cmd_t, profile_id),
    U8(ws_profile_cmd_t, tuning),
    ACTOR(ws_profile_cmd_t, actor),
};

static const field_t k_abort_run[] = { ACTOR(ws_abort_run_cmd_t, actor) };

static const field_t k_override[] = {
    I32(ws_override_setpoint_cmd_t, target_centi_c),
    U8(ws_override_setpoint_cmd_t, clear),
    ACTOR(ws_override_setpoint_cmd_t, actor),
};

static const field_t k_fault_cmd[] = {
    I16(ws_fault_cmd_t, fault_code),
    ACTOR(ws_fault_cmd_t, actor),
};

static const field_t k_set_control[] = {
    GAINS(ws_set_control_settings_cmd_t, gains),
    I16(ws_set_control_settings_cmd_t, window_ms),
    ACTOR(ws_set_control_settings_cmd_t, actor),
};

static const field_t k_set_limits[] = {
    LIMITS(ws_set_safety_limits_cmd_t, limits),
    ACTOR(ws_set_safety_limits_cmd_t, actor),
};

static const field_t k_set_cal[] = {
    I32(ws_set_temp_cal_cmd_t, cal_offset_centi_c),
    ACTOR(ws_set_temp_cal_cmd_t, actor),
};

static const field_t k_run_started[] = {
    U8(ws_run_started_msg_t, profile_id),     U8(ws_run_started_msg_t, segment_count),
    ACTOR(ws_run_started_msg_t, actor),       U8(ws_run_started_msg_t, tuning),
    I32(ws_run_started_msg_t, start_centi_c), I32(ws_run_started_msg_t, event_time_ms),
};

static const field_t k_phase_changed[] = {
    U8(ws_phase_changed_msg_t, profile_id),     U8(ws_phase_changed_msg_t, segment_index),
    U8(ws_phase_changed_msg_t, phase),          I32(ws_phase_changed_msg_t, target_centi_c),
    I32(ws_phase_changed_msg_t, event_time_ms),
};

static const field_t k_run_completed[] = {
    U8(ws_run_completed_msg_t, profile_id),
    I32(ws_run_completed_msg_t, peak_centi_c),
    I32(ws_run_completed_msg_t, duration_ms),
    I32(ws_run_completed_msg_t, event_time_ms),
};

static const field_t k_run_aborted[] = {
    U8(ws_run_aborted_msg_t, profile_id),   U8(ws_run_aborted_msg_t, segment_index),
    ACTOR(ws_run_aborted_msg_t, actor),     U8(ws_run_aborted_msg_t, reason),
    I16(ws_run_aborted_msg_t, fault_code),  I32(ws_run_aborted_msg_t, temp_centi_c),
    I32(ws_run_aborted_msg_t, duration_ms), I32(ws_run_aborted_msg_t, event_time_ms),
};

static const field_t k_overridden[] = {
    U8(ws_setpoint_overridden_msg_t, profile_id), U8(ws_setpoint_overridden_msg_t, segment_index),
    U8(ws_setpoint_overridden_msg_t, active),     I32(ws_setpoint_overridden_msg_t, target_centi_c),
    ACTOR(ws_setpoint_overridden_msg_t, actor),   I32(ws_setpoint_overridden_msg_t, event_time_ms),
};

static const field_t k_profile_event[] = {
    U8(ws_profile_event_t, profile_id),
    ACTOR(ws_profile_event_t, actor),
    I32(ws_profile_event_t, event_time_ms),
};

static const field_t k_fault_event[] = {
    I16(ws_fault_event_t, fault_code),    U8(ws_fault_event_t, severity),
    U8(ws_fault_event_t, requires_reset), ACTOR(ws_fault_event_t, actor),
    I32(ws_fault_event_t, detail_value),  I32(ws_fault_event_t, event_time_ms),
};

static const field_t k_rejected[] = {
    FIELD(ws_command_rejected_msg_t, command, FIELD_COMMAND),
    U8(ws_command_rejected_msg_t, error),
    ACTOR(ws_command_rejected_msg_t, actor),
    I32(ws_command_rejected_msg_t, event_time_ms),
};

static const field_t k_control_changed[] = {
    GAINS(ws_control_settings_changed_msg_t, gains),
    I16(ws_control_settings_changed_msg_t, window_ms),
    ACTOR(ws_control_settings_changed_msg_t, actor),
    I32(ws_control_settings_changed_msg_t, event_time_ms),
};

static const field_t k_limits_changed[] = {
    LIMITS(ws_safety_limits_changed_msg_t, limits),
    ACTOR(ws_safety_limits_changed_msg_t, actor),
    I32(ws_safety_limits_changed_msg_t, event_time_ms),
};

static const field_t k_cal_changed[] = {
    I32(ws_temp_cal_changed_msg_t, cal_offset_centi_c),
    ACTOR(ws_temp_cal_changed_msg_t, actor),
    I32(ws_temp_cal_changed_msg_t, event_time_ms),
};

static const field_t k_health[] = {
    FIELD(ws_health_changed_msg_t, system_name, FIELD_SYSTEM),
    U8(ws_health_changed_msg_t, state),
    I32(ws_health_changed_msg_t, event_time_ms),
};

static const field_t k_link_status[] = {
    U8(ws_link_status_msg_t, state),
    I32(ws_link_status_msg_t, silent_ms),
    I32(ws_link_status_msg_t, event_time_ms),
};

#define MESSAGE(t, n, f, s, a)                                                                     \
    {                                                                                              \
        (n), (f), (a), (t), sizeof(f) / sizeof((f)[0]), sizeof(s)                                  \
    }
#define WITH_ACTOR(t, n, f, s) MESSAGE(t, n, f, s, (int16_t)offsetof(s, actor))
#define NO_ACTOR(t, n, f, s) MESSAGE(t, n, f, s, -1)

static const message_t k_messages[] = {
    { "KeepAlive", NULL, -1, WS_PROTO_KEEP_ALIVE, 0u, 0u },
    NO_ACTOR(WS_PROTO_ACK, "Ack", k_ack, ws_proto_ack_t),
    WITH_ACTOR(WS_PROTO_GET_STATUS, "GetStatus", k_get_status, ws_proto_get_status_t),
    NO_ACTOR(WS_PROTO_DEVICE_INFO, "DeviceInfo", k_device_info, ws_proto_device_info_t),
    NO_ACTOR(WS_PROTO_TELEMETRY, "Telemetry", k_telemetry, ws_proto_telemetry_t),
    NO_ACTOR(WS_PROTO_SETTINGS, "Settings", k_settings, ws_proto_settings_t),
    NO_ACTOR(WS_PROTO_PROFILE, "Profile", k_profile, ws_profile_t),

    WITH_ACTOR(WS_PROTO_START_RUN, WS_CMD_START_RUN, k_profile_cmd, ws_profile_cmd_t),
    WITH_ACTOR(WS_PROTO_ABORT_RUN, WS_CMD_ABORT_RUN, k_abort_run, ws_abort_run_cmd_t),
    WITH_ACTOR(WS_PROTO_SELECT_PROFILE, WS_CMD_SELECT_PROFILE, k_profile_cmd, ws_profile_cmd_t),
    WITH_ACTOR(WS_PROTO_SAVE_PROFILE, WS_CMD_SAVE_PROFILE, k_save_profile, ws_save_profile_cmd_t),
    WITH_ACTOR(WS_PROTO_OVERRIDE_SETPOINT, WS_CMD_OVERRIDE_SETPOINT, k_override,
               ws_override_setpoint_cmd_t),
    WITH_ACTOR(WS_PROTO_CLEAR_FAULT, WS_CMD_CLEAR_FAULT, k_fault_cmd, ws_fault_cmd_t),
    WITH_ACTOR(WS_PROTO_RESET_FAULT, WS_CMD_RESET_FAULT, k_fault_cmd, ws_fault_cmd_t),
    WITH_ACTOR(WS_PROTO_SET_CONTROL_SETTINGS, WS_CMD_SET_CONTROL_SETTINGS, k_set_control,
               ws_set_control_settings_cmd_t),
    WITH_ACTOR(WS_PROTO_SET_SAFETY_LIMITS, WS_CMD_SET_SAFETY_LIMITS, k_set_limits,
               ws_set_safety_limits_cmd_t),
    WITH_ACTOR(WS_PROTO_SET_TEMP_CAL, WS_CMD_SET_TEMP_CAL, k_set_cal, ws_set_temp_cal_cmd_t),

    WITH_ACTOR(WS_PROTO_RUN_STARTED, WS_EVT_RUN_STARTED, k_run_started, ws_run_started_msg_t),
    NO_ACTOR(WS_PROTO_PHASE_CHANGED, WS_EVT_PHASE_CHANGED, k_phase_changed, ws_phase_changed_msg_t),
    NO_ACTOR(WS_PROTO_RUN_COMPLETED, WS_EVT_RUN_COMPLETED, k_run_completed, ws_run_completed_msg_t),
    WITH_ACTOR(WS_PROTO_RUN_ABORTED, WS_EVT_RUN_ABORTED, k_run_aborted, ws_run_aborted_msg_t),
    WITH_ACTOR(WS_PROTO_SETPOINT_OVERRIDDEN, WS_EVT_SETPOINT_OVERRIDDEN, k_overridden,
               ws_setpoint_overridden_msg_t),
    WITH_ACTOR(WS_PROTO_PROFILE_SELECTED, WS_EVT_PROFILE_SELECTED, k_profile_event,
               ws_profile_event_t),
    WITH_ACTOR(WS_PROTO_PROFILE_SAVED, WS_EVT_PROFILE_SAVED, k_profile_event, ws_profile_event_t),
    WITH_ACTOR(WS_PROTO_FAULT_RAISED, WS_EVT_FAULT_RAISED, k_fault_event, ws_fault_event_t),
    WITH_ACTOR(WS_PROTO_FAULT_CLEARED, WS_EVT_FAULT_CLEARED, k_fault_event, ws_fault_event_t),
    WITH_ACTOR(WS_PROTO_COMMAND_REJECTED, WS_EVT_COMMAND_REJECTED, k_rejected,
               ws_command_rejected_msg_t),
    WITH_ACTOR(WS_PROTO_CONTROL_SETTINGS_CHANGED, WS_EVT_CONTROL_SETTINGS_CHANGED,
               k_control_changed, ws_control_settings_changed_msg_t),
    WITH_ACTOR(WS_PROTO_SAFETY_LIMITS_CHANGED, WS_EVT_SAFETY_LIMITS_CHANGED, k_limits_changed,
               ws_safety_limits_changed_msg_t),
    WITH_ACTOR(WS_PROTO_TEMP_CAL_CHANGED, WS_EVT_TEMP_CAL_CHANGED, k_cal_changed,
               ws_temp_cal_changed_msg_t),
    NO_ACTOR(WS_PROTO_HEALTH_CHANGED, WS_EVT_HEALTH_CHANGED, k_health, ws_health_changed_msg_t),
    NO_ACTOR(WS_PROTO_LINK_STATUS_CHANGED, WS_EVT_LINK_STATUS_CHANGED, k_link_status,
             ws_link_status_msg_t),
};

static const char *const k_endpoints[] = {
    [WS_PROTO_ANYONE] = "unknown",
    [WS_PROTO_HOST] = "host",
    [WS_PROTO_TEMP_SAMPLING] = "temp_sampling",
    [WS_PROTO_SAFETY_MONITOR] = "safety_monitor",
    [WS_PROTO_OVEN_CONTROL] = "oven_control",
    [WS_PROTO_HOST_LINK] = "host_link",
};

#define COUNT(a) (sizeof(a) / sizeof((a)[0]))

static const message_t *s_find(uint8_t type)
{
    for (size_t i = 0u; i < COUNT(k_messages); ++i) {
        if (k_messages[i].type == type) {
            return &k_messages[i];
        }
    }
    return NULL;
}

static bool s_same(const char *a, const char *b)
{
    while (*a != '\0' && *a == *b) {
        a += 1;
        b += 1;
    }
    return *a == *b;
}

const char *ws_proto_type_name(uint8_t type)
{
    const message_t *m = s_find(type);
    return (m != NULL) ? m->name : "unknown";
}

uint8_t ws_proto_type_id(const char *name)
{
    for (size_t i = 0u; name != NULL && i < COUNT(k_messages); ++i) {
        if (s_same(k_messages[i].name, name)) {
            return k_messages[i].type;
        }
    }
    return WS_PROTO_NONE;
}

const char *ws_proto_endpoint_name(uint8_t endpoint)
{
    return k_endpoints[(endpoint < COUNT(k_endpoints)) ? endpoint : (size_t)WS_PROTO_ANYONE];
}

uint8_t ws_proto_endpoint_id(const char *name)
{
    for (size_t i = 0u; name != NULL && i < COUNT(k_endpoints); ++i) {
        if (s_same(k_endpoints[i], name)) {
            return (uint8_t)i;
        }
    }
    return WS_PROTO_ANYONE;
}

bool ws_proto_is_command(uint8_t type)
{
    return type >= WS_PROTO_START_RUN && type < WS_PROTO_RUN_STARTED && s_find(type) != NULL;
}

size_t ws_proto_message_size(uint8_t type)
{
    const message_t *m = s_find(type);
    return (m != NULL) ? m->size : 0u;
}

const ws_actor_t *ws_proto_actor(uint8_t type, const ws_proto_message_t *message)
{
    const message_t *m = s_find(type);
    if (m == NULL || m->actor < 0 || message == NULL) {
        return NULL;
    }
    /* ws_actor_t is two bytes, so it is aligned wherever it lies. */
    return (const ws_actor_t *)((const uint8_t *)message + m->actor);
}

/* ---------------------------------------------------------------------------
 * Payload fields.
 * --------------------------------------------------------------------------- */

static void s_copy(void *dst, const void *src, size_t len)
{
    uint8_t *d = (uint8_t *)dst;
    const uint8_t *s = (const uint8_t *)src;
    for (size_t i = 0u; i < len; ++i) {
        d[i] = s[i];
    }
}

static size_t s_put(uint8_t *out, uint32_t value, size_t bytes)
{
    for (size_t i = 0u; i < bytes; ++i) {
        out[i] = (uint8_t)(value >> (8u * i));
    }
    return bytes;
}

static uint32_t s_get(const uint8_t *in, size_t bytes)
{
    uint32_t value = 0u;
    for (size_t i = 0u; i < bytes; ++i) {
        value |= (uint32_t)in[i] << (8u * i);
    }
    return value;
}

static size_t s_wire_size(const field_t *f)
{
    switch ((field_kind_t)f->kind) {
    case FIELD_16:
        return 2u;
    case FIELD_32:
        return 4u;
    case FIELD_TEXT:
        return f->size;
    case FIELD_U8:
    case FIELD_COMMAND:
    case FIELD_SYSTEM:
    default:
        return 1u;
    }
}

static size_t s_payload_size(const message_t *m)
{
    size_t n = 0u;
    for (uint8_t i = 0u; i < m->field_count; ++i) {
        n += s_wire_size(&m->fields[i]);
    }
    return n;
}

static size_t s_put_field(const field_t *f, const uint8_t *member, uint8_t *out)
{
    uint16_t v16 = 0u;
    uint32_t v32 = 0u;
    const char *name = NULL;
    bool ended = false;
    switch ((field_kind_t)f->kind) {
    case FIELD_16:
        s_copy(&v16, member, sizeof(v16));
        return s_put(out, v16, 2u);
    case FIELD_32:
        s_copy(&v32, member, sizeof(v32));
        return s_put(out, v32, 4u);
    case FIELD_TEXT:
        for (size_t i = 0u; i < f->size; ++i) {
            ended = ended || member[i] == 0u || i + 1u == f->size;
            out[i] = ended ? 0u : member[i];
        }
        return f->size;
    case FIELD_COMMAND:
        s_copy(&name, member, sizeof(name));
        return s_put(out, ws_proto_type_id(name), 1u);
    case FIELD_SYSTEM:
        s_copy(&name, member, sizeof(name));
        return s_put(out, ws_proto_endpoint_id(name), 1u);
    case FIELD_U8:
    default:
        return s_put(out, member[0], 1u);
    }
}

static bool s_get_field(const field_t *f, const uint8_t *in, uint8_t *member)
{
    const uint16_t v16 = (uint16_t)s_get(in, 2u * (size_t)(f->kind == FIELD_16));
    const uint32_t v32 = s_get(in, 4u * (size_t)(f->kind == FIELD_32));
    const char *name = NULL;
    size_t i = 0u;
    switch ((field_kind_t)f->kind) {
    case FIELD_16:
        s_copy(member, &v16, sizeof(v16));
        return true;
    case FIELD_32:
        s_copy(member, &v32, sizeof(v32));
        return true;
    case FIELD_TEXT:
        while (i < f->size && in[i] >= 0x20u && in[i] <= 0x7Eu) {
            member[i] = in[i];
            i += 1u;
        }
        if (i >= f->size || in[i] != 0u) {
            return false; /* no end, or something that is not printable */
        }
        for (; i < f->size; ++i) {
            member[i] = 0u;
        }
        return true;
    case FIELD_COMMAND:
        name = ws_proto_type_name(in[0]);
        s_copy(member, &name, sizeof(name));
        return true;
    case FIELD_SYSTEM:
        name = ws_proto_endpoint_name(in[0]);
        s_copy(member, &name, sizeof(name));
        return true;
    case FIELD_U8:
    default:
        member[0] = in[0];
        return true;
    }
}

bool ws_proto_decode(const ws_proto_frame_t *frame, ws_proto_message_t *message)
{
    const message_t *m = (frame != NULL) ? s_find(frame->header.type) : NULL;
    if (m == NULL || message == NULL || frame->length != s_payload_size(m)) {
        return false;
    }
    uint8_t *dst = (uint8_t *)message;
    for (size_t i = 0u; i < sizeof(*message); ++i) {
        dst[i] = 0u; /* reserved members and padding */
    }
    const uint8_t *in = frame->payload;
    for (uint8_t i = 0u; i < m->field_count; ++i) {
        if (!s_get_field(&m->fields[i], in, dst + m->fields[i].offset)) {
            return false;
        }
        in += s_wire_size(&m->fields[i]);
    }
    return true;
}

/* ---------------------------------------------------------------------------
 * Frames.
 * --------------------------------------------------------------------------- */

uint16_t ws_proto_crc16(const uint8_t *data, size_t len)
{
    uint16_t crc = 0xFFFFu;
    for (size_t i = 0u; i < len; ++i) {
        crc = (uint16_t)(crc ^ (uint16_t)((uint16_t)data[i] << 8));
        for (int bit = 0; bit < 8; ++bit) {
            const bool top = (crc & 0x8000u) != 0u;
            crc = (uint16_t)(crc << 1);
            crc = top ? (uint16_t)(crc ^ 0x1021u) : crc;
        }
    }
    return crc;
}

/** COBS: each zero becomes the distance to the next one. Writes len + 1 + len / 254 bytes. */
static size_t s_cobs_encode(const uint8_t *in, size_t len, uint8_t *out)
{
    size_t code_at = 0u;
    size_t n = 1u;
    uint8_t code = 1u;
    for (size_t i = 0u; i < len; ++i) {
        if (in[i] != 0u) {
            out[n] = in[i];
            n += 1u;
            code += 1u;
        }
        if (in[i] == 0u || code == 0xFFu) {
            out[code_at] = code;
            code_at = n;
            n += 1u;
            code = 1u;
        }
    }
    out[code_at] = code;
    return n;
}

/** Returns the decoded length, or 0 if it is not valid COBS or does not fit. */
static size_t s_cobs_decode(const uint8_t *in, size_t len, uint8_t *out, size_t cap)
{
    size_t n = 0u;
    size_t i = 0u;
    while (i < len) {
        const uint8_t code = in[i];
        if (code == 0u || i + code > len) {
            return 0u;
        }
        for (size_t k = 1u; k < code; ++k) {
            if (n >= cap) {
                return 0u;
            }
            out[n] = in[i + k];
            n += 1u;
        }
        i += code;
        if (code != 0xFFu && i < len) {
            if (n >= cap) {
                return 0u;
            }
            out[n] = 0u;
            n += 1u;
        }
    }
    return n;
}

#define RAW_MAX (WS_PROTO_HEADER_SIZE + WS_PROTO_MAX_PAYLOAD + 2u)
_Static_assert(RAW_MAX < 254u, "WS_PROTO_MAX_FRAME counts one COBS byte");

size_t ws_proto_encode(const ws_proto_header_t *header, const void *message, uint8_t *out,
                       size_t cap)
{
    const message_t *m = (header != NULL) ? s_find(header->type) : NULL;
    if (m == NULL || out == NULL || (message == NULL && m->field_count > 0u)) {
        return 0u;
    }
    const size_t payload = s_payload_size(m);
    const size_t total = WS_PROTO_HEADER_SIZE + payload + 2u;
    if (payload > WS_PROTO_MAX_PAYLOAD || cap < total + 3u) {
        return 0u;
    }
    uint8_t raw[RAW_MAX];
    raw[0] = WS_PROTO_VERSION;
    raw[1] = header->type;
    raw[2] = header->source;
    raw[3] = header->target;
    raw[4] = header->flags;
    raw[5] = (uint8_t)payload;
    (void)s_put(&raw[6], header->sequence, 2u);
    (void)s_put(&raw[8], header->correlation_id, 4u);
    size_t n = 12u + s_put(&raw[12], header->time_ms, 4u);
    for (uint8_t i = 0u; i < m->field_count; ++i) {
        n += s_put_field(&m->fields[i], (const uint8_t *)message + m->fields[i].offset, &raw[n]);
    }
    n += s_put(&raw[n], ws_proto_crc16(raw, n), 2u);

    out[0] = 0u;
    const size_t encoded = s_cobs_encode(raw, n, &out[1]);
    out[1u + encoded] = 0u;
    return encoded + 2u;
}

static ws_proto_rx_result_t s_read_frame(const uint8_t *in, size_t len, ws_proto_frame_t *out)
{
    uint8_t raw[RAW_MAX];
    const size_t n = s_cobs_decode(in, len, raw, sizeof(raw));
    if (n < WS_PROTO_HEADER_SIZE + 2u) {
        return WS_PROTO_RX_MALFORMED;
    }
    if (s_get(&raw[n - 2u], 2u) != ws_proto_crc16(raw, n - 2u)) {
        /* Text is not a damaged frame. Only the version byte can tell. */
        return (raw[0] == WS_PROTO_VERSION) ? WS_PROTO_RX_CRC_MISMATCH : WS_PROTO_RX_MALFORMED;
    }
    const size_t payload = n - WS_PROTO_HEADER_SIZE - 2u;
    if (raw[0] != WS_PROTO_VERSION || raw[5] != payload) {
        return WS_PROTO_RX_MALFORMED;
    }
    out->header = (ws_proto_header_t){
        .type = raw[1],
        .source = raw[2],
        .target = raw[3],
        .flags = raw[4],
        .sequence = (uint16_t)s_get(&raw[6], 2u),
        .correlation_id = s_get(&raw[8], 4u),
        .time_ms = s_get(&raw[12], 4u),
    };
    out->length = (uint8_t)payload;
    s_copy(out->payload, &raw[WS_PROTO_HEADER_SIZE], payload);
    return WS_PROTO_RX_FRAME;
}

ws_proto_rx_result_t ws_proto_rx_push(ws_proto_rx_t *rx, uint8_t byte, ws_proto_frame_t *out)
{
    if (rx == NULL || out == NULL) {
        return WS_PROTO_RX_NOTHING;
    }
    if (byte != 0u) {
        if (rx->len < sizeof(rx->buf)) {
            rx->buf[rx->len] = byte;
            rx->len += 1u;
        } else {
            rx->too_long = true; /* wait for the next zero */
        }
        return WS_PROTO_RX_NOTHING;
    }
    const size_t len = rx->len;
    const bool too_long = rx->too_long;
    rx->len = 0u;
    rx->too_long = false;
    if (len == 0u) {
        return WS_PROTO_RX_NOTHING; /* the zeros between two frames */
    }
    return too_long ? WS_PROTO_RX_MALFORMED : s_read_frame(rx->buf, len, out);
}
