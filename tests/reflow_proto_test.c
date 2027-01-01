/**
 * @file reflow_proto_test.c
 * @brief The wire format: every message, every kind of damage, and text on the same line.
 */
#include <stdio.h>
#include <string.h>

#include <reflow_proto.h>
#include <unity.h>

#include "link_host.h"

/* memcpy() and memset(), which the analysis of this project does not accept. */
static void s_copy(void *dst, const void *src, size_t len)
{
    for (size_t i = 0u; i < len; ++i) {
        ((uint8_t *)dst)[i] = ((const uint8_t *)src)[i];
    }
}

static void s_fill(void *dst, int value, size_t len)
{
    for (size_t i = 0u; i < len; ++i) {
        ((uint8_t *)dst)[i] = (uint8_t)value;
    }
}

void setUp(void)
{
}

void tearDown(void)
{
}

/* Payload bytes, and bytes of the struct that are not sent (reserved members and padding). A new
 * member that is missing from the table in reflow_proto.c shows up here. */
typedef struct {
    uint8_t type;
    uint8_t sent;
    uint8_t not_sent;
} expected_t;

static const expected_t k_expected[] = {
    { WS_PROTO_KEEP_ALIVE, 0u, 0u },
    { WS_PROTO_ACK, 1u, 0u },
    { WS_PROTO_GET_STATUS, 2u, 0u },
    { WS_PROTO_DEVICE_INFO, 77u, 0u },
    { WS_PROTO_TELEMETRY, 47u, 1u },
    { WS_PROTO_SETTINGS, 37u, 3u },
    { WS_PROTO_PROFILE, 90u, 26u },
    { WS_PROTO_START_RUN, 4u, 0u },
    { WS_PROTO_ABORT_RUN, 2u, 0u },
    { WS_PROTO_SELECT_PROFILE, 4u, 0u },
    { WS_PROTO_SAVE_PROFILE, 92u, 28u },
    { WS_PROTO_OVERRIDE_SETPOINT, 7u, 1u },
    { WS_PROTO_CLEAR_FAULT, 4u, 0u },
    { WS_PROTO_RESET_FAULT, 4u, 0u },
    { WS_PROTO_SET_CONTROL_SETTINGS, 16u, 0u },
    { WS_PROTO_SET_SAFETY_LIMITS, 14u, 2u },
    { WS_PROTO_SET_TEMP_CAL, 6u, 2u },
    { WS_PROTO_RUN_STARTED, 13u, 3u },
    { WS_PROTO_PHASE_CHANGED, 11u, 1u },
    { WS_PROTO_RUN_COMPLETED, 13u, 3u },
    { WS_PROTO_RUN_ABORTED, 19u, 1u },
    { WS_PROTO_SETPOINT_OVERRIDDEN, 13u, 3u },
    { WS_PROTO_PROFILE_SELECTED, 7u, 1u },
    { WS_PROTO_PROFILE_SAVED, 7u, 1u },
    { WS_PROTO_FAULT_RAISED, 14u, 2u },
    { WS_PROTO_FAULT_CLEARED, 14u, 2u },
    { WS_PROTO_CONTROL_SETTINGS_CHANGED, 20u, 0u },
    { WS_PROTO_SAFETY_LIMITS_CHANGED, 18u, 2u },
    { WS_PROTO_TEMP_CAL_CHANGED, 10u, 2u },
    { WS_PROTO_LINK_STATUS_CHANGED, 9u, 3u },
};
#define EXPECTED_COUNT (sizeof(k_expected) / sizeof(k_expected[0]))

/** Push bytes; returns the last result that was not NOTHING, and counts them all. */
static ws_proto_rx_result_t s_push(ws_proto_rx_t *rx, const uint8_t *bytes, size_t len,
                                   ws_proto_frame_t *frame, int *results)
{
    ws_proto_rx_result_t last = WS_PROTO_RX_NOTHING;
    for (size_t i = 0u; i < len; ++i) {
        const ws_proto_rx_result_t r = ws_proto_rx_push(rx, bytes[i], frame);
        if (r != WS_PROTO_RX_NOTHING) {
            last = r;
            *results += 1;
        }
    }
    return last;
}

static size_t s_start_run(uint8_t *out, size_t cap)
{
    const ws_proto_header_t h = {
        .type = WS_PROTO_START_RUN,
        .source = WS_PROTO_HOST,
        .target = WS_PROTO_OVEN_CONTROL,
        .flags = WS_PROTO_FLAG_EXPECTS_RESPONSE,
        .sequence = 0x0102u,
        .correlation_id = 0xA1B2C3D4u,
        .time_ms = 1000u,
    };
    const ws_profile_cmd_t cmd = {
        .profile_id = WS_PROFILE_ID_SAC305,
        .actor = { .role = WS_ROLE_OPERATOR, .account_id = 7u },
    };
    return ws_proto_encode(&h, &cmd, out, cap);
}

static void test_crc_matches_the_published_check_value(void)
{
    TEST_ASSERT_EQUAL_HEX16(0x29B1u, ws_proto_crc16((const uint8_t *)"123456789", 9u));
    TEST_ASSERT_EQUAL_HEX16(0xFFFFu, ws_proto_crc16(NULL, 0u));
}

/** These bytes are the contract with other programs. If this fails, raise WS_PROTO_VERSION. */
static void test_the_bytes_on_the_wire(void)
{
    static const uint8_t k_raw[] = {
        0x01, 0x20, 0x01, 0x04, 0x01, 0x04, 0x02, 0x01,
        0xD4, 0xC3, 0xB2, 0xA1, 0xE8, 0x03, 0x00, 0x00, /* header */
        0x01, 0x00, 0x01, 0x07, /* profile 1, no tuning, operator, account 7 */
    };
    const uint16_t crc = ws_proto_crc16(k_raw, sizeof(k_raw));
    const uint8_t expected[] = {
        0x00, 0x0F, 0x01, 0x20, 0x01, 0x04, 0x01,         0x04,
        0x02, 0x01, 0xD4, 0xC3, 0xB2, 0xA1, 0xE8,         0x03,
        0x01, 0x02, 0x01, 0x05, 0x01, 0x07, (uint8_t)crc, (uint8_t)(crc >> 8),
        0x00,
    };
    uint8_t out[WS_PROTO_MAX_FRAME];
    TEST_ASSERT_EQUAL_size_t(sizeof(expected), s_start_run(out, sizeof(out)));
    TEST_ASSERT_EQUAL_HEX8_ARRAY(expected, out, sizeof(expected));
}

static void test_every_field_of_every_message_arrives(void)
{
    for (size_t k = 0u; k < EXPECTED_COUNT; ++k) {
        const expected_t *e = &k_expected[k];
        const char *name = ws_proto_type_name(e->type);
        const size_t size = ws_proto_message_size(e->type);
        ws_proto_message_t in;
        uint8_t *bytes = (uint8_t *)&in;
        for (size_t i = 0u; i < sizeof(in); ++i) {
            bytes[i] = (uint8_t)(0x21u + ((i * 7u) % 90u)); /* printable, and never zero */
        }
        const ws_proto_header_t h = {
            .type = e->type,
            .source = WS_PROTO_HOST_LINK,
            .target = WS_PROTO_HOST,
            .sequence = (uint16_t)(k + 1u),
            .correlation_id = 0xFF00FF00u + (uint32_t)k,
            .time_ms = 123456789u,
        };
        uint8_t wire[WS_PROTO_MAX_FRAME];
        const size_t len = ws_proto_encode(&h, &in, wire, sizeof(wire));
        TEST_ASSERT_GREATER_THAN_size_t_MESSAGE(0u, len, name);
        for (size_t i = 1u; i + 1u < len; ++i) {
            TEST_ASSERT_NOT_EQUAL_MESSAGE(0u, wire[i], name);
        }

        ws_proto_rx_t rx = { 0 };
        ws_proto_frame_t frame = { 0 };
        int results = 0;
        TEST_ASSERT_EQUAL_MESSAGE(WS_PROTO_RX_FRAME, s_push(&rx, wire, len, &frame, &results),
                                  name);
        TEST_ASSERT_EQUAL_INT_MESSAGE(1, results, name);
        TEST_ASSERT_EQUAL_MEMORY_MESSAGE(&h, &frame.header, sizeof(h), name);
        TEST_ASSERT_EQUAL_UINT8_MESSAGE(e->sent, frame.length, name);

        ws_proto_message_t out;
        TEST_ASSERT_TRUE_MESSAGE(ws_proto_decode(&frame, &out), name);
        size_t missing = 0u;
        for (size_t i = 0u; i < size; ++i) {
            const uint8_t got = ((const uint8_t *)&out)[i];
            if (got == 0u) {
                missing += 1u;
            } else {
                TEST_ASSERT_EQUAL_HEX8_MESSAGE(bytes[i], got, name);
            }
        }
        /* A text always ends with a zero, so its last character is cut. */
        const size_t texts = (e->type == WS_PROTO_DEVICE_INFO) ? 3u
                             : (e->type == WS_PROTO_PROFILE || e->type == WS_PROTO_SAVE_PROFILE)
                                 ? 1u
                                 : 0u;
        TEST_ASSERT_EQUAL_size_t_MESSAGE(e->not_sent + texts, missing, name);
    }
}

static void test_names_travel_as_numbers(void)
{
    uint8_t wire[WS_PROTO_MAX_FRAME];
    ws_proto_rx_t rx = { 0 };
    ws_proto_frame_t frame = { 0 };
    ws_proto_message_t out;
    int results = 0;

    const ws_command_rejected_msg_t rejected = {
        .command = WS_CMD_SAVE_PROFILE,
        .error = WS_OVEN_CONTROL_PROFILE_INVALID,
        .actor = { .role = WS_ROLE_ADMIN },
        .event_time_ms = 42u,
    };
    ws_proto_header_t h = { .type = WS_PROTO_COMMAND_REJECTED, .source = WS_PROTO_OVEN_CONTROL };
    size_t len = ws_proto_encode(&h, &rejected, wire, sizeof(wire));
    TEST_ASSERT_EQUAL(WS_PROTO_RX_FRAME, s_push(&rx, wire, len, &frame, &results));
    TEST_ASSERT_TRUE(ws_proto_decode(&frame, &out));
    TEST_ASSERT_EQUAL_STRING("SaveProfile", out.command_rejected.command);
    TEST_ASSERT_EQUAL_UINT8(WS_OVEN_CONTROL_PROFILE_INVALID, out.command_rejected.error);
    TEST_ASSERT_EQUAL_UINT8(WS_ROLE_ADMIN, out.command_rejected.actor.role);
    TEST_ASSERT_EQUAL_UINT32(42u, out.command_rejected.event_time_ms);

    const ws_health_changed_msg_t health = { .system_name = "gui",
                                             .state = 3u,
                                             .event_time_ms = 9u };
    h.type = WS_PROTO_HEALTH_CHANGED;
    len = ws_proto_encode(&h, &health, wire, sizeof(wire));
    TEST_ASSERT_EQUAL(WS_PROTO_RX_FRAME, s_push(&rx, wire, len, &frame, &results));
    TEST_ASSERT_TRUE(ws_proto_decode(&frame, &out));
    TEST_ASSERT_EQUAL_STRING("unknown", out.health_changed.system_name); /* has no number yet */
    TEST_ASSERT_EQUAL_UINT8(3u, out.health_changed.state);
    TEST_ASSERT_EQUAL_UINT32(9u, out.health_changed.event_time_ms);

    for (unsigned t = 1u; t < 256u; ++t) {
        if (strcmp(ws_proto_type_name((uint8_t)t), "unknown") != 0) {
            TEST_ASSERT_EQUAL_UINT(t, ws_proto_type_id(ws_proto_type_name((uint8_t)t)));
        }
    }
    TEST_ASSERT_EQUAL_UINT8(WS_PROTO_NONE, ws_proto_type_id(WS_EVT_TEMPERATURE_SAMPLED));
    TEST_ASSERT_EQUAL_UINT8(WS_PROTO_NONE, ws_proto_type_id(NULL));
    TEST_ASSERT_EQUAL_UINT8(WS_PROTO_SAFETY_MONITOR, ws_proto_endpoint_id("safety_monitor"));
    TEST_ASSERT_EQUAL_UINT8(WS_PROTO_ANYONE, ws_proto_endpoint_id("abort_button"));
    TEST_ASSERT_EQUAL_STRING("unknown", ws_proto_endpoint_name(200u));
}

static void test_only_commands_count_as_commands(void)
{
    for (unsigned t = 0u; t < 256u; ++t) {
        TEST_ASSERT_EQUAL_MESSAGE(t >= 0x20u && t <= 0x29u, ws_proto_is_command((uint8_t)t),
                                  ws_proto_type_name((uint8_t)t));
        ws_proto_message_t m = { 0 };
        if (ws_proto_is_command((uint8_t)t)) {
            TEST_ASSERT_NOT_NULL(ws_proto_actor((uint8_t)t, &m)); /* each says who asks */
        }
    }
    TEST_ASSERT_NULL(ws_proto_actor(WS_PROTO_START_RUN, NULL));
    ws_proto_message_t m = { 0 };
    TEST_ASSERT_NULL(ws_proto_actor(WS_PROTO_TELEMETRY, &m));
}

/** No single wrong byte, and no missing one, may turn into a frame that looks fine. */
static void test_damage_is_always_noticed(void)
{
    uint8_t good[WS_PROTO_MAX_FRAME];
    const size_t len = s_start_run(good, sizeof(good));
    for (size_t at = 1u; at + 1u < len; ++at) {
        for (unsigned value = 0u; value < 256u; ++value) {
            if (value == good[at]) {
                continue;
            }
            uint8_t bad[WS_PROTO_MAX_FRAME];
            s_copy(bad, good, len);
            bad[at] = (uint8_t)value;
            ws_proto_rx_t rx = { 0 };
            ws_proto_frame_t frame;
            int results = 0;
            for (size_t i = 0u; i < len; ++i) {
                const ws_proto_rx_result_t r = ws_proto_rx_push(&rx, bad[i], &frame);
                TEST_ASSERT_NOT_EQUAL(WS_PROTO_RX_FRAME, r);
                results += (r != WS_PROTO_RX_NOTHING) ? 1 : 0;
            }
            TEST_ASSERT_GREATER_THAN_INT(0, results);
            TEST_ASSERT_EQUAL(WS_PROTO_RX_FRAME, s_push(&rx, good, len, &frame, &results));
        }
        ws_proto_rx_t rx = { 0 };
        ws_proto_frame_t frame;
        int results = 0;
        (void)s_push(&rx, good, at, &frame, &results); /* the sender restarts in the middle */
        TEST_ASSERT_EQUAL(WS_PROTO_RX_FRAME, s_push(&rx, good, len, &frame, &results));
        TEST_ASSERT_EQUAL_INT((at > 1u) ? 2 : 1, results);
    }
}

static void test_a_flipped_payload_bit_is_a_crc_error(void)
{
    uint8_t wire[WS_PROTO_MAX_FRAME];
    const size_t len = s_start_run(wire, sizeof(wire));
    wire[11] ^= 0x10u; /* inside the correlation id */
    ws_proto_rx_t rx = { 0 };
    ws_proto_frame_t frame;
    int results = 0;
    TEST_ASSERT_EQUAL(WS_PROTO_RX_CRC_MISMATCH, s_push(&rx, wire, len, &frame, &results));
}

static void test_text_and_frames_share_the_line(void)
{
    static const char k_text[] = "sensing: t=1000ms tc=24.75C cjc=25.31C state=VALID\n";
    static char k_long[600];
    s_fill(k_long, 'x', sizeof(k_long));
    uint8_t wire[WS_PROTO_MAX_FRAME];
    const size_t len = s_start_run(wire, sizeof(wire));
    ws_proto_rx_t rx = { 0 };
    ws_proto_frame_t frame;
    int results = 0;
    TEST_ASSERT_EQUAL(WS_PROTO_RX_NOTHING,
                      s_push(&rx, (const uint8_t *)k_text, strlen(k_text), &frame, &results));
    TEST_ASSERT_EQUAL(WS_PROTO_RX_FRAME, s_push(&rx, wire, len, &frame, &results));
    TEST_ASSERT_EQUAL_INT(2, results); /* the text was malformed, the frame is fine */
    TEST_ASSERT_EQUAL(WS_PROTO_RX_NOTHING,
                      s_push(&rx, (const uint8_t *)k_long, sizeof(k_long), &frame, &results));
    TEST_ASSERT_EQUAL(WS_PROTO_RX_FRAME, s_push(&rx, wire, len, &frame, &results));
    TEST_ASSERT_EQUAL_INT(4, results);
    TEST_ASSERT_EQUAL(WS_PROTO_RX_FRAME, s_push(&rx, wire, len, &frame, &results));
    TEST_ASSERT_EQUAL_INT(5, results);
}

static void test_another_version_or_length_is_refused(void)
{
    /* Build the frame by hand, with a correct checksum, so only the field at hand is wrong. */
    for (int variant = 0; variant < 3; ++variant) {
        uint8_t raw[18] = {
            1u, WS_PROTO_KEEP_ALIVE, 1u, 1u, 1u, 0u, 1u, 1u, 1u, 1u, 1u, 1u, 1u, 1u, 1u, 1u
        };
        raw[0] = (variant == 1) ? 2u : 1u;
        raw[5] = (variant == 2) ? 3u : 0u;
        uint8_t wire[24];
        const size_t len = link_host_raw_frame(raw, 16u, wire);
        ws_proto_rx_t rx = { 0 };
        ws_proto_frame_t frame;
        int results = 0;
        TEST_ASSERT_EQUAL((variant == 0) ? WS_PROTO_RX_FRAME : WS_PROTO_RX_MALFORMED,
                          s_push(&rx, wire, len, &frame, &results));
    }
}

static void test_a_payload_must_fit_its_type(void)
{
    ws_proto_frame_t frame = { .header = { .type = WS_PROTO_ABORT_RUN }, .length = 2u };
    ws_proto_message_t m;
    TEST_ASSERT_TRUE(ws_proto_decode(&frame, &m));
    frame.length = 3u;
    TEST_ASSERT_FALSE(ws_proto_decode(&frame, &m));
    frame.length = 1u;
    TEST_ASSERT_FALSE(ws_proto_decode(&frame, &m));
    frame.header.type = 0x1Fu;
    frame.length = 0u;
    TEST_ASSERT_FALSE(ws_proto_decode(&frame, &m));
    TEST_ASSERT_FALSE(ws_proto_decode(NULL, &m));
    frame.header.type = WS_PROTO_KEEP_ALIVE;
    TEST_ASSERT_TRUE(ws_proto_decode(&frame, &m));
    TEST_ASSERT_FALSE(ws_proto_decode(&frame, NULL));
}

static void test_text_must_be_printable_and_end(void)
{
    ws_proto_frame_t frame = { .header = { .type = WS_PROTO_SAVE_PROFILE }, .length = 92u };
    ws_proto_message_t m;
    s_copy(&frame.payload[4], "Lead free", 9u);
    TEST_ASSERT_TRUE(ws_proto_decode(&frame, &m));
    TEST_ASSERT_EQUAL_STRING("Lead free", m.save_profile.profile.name);
    frame.payload[4 + 12] = 'x'; /* rubbish after the end does not get through */
    TEST_ASSERT_TRUE(ws_proto_decode(&frame, &m));
    TEST_ASSERT_EQUAL_UINT8(0u, m.save_profile.profile.name[12]);
    frame.payload[4 + 4] = '\n';
    TEST_ASSERT_FALSE(ws_proto_decode(&frame, &m));
    s_fill(&frame.payload[4], 'y', WS_PROFILE_NAME_SIZE);
    TEST_ASSERT_FALSE(ws_proto_decode(&frame, &m));
}

static void test_encode_refuses_what_it_cannot_send(void)
{
    uint8_t out[WS_PROTO_MAX_FRAME];
    ws_proto_header_t h = { .type = WS_PROTO_ABORT_RUN };
    const ws_abort_run_cmd_t cmd = { 0 };
    const size_t need = ws_proto_encode(&h, &cmd, out, sizeof(out));
    TEST_ASSERT_EQUAL_size_t(WS_PROTO_HEADER_SIZE + 2u + 2u + 3u, need);
    TEST_ASSERT_EQUAL_size_t(need, ws_proto_encode(&h, &cmd, out, need));
    TEST_ASSERT_EQUAL_size_t(0u, ws_proto_encode(&h, &cmd, out, need - 1u));
    TEST_ASSERT_EQUAL_size_t(0u, ws_proto_encode(&h, NULL, out, sizeof(out)));
    TEST_ASSERT_EQUAL_size_t(0u, ws_proto_encode(NULL, &cmd, out, sizeof(out)));
    TEST_ASSERT_EQUAL_size_t(0u, ws_proto_encode(&h, &cmd, NULL, sizeof(out)));
    h.type = WS_PROTO_NONE;
    TEST_ASSERT_EQUAL_size_t(0u, ws_proto_encode(&h, &cmd, out, sizeof(out)));
}

/** Noise of every kind: nothing crashes (this also runs under the sanitizers). */
static void test_noise_does_no_harm(void)
{
    uint32_t seed = 12345u;
    uint8_t good[WS_PROTO_MAX_FRAME];
    const size_t len = s_start_run(good, sizeof(good));
    ws_proto_rx_t rx = { 0 };
    ws_proto_frame_t frame;
    int frames = 0;
    for (int round = 0; round < 200000; ++round) {
        seed = seed * 1664525u + 1013904223u;
        uint8_t byte = (uint8_t)(seed >> 24);
        if ((seed & 0x0F00u) == 0u) {
            byte = 0u; /* more frame ends than chance would give */
        } else if ((seed & 0x1000u) != 0u) {
            byte = good[(seed >> 16) % len]; /* and bytes that could belong to a frame */
        }
        if (ws_proto_rx_push(&rx, byte, &frame) == WS_PROTO_RX_FRAME) {
            ws_proto_message_t m;
            (void)ws_proto_decode(&frame, &m);
            frames += 1;
        }
    }
    TEST_ASSERT_LESS_THAN_INT(3, frames); /* a 16-bit checksum lets one in 65536 through */
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_crc_matches_the_published_check_value);
    RUN_TEST(test_the_bytes_on_the_wire);
    RUN_TEST(test_every_field_of_every_message_arrives);
    RUN_TEST(test_names_travel_as_numbers);
    RUN_TEST(test_only_commands_count_as_commands);
    RUN_TEST(test_damage_is_always_noticed);
    RUN_TEST(test_a_flipped_payload_bit_is_a_crc_error);
    RUN_TEST(test_text_and_frames_share_the_line);
    RUN_TEST(test_another_version_or_length_is_refused);
    RUN_TEST(test_a_payload_must_fit_its_type);
    RUN_TEST(test_text_must_be_printable_and_end);
    RUN_TEST(test_encode_refuses_what_it_cannot_send);
    RUN_TEST(test_noise_does_no_harm);
    return UNITY_END();
}
