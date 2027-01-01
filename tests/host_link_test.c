/**
 * @file host_link_test.c
 * @brief host_link alone, between a fake line and a bus (P3.S3.T1).
 */
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include <unity.h>

#include <host_link.h>

#include "link_host.h"

static ws_bus_t s_bus;
static ws_host_link_t s_link;
static link_host_t s_host;
static uint64_t s_now_us;
static uint32_t s_tick_us; /**< Passes with every look at the clock. */

/* The line: what the computer sent, and how much the oven may send. */
static uint8_t s_in[4096];
static size_t s_in_len;
static size_t s_in_pos;
static uint32_t s_lost;
static size_t s_room; /**< Bytes the line still takes. */
static size_t s_sent_bytes;
static bool s_skip_telemetry; /**< No room for telemetry, as on a busy line. */

static bool s_run_active;
static bool s_ram_saved;

/* The systems behind the bus. */
static ws_queue_t s_oven;
WS_BUS_QUEUE_STORAGE(s_oven_storage, 8u, 128u);

static uint64_t s_now(void)
{
    s_now_us += s_tick_us;
    return s_now_us;
}

static size_t s_line_read(uint8_t *buf, size_t cap)
{
    size_t n = 0u;
    while (n < cap && s_in_pos < s_in_len) {
        buf[n] = s_in[s_in_pos];
        n += 1u;
        s_in_pos += 1u;
    }
    return n;
}

static bool s_line_send(const uint8_t *buf, size_t len)
{
    if (len > s_room || (s_skip_telemetry && buf[3] == WS_PROTO_TELEMETRY)) {
        return false;
    }
    s_room -= (s_room == SIZE_MAX) ? 0u : len;
    s_sent_bytes += len;
    link_host_receive(&s_host, buf, len);
    return true;
}

static uint32_t s_line_lost(void)
{
    const uint32_t lost = s_lost;
    s_lost = 0u;
    return lost;
}

static bool s_get_run_active(void)
{
    return s_run_active;
}

static void s_get_telemetry(ws_proto_telemetry_t *out)
{
    *out = (ws_proto_telemetry_t){ .temp_centi_c = (int32_t)(s_now_us / 1000u), .validity = 0u };
}

static void s_get_settings(ws_proto_settings_t *out)
{
    *out = (ws_proto_settings_t){ .window_ms = 2000u, .usable_profiles = 0x06u };
}

static bool s_get_profile(uint8_t id, ws_profile_t *out)
{
    if (id == WS_PROFILE_ID_RAM && !s_ram_saved) {
        return false;
    }
    *out = (ws_profile_t){ .id = id, .segment_count = 1u, .name = "P" };
    return true;
}

static ws_host_link_cfg_t s_cfg(void)
{
    return (ws_host_link_cfg_t){
        .bus = &s_bus,
        .now_us = s_now,
        .line = { .read = s_line_read, .send = s_line_send, .take_lost = s_line_lost },
        .source = { .run_active = s_get_run_active,
                    .telemetry = s_get_telemetry,
                    .settings = s_get_settings,
                    .profile = s_get_profile },
        .info = { .protocol = WS_PROTO_VERSION, .firmware = "1.2.3", .board = "test" },
        .timeout_ms = 3000u,
        .command_max_age_ms = 1000u,
        .telemetry_period_ms = 100u,
        .settings_period_ms = 1000u,
    };
}

static void s_from_host(const uint8_t *bytes, size_t len)
{
    if (s_in_pos == s_in_len) {
        s_in_pos = 0u;
        s_in_len = 0u;
    }
    TEST_ASSERT_LESS_OR_EQUAL_size_t(sizeof(s_in), s_in_len + len);
    TEST_ASSERT_TRUE(ws_copy_bytes(&s_in[s_in_len], sizeof(s_in) - s_in_len, bytes, len));
    s_in_len += len;
}

/** Returns the correlation id. */
static uint32_t s_host_sends(uint8_t type, const void *message)
{
    uint8_t wire[WS_PROTO_MAX_FRAME];
    const size_t len = link_host_frame(&s_host, type, message, wire);
    TEST_ASSERT_GREATER_THAN_size_t(0u, len);
    s_from_host(wire, len);
    return s_host.next_id;
}

static void s_step(void)
{
    TEST_ASSERT_TRUE(WS_OK(ws_host_link_step(&s_link)));
    s_now_us += 100000u;
}

static void s_connect(void)
{
    (void)s_host_sends(WS_PROTO_KEEP_ALIVE, NULL);
    s_step();
    TEST_ASSERT_EQUAL(WS_LINK_UP, ws_host_link_state(&s_link));
}

static void s_seconds(uint32_t seconds, bool keep_alive)
{
    for (uint32_t i = 0u; i < seconds * 10u; ++i) {
        if (keep_alive && i % 10u == 0u) {
            (void)s_host_sends(WS_PROTO_KEEP_ALIVE, NULL);
        }
        s_step();
    }
}

static void s_publish(const char *type, const void *payload, size_t len, uint32_t id)
{
    const ws_msg_header_t hdr = { .type = type, .source = "oven_control", .correlation_id = id };
    TEST_ASSERT_TRUE(WS_OK(ws_bus_publish(&s_bus, &hdr, payload, (uint16_t)len)));
}

static void s_empty_oven(void)
{
    s_oven.head = 0u;
    s_oven.count = 0u;
}

static const ws_command_rejected_msg_t *s_expect_rejected(uint32_t id, ws_host_link_err_t why)
{
    const link_host_item_t *item = link_host_next(&s_host, WS_PROTO_COMMAND_REJECTED);
    TEST_ASSERT_NOT_NULL(item);
    TEST_ASSERT_EQUAL_UINT32(id, item->header.correlation_id);
    TEST_ASSERT_EQUAL_UINT8(WS_PROTO_HOST_LINK, item->header.source);
    TEST_ASSERT_EQUAL_UINT8(why, item->message.command_rejected.error);
    return &item->message.command_rejected;
}

void setUp(void)
{
    static const ws_bus_cfg_t k_bus_cfg = { .max_subscribers = 4u, .now_us = s_now };
    s_now_us = 5000000u;
    s_tick_us = 0u;
    s_in_len = 0u;
    s_in_pos = 0u;
    s_lost = 0u;
    s_room = SIZE_MAX;
    s_sent_bytes = 0u;
    s_skip_telemetry = false;
    s_run_active = false;
    s_ram_saved = false;
    s_host = (link_host_t){ 0 };
    s_link = (ws_host_link_t){ 0 };
    s_oven = (ws_queue_t){ 0 };
    TEST_ASSERT_TRUE(WS_OK(ws_bus_init(&s_bus, &k_bus_cfg)));

    static const char *const k_none[] = { NULL };
    const ws_queue_cfg_t oven = { .depth = 8u,
                                  .payload_size = 128u,
                                  .overflow = WS_OVERFLOW_REJECT,
                                  .filters = k_none,
                                  .storage = &s_oven_storage };
    TEST_ASSERT_TRUE(WS_OK(ws_bus_subscribe(&s_bus, &oven, &s_oven)));
    for (unsigned t = 0u; t < 256u; ++t) {
        if (ws_proto_is_command((uint8_t)t)) {
            TEST_ASSERT_TRUE(
                WS_OK(ws_bus_register_command(&s_bus, ws_proto_type_name((uint8_t)t), &s_oven)));
        }
    }
    const ws_host_link_cfg_t cfg = s_cfg();
    TEST_ASSERT_TRUE(WS_OK(ws_host_link_vtable()->initialize(&s_link, &cfg, NULL, 0u)));
    TEST_ASSERT_TRUE(WS_OK(ws_host_link_vtable()->start(&s_link)));
}

void tearDown(void)
{
}

static void test_says_nothing_until_a_computer_speaks(void)
{
    s_seconds(10u, false);
    const char *text = "a person typing into a terminal\r\n";
    s_from_host((const uint8_t *)text, strlen(text));
    const uint8_t zeros[4] = { 0 };
    s_from_host(zeros, sizeof(zeros));
    s_seconds(1u, false);
    TEST_ASSERT_EQUAL_size_t(0u, s_sent_bytes);
    TEST_ASSERT_EQUAL(WS_LINK_DOWN, ws_host_link_state(&s_link));
}

static void test_telemetry_and_settings_keep_their_pace(void)
{
    s_connect();
    s_seconds(10u, true);
    TEST_ASSERT_UINT32_WITHIN(2u, 101u, s_host.telemetry_count);
    TEST_ASSERT_UINT32_WITHIN(1u, 11u, s_host.settings_count);
    TEST_ASSERT_EQUAL_UINT16(2000u, s_host.settings.window_ms);
    TEST_ASSERT_EQUAL_UINT32(0u, s_host.not_frames + s_host.undecodable);
}

static void test_a_fast_loop_does_not_send_more(void)
{
    s_connect();
    s_host.telemetry_count = 0u;
    for (int i = 0; i < 100; ++i) { /* two seconds in steps of 20 ms */
        TEST_ASSERT_TRUE(WS_OK(ws_host_link_step(&s_link)));
        s_now_us += 20000u;
    }
    TEST_ASSERT_UINT32_WITHIN(1u, 20u, s_host.telemetry_count);
}

static void test_get_status_tells_everything_once(void)
{
    const ws_proto_get_status_t ask = { .actor = { .role = WS_ROLE_GUEST } };
    s_ram_saved = true;
    (void)s_host_sends(WS_PROTO_GET_STATUS, &ask); /* any frame opens the link */
    s_step();
    s_step();
    const link_host_item_t *item = link_host_next(&s_host, WS_PROTO_DEVICE_INFO);
    TEST_ASSERT_NOT_NULL(item);
    TEST_ASSERT_EQUAL_UINT8(WS_PROTO_VERSION, item->message.device_info.protocol);
    TEST_ASSERT_EQUAL_STRING("1.2.3", item->message.device_info.firmware);
    for (uint8_t id = WS_PROFILE_ID_SAC305; id <= WS_PROFILE_ID_RAM; ++id) {
        item = link_host_next(&s_host, WS_PROTO_PROFILE);
        TEST_ASSERT_NOT_NULL(item);
        TEST_ASSERT_EQUAL_UINT8(id, item->message.profile.id);
    }
    TEST_ASSERT_NULL(link_host_next(&s_host, WS_PROTO_PROFILE));
}

static void test_status_arrives_over_a_slow_line(void)
{
    s_ram_saved = true;
    s_connect();
    const ws_proto_get_status_t ask = { .actor = { .role = WS_ROLE_GUEST } };
    (void)s_host_sends(WS_PROTO_GET_STATUS, &ask);
    for (int i = 0; i < 20; ++i) {
        s_room = 120u; /* one frame, hardly more */
        s_step();
    }
    unsigned profiles = 0u;
    for (size_t i = 0u; i < s_host.count; ++i) {
        profiles += (s_host.log[i].header.type == WS_PROTO_PROFILE) ? 1u : 0u;
    }
    TEST_ASSERT_EQUAL_UINT(3u, profiles);
}

static void test_every_command_reaches_the_bus_with_its_actor(void)
{
    s_connect();
    for (unsigned t = 0u; t < 256u; ++t) {
        if (!ws_proto_is_command((uint8_t)t)) {
            continue;
        }
        ws_proto_message_t m = { 0 };
        ws_actor_t *actor = (ws_actor_t *)ws_proto_actor((uint8_t)t, &m);
        *actor = (ws_actor_t){ .role = WS_ROLE_ADMIN, .account_id = 9u };
        const uint32_t id = s_host_sends((uint8_t)t, &m);
        s_step();

        ws_msg_header_t hdr = { 0 };
        ws_proto_message_t got;
        uint16_t len = 0u;
        TEST_ASSERT_TRUE(WS_OK(ws_bus_receive(&s_oven, &hdr, &got, sizeof(got), &len)));
        TEST_ASSERT_EQUAL_STRING(ws_proto_type_name((uint8_t)t), hdr.type);
        TEST_ASSERT_EQUAL_STRING("host", hdr.source);
        TEST_ASSERT_EQUAL_UINT32(id, hdr.correlation_id);
        TEST_ASSERT_TRUE(hdr.expects_response);
        TEST_ASSERT_EQUAL_size_t(ws_proto_message_size((uint8_t)t), len);
        TEST_ASSERT_EQUAL_MEMORY(&m, &got, len);

        const link_host_item_t *ack = link_host_next(&s_host, WS_PROTO_ACK);
        TEST_ASSERT_NOT_NULL(ack);
        TEST_ASSERT_EQUAL_UINT32(id, ack->header.correlation_id);
        TEST_ASSERT_EQUAL_UINT8(t, ack->message.ack.type);
    }
}

static void test_a_resent_command_runs_once(void)
{
    s_connect();
    const ws_profile_cmd_t start = { .profile_id = 1u, .actor = { .role = WS_ROLE_OPERATOR } };
    uint8_t wire[WS_PROTO_MAX_FRAME];
    const size_t len = link_host_frame(&s_host, WS_PROTO_START_RUN, &start, wire);
    s_from_host(wire, len);
    s_from_host(wire, len);
    s_step();
    s_from_host(wire, len);
    s_step();
    TEST_ASSERT_EQUAL_UINT16(1u, s_oven.count);
    for (int i = 0; i < 3; ++i) {
        TEST_ASSERT_NOT_NULL(link_host_next(&s_host, WS_PROTO_ACK)); /* each one is answered */
    }
}

static void test_refusals_say_why(void)
{
    s_connect();
    ws_abort_run_cmd_t abort_cmd = { .actor = { .role = WS_ROLE_SYSTEM } };
    uint32_t id = s_host_sends(WS_PROTO_ABORT_RUN, &abort_cmd);
    s_step();
    TEST_ASSERT_EQUAL_STRING("AbortRun", s_expect_rejected(id, WS_HOST_LINK_BAD_ACTOR)->command);
    TEST_ASSERT_EQUAL_UINT16(0u, s_oven.count);

    /* An event is not a command, whoever sends it. */
    const ws_run_completed_msg_t event = { .profile_id = 1u };
    (void)s_host_sends(WS_PROTO_RUN_COMPLETED, &event);
    s_step();
    (void)s_expect_rejected(0u, WS_HOST_LINK_UNKNOWN_COMMAND);

    const ws_proto_get_status_t ask = { .actor = { .role = WS_ROLE_SYSTEM } };
    (void)s_host_sends(WS_PROTO_GET_STATUS, &ask);
    s_step();
    (void)s_expect_rejected(0u, WS_HOST_LINK_BAD_ACTOR);
    TEST_ASSERT_NULL(link_host_next(&s_host, WS_PROTO_DEVICE_INFO));

    /* The owning system takes nothing more. */
    const ws_msg_header_t hdr = { .type = WS_CMD_ABORT_RUN, .source = "test" };
    while (s_oven.count < 8u) {
        TEST_ASSERT_TRUE(WS_OK(ws_bus_publish(&s_bus, &hdr, &abort_cmd, sizeof(abort_cmd))));
    }
    abort_cmd.actor.role = WS_ROLE_OPERATOR;
    id = s_host_sends(WS_PROTO_ABORT_RUN, &abort_cmd);
    s_step();
    const ws_command_rejected_msg_t *busy = s_expect_rejected(id, WS_HOST_LINK_BUSY);
    TEST_ASSERT_EQUAL_UINT8(WS_ROLE_OPERATOR, busy->actor.role);
    s_empty_oven();

    /* A name that is not text. */
    ws_save_profile_cmd_t save = { .actor = { .role = WS_ROLE_ADMIN }, .profile = { .id = 3u } };
    save.profile.name[0] = '\x07';
    id = s_host_sends(WS_PROTO_SAVE_PROFILE, &save);
    s_step();
    (void)s_expect_rejected(id, WS_HOST_LINK_FRAME_MALFORMED);
    TEST_ASSERT_EQUAL_UINT16(0u, s_oven.count);
}

/** A command as another program might build it. */
static void s_raw_command(uint8_t type, uint32_t id, ws_time_ms_t time_ms)
{
    const ws_proto_message_t m = { .abort_run = { .actor = { .role = WS_ROLE_OPERATOR } } };
    ws_proto_message_t start = { .profile_cmd = { .profile_id = 1u } };
    start.profile_cmd.actor.role = (uint8_t)WS_ROLE_OPERATOR;
    const ws_proto_header_t header = {
        .type = type, .source = WS_PROTO_HOST, .correlation_id = id, .time_ms = time_ms
    };
    uint8_t wire[WS_PROTO_MAX_FRAME];
    s_from_host(wire, ws_proto_encode(&header, (type == WS_PROTO_ABORT_RUN) ? &m : &start, wire,
                                      sizeof(wire)));
}

static ws_time_ms_t s_now_ms(void)
{
    return (ws_time_ms_t)(s_now_us / 1000u);
}

static void test_a_late_command_is_refused(void)
{
    s_connect();
    s_seconds(2u, true);
    s_raw_command(WS_PROTO_START_RUN, 1u, s_now_ms() - 1000u);
    s_step();
    TEST_ASSERT_EQUAL_UINT16(1u, s_oven.count); /* just in time */
    s_raw_command(WS_PROTO_START_RUN, 2u, s_now_ms() - 1001u);
    s_step();
    (void)s_expect_rejected(2u, WS_HOST_LINK_STALE_COMMAND);
    s_raw_command(WS_PROTO_START_RUN, 3u, s_now_ms() + 1u); /* from before a restart */
    s_step();
    (void)s_expect_rejected(3u, WS_HOST_LINK_STALE_COMMAND);
    TEST_ASSERT_EQUAL_UINT16(1u, s_oven.count);
    s_raw_command(WS_PROTO_ABORT_RUN, 4u, s_now_ms() + 1u); /* never too late */
    s_step();
    TEST_ASSERT_EQUAL_UINT16(2u, s_oven.count);
}

/** Until telemetry was sent, no computer can know the time, so no time can be right. */
static void test_nothing_starts_before_the_first_telemetry(void)
{
    (void)s_host_sends(WS_PROTO_KEEP_ALIVE, NULL); /* of a computer that was there all along */
    s_raw_command(WS_PROTO_START_RUN, 1u, s_now_ms());
    s_skip_telemetry = true;
    s_step();
    TEST_ASSERT_EQUAL_UINT32(0u, s_host.telemetry_count);
    s_raw_command(WS_PROTO_START_RUN, 2u, s_now_ms()); /* none got through yet */
    s_skip_telemetry = false;
    s_step();
    const ws_time_ms_t told = s_host.board_ms;
    TEST_ASSERT_EQUAL_UINT16(0u, s_oven.count);
    s_raw_command(WS_PROTO_START_RUN, 3u, told - 1u); /* fresh, but from before a restart */
    s_step();
    TEST_ASSERT_EQUAL_UINT16(0u, s_oven.count);
    for (uint32_t id = 1u; id <= 3u; ++id) {
        (void)s_expect_rejected(id, WS_HOST_LINK_STALE_COMMAND);
    }
    s_raw_command(WS_PROTO_START_RUN, 4u, told);
    s_step();
    TEST_ASSERT_EQUAL_UINT16(1u, s_oven.count);

    /* The same after another start. */
    s_empty_oven();
    TEST_ASSERT_TRUE(WS_OK(ws_host_link_vtable()->stop(&s_link)));
    TEST_ASSERT_TRUE(WS_OK(ws_host_link_vtable()->start(&s_link)));
    s_raw_command(WS_PROTO_START_RUN, 5u, s_now_ms());
    s_step();
    TEST_ASSERT_EQUAL_UINT16(0u, s_oven.count);
}

static void test_an_old_start_stays_old_after_a_break(void)
{
    s_connect();
    s_raw_command(WS_PROTO_START_RUN, 42u, s_now_ms());
    s_step();
    s_empty_oven();
    s_run_active = true;
    s_seconds(4u, false);
    TEST_ASSERT_EQUAL(WS_LINK_LOST, ws_host_link_state(&s_link));
    s_run_active = false; /* B1 */
    s_step();
    s_raw_command(WS_PROTO_START_RUN, 42u, s_now_ms()); /* even if it looks fresh */
    s_step();
    TEST_ASSERT_EQUAL(WS_LINK_UP, ws_host_link_state(&s_link));
    TEST_ASSERT_EQUAL_UINT16(0u, s_oven.count);
}

static void test_abort_always_gets_through(void)
{
    s_connect();
    s_run_active = true;
    s_raw_command(WS_PROTO_START_RUN, 7u, s_now_ms());
    s_step();
    s_empty_oven();
    s_raw_command(WS_PROTO_ABORT_RUN, 7u, 0u); /* the id of the StartRun */
    s_raw_command(WS_PROTO_ABORT_RUN, 7u, 0u);
    s_step();
    TEST_ASSERT_EQUAL_UINT16(1u, s_oven.count);
    s_empty_oven();
    s_raw_command(WS_PROTO_ABORT_RUN, 7u, 0u); /* the run still goes on: once more */
    s_step();
    TEST_ASSERT_EQUAL_UINT16(1u, s_oven.count);
    s_empty_oven();
    s_run_active = false;
    s_raw_command(WS_PROTO_ABORT_RUN, 7u, 0u); /* done: only acknowledged */
    s_step();
    TEST_ASSERT_EQUAL_UINT16(0u, s_oven.count);

    s_raw_command(WS_PROTO_START_RUN, 7u, s_now_ms()); /* another command is no repetition either */
    s_step();
    TEST_ASSERT_EQUAL_UINT16(1u, s_oven.count);
    s_empty_oven();

    for (uint32_t i = 0u; i < 10u; ++i) { /* behind a flood, and without an id */
        s_raw_command(WS_PROTO_START_RUN, 100u + i, s_now_ms());
    }
    s_raw_command(WS_PROTO_ABORT_RUN, 0u, 0u);
    s_raw_command(WS_PROTO_ABORT_RUN, 0u, 0u); /* but not as a flood itself */
    s_step();
    TEST_ASSERT_EQUAL_UINT16(WS_HOST_LINK_COMMANDS_PER_STEP + 1u, s_oven.count);
    (void)s_expect_rejected(100u + WS_HOST_LINK_COMMANDS_PER_STEP, WS_HOST_LINK_BUSY);
    s_empty_oven();
    s_raw_command(WS_PROTO_START_RUN, 0u, s_now_ms());
    s_raw_command(WS_PROTO_START_RUN, 103u, s_now_ms()); /* the last one before the AbortRun */
    s_step();
    TEST_ASSERT_EQUAL_UINT16(0u, s_oven.count);
}

static void test_a_sign_of_life_must_be_whole(void)
{
    /* KeepAlive with a payload, GetStatus without one. */
    uint8_t raw[WS_PROTO_HEADER_SIZE + 1u + 2u] = { WS_PROTO_VERSION, WS_PROTO_KEEP_ALIVE,
                                                    WS_PROTO_HOST };
    uint8_t wire[WS_PROTO_MAX_FRAME];
    raw[5] = 1u;
    s_from_host(wire, link_host_raw_frame(raw, WS_PROTO_HEADER_SIZE + 1u, wire));
    raw[1] = WS_PROTO_GET_STATUS;
    raw[5] = 0u;
    s_from_host(wire, link_host_raw_frame(raw, WS_PROTO_HEADER_SIZE, wire));
    s_step();
    TEST_ASSERT_EQUAL(WS_LINK_DOWN, ws_host_link_state(&s_link));
    s_connect();
    TEST_ASSERT_EQUAL_UINT16(2u, s_host.telemetry.bad_frames);
}

static void test_time_passes_within_a_step(void)
{
    s_tick_us = 1000u;
    s_connect();
    s_run_active = true;
    const ws_profile_cmd_t start = { .profile_id = 1u, .actor = { .role = WS_ROLE_OPERATOR } };
    for (uint32_t i = 0u; i < 100u; ++i) {
        (void)s_host_sends(WS_PROTO_KEEP_ALIVE, NULL);
        (void)s_host_sends(WS_PROTO_START_RUN, &start);
        s_step();
        TEST_ASSERT_EQUAL(WS_LINK_UP, ws_host_link_state(&s_link));
        TEST_ASSERT_EQUAL_UINT16(1u, s_oven.count);
        s_empty_oven();
    }
    s_room = 0u; /* an event that has only just begun to wait is no alert */
    const ws_phase_changed_msg_t phase = { .segment_index = 1u };
    s_publish(WS_EVT_PHASE_CHANGED, &phase, sizeof(phase), 0u);
    s_step();
    TEST_ASSERT_EQUAL(WS_HEALTH_HEALTHY, ws_host_link_vtable()->health(&s_link).state);
}

static void test_the_clock_may_wrap(void)
{
    s_now_us = (UINT64_C(4294967296) - 1500u) * 1000u; /* 1.5 s before 32 bits of ms are full */
    s_connect();
    const ws_profile_cmd_t start = { .profile_id = 1u, .actor = { .role = WS_ROLE_OPERATOR } };
    for (uint32_t i = 0u; i < 40u; ++i) {
        (void)s_host_sends(WS_PROTO_START_RUN, &start);
        s_step();
        TEST_ASSERT_EQUAL_UINT16(1u, s_oven.count);
        s_empty_oven();
    }
    TEST_ASSERT_EQUAL(WS_LINK_UP, ws_host_link_state(&s_link));
    TEST_ASSERT_UINT32_WITHIN(2u, 41u, s_host.telemetry_count);
    s_seconds(4u, false);
    TEST_ASSERT_EQUAL(WS_LINK_DOWN, ws_host_link_state(&s_link));
}

static void test_damaged_and_foreign_frames_are_counted_only(void)
{
    s_connect();
    const ws_abort_run_cmd_t cmd = { .actor = { .role = WS_ROLE_OPERATOR } };
    uint8_t wire[WS_PROTO_MAX_FRAME];
    const size_t len = link_host_frame(&s_host, WS_PROTO_ABORT_RUN, &cmd, wire);
    wire[11] ^= 0x10u;
    s_from_host(wire, len);

    /* Our own telemetry, coming back over a shorted line. */
    const ws_proto_header_t echo = { .type = WS_PROTO_KEEP_ALIVE, .source = WS_PROTO_HOST_LINK };
    uint8_t wire2[WS_PROTO_MAX_FRAME];
    s_from_host(wire2, ws_proto_encode(&echo, NULL, wire2, sizeof(wire2)));
    s_lost = 5u;
    s_step();
    s_step();
    TEST_ASSERT_EQUAL_UINT16(0u, s_oven.count);
    TEST_ASSERT_NULL(link_host_next(&s_host, WS_PROTO_ACK));
    TEST_ASSERT_EQUAL_UINT16(2u, s_host.telemetry.bad_frames);
    TEST_ASSERT_EQUAL_UINT16(5u, s_host.telemetry.rx_lost);
}

static void test_an_echo_does_not_keep_the_link_up(void)
{
    s_connect();
    for (int i = 0; i < 31; ++i) {
        const ws_proto_header_t echo = { .type = WS_PROTO_TELEMETRY, .source = WS_PROTO_HOST_LINK };
        const ws_proto_telemetry_t t = { 0 };
        uint8_t wire[WS_PROTO_MAX_FRAME];
        s_from_host(wire, ws_proto_encode(&echo, &t, wire, sizeof(wire)));
        s_step();
    }
    TEST_ASSERT_EQUAL(WS_LINK_DOWN, ws_host_link_state(&s_link));
}

static void test_events_keep_their_id_source_and_time(void)
{
    s_connect();
    s_now_us = 20000000u;
    const ws_run_started_msg_t started = { .profile_id = 2u,
                                           .segment_count = 3u,
                                           .actor = { .role = WS_ROLE_OPERATOR },
                                           .start_centi_c = 2512,
                                           .event_time_ms = 20000u };
    s_publish(WS_EVT_RUN_STARTED, &started, sizeof(started), 77u);
    s_now_us += 50000u;
    (void)s_host_sends(WS_PROTO_KEEP_ALIVE, NULL);
    s_step();
    const link_host_item_t *item = link_host_next(&s_host, WS_PROTO_RUN_STARTED);
    TEST_ASSERT_NOT_NULL(item);
    TEST_ASSERT_EQUAL_UINT32(77u, item->header.correlation_id);
    TEST_ASSERT_EQUAL_UINT8(WS_PROTO_OVEN_CONTROL, item->header.source);
    TEST_ASSERT_EQUAL_UINT8(WS_PROTO_HOST, item->header.target);
    TEST_ASSERT_EQUAL_UINT32(20000u, item->header.time_ms);
    TEST_ASSERT_EQUAL_MEMORY(&started, &item->message.run_started, sizeof(started));
}

static void test_a_saved_profile_is_sent_back(void)
{
    s_connect();
    s_ram_saved = true;
    const ws_profile_event_t saved = { .profile_id = WS_PROFILE_ID_RAM };
    s_publish(WS_EVT_PROFILE_SAVED, &saved, sizeof(saved), 1u);
    s_step();
    const link_host_item_t *item = link_host_next(&s_host, WS_PROTO_PROFILE);
    TEST_ASSERT_NOT_NULL(item);
    TEST_ASSERT_EQUAL_UINT8(WS_PROFILE_ID_RAM, item->message.profile.id);
}

static void test_silence_when_idle_is_not_an_alert(void)
{
    s_connect();
    s_seconds(2u, false);
    TEST_ASSERT_EQUAL(WS_LINK_UP, ws_host_link_state(&s_link));
    s_seconds(2u, false);
    TEST_ASSERT_EQUAL(WS_LINK_DOWN, ws_host_link_state(&s_link));
    TEST_ASSERT_EQUAL(WS_HEALTH_HEALTHY, ws_host_link_vtable()->health(&s_link).state);
    const size_t sent = s_sent_bytes;
    s_seconds(5u, false);
    TEST_ASSERT_EQUAL_size_t(sent, s_sent_bytes);
}

static void test_silence_during_a_run_is_link_lost(void)
{
    s_run_active = true;
    s_connect();
    s_step();
    while (link_host_next(&s_host, WS_PROTO_LINK_STATUS_CHANGED) != NULL) {
    }
    const uint64_t last_heard_us = s_now_us - 200000u;
    while (ws_host_link_state(&s_link) == WS_LINK_UP) {
        s_step();
    }
    TEST_ASSERT_EQUAL(WS_LINK_LOST, ws_host_link_state(&s_link));
    TEST_ASSERT_UINT64_WITHIN(150000u, last_heard_us + 3000000u, s_now_us);
    TEST_ASSERT_EQUAL(WS_HEALTH_DEGRADED, ws_host_link_vtable()->health(&s_link).state);

    /* Back again: the computer learns how long it was away. */
    s_seconds(5u, false);
    s_connect();
    s_step();
    const link_host_item_t *lost = link_host_next(&s_host, WS_PROTO_LINK_STATUS_CHANGED);
    TEST_ASSERT_NOT_NULL(lost);
    TEST_ASSERT_EQUAL_UINT8(WS_LINK_LOST, lost->message.link_status.state);
    const link_host_item_t *back = link_host_next(&s_host, WS_PROTO_LINK_STATUS_CHANGED);
    TEST_ASSERT_NOT_NULL(back);
    TEST_ASSERT_EQUAL_UINT8(WS_LINK_UP, back->message.link_status.state);
    TEST_ASSERT_UINT32_WITHIN(300u, 8100u, back->message.link_status.silent_ms);
    TEST_ASSERT_EQUAL(WS_HEALTH_HEALTHY, ws_host_link_vtable()->health(&s_link).state);
}

static void test_link_lost_ends_with_the_run(void)
{
    s_run_active = true;
    s_connect();
    s_seconds(4u, false);
    TEST_ASSERT_EQUAL(WS_LINK_LOST, ws_host_link_state(&s_link));
    const ws_run_completed_msg_t done = { .profile_id = 1u, .duration_ms = 9u };
    s_publish(WS_EVT_RUN_COMPLETED, &done, sizeof(done), 0u);
    s_run_active = false;
    s_step();
    TEST_ASSERT_EQUAL(WS_LINK_DOWN, ws_host_link_state(&s_link));
    TEST_ASSERT_EQUAL(WS_HEALTH_HEALTHY, ws_host_link_vtable()->health(&s_link).state);

    /* A computer that connects later still learns how the run ended. */
    s_connect();
    TEST_ASSERT_NOT_NULL(link_host_next(&s_host, WS_PROTO_RUN_COMPLETED));
}

static void test_a_stuck_line_drops_the_oldest_and_recovers(void)
{
    s_connect();
    s_step();
    s_room = 0u;
    const uint32_t before = s_host.telemetry_count;
    s_host.read = s_host.count;
    for (uint32_t i = 0u; i < 40u; ++i) {
        const ws_phase_changed_msg_t phase = { .segment_index = (uint8_t)i };
        s_publish(WS_EVT_PHASE_CHANGED, &phase, sizeof(phase), 0u);
        (void)s_host_sends(WS_PROTO_KEEP_ALIVE, NULL);
        s_step(); /* returns at once: nothing here waits */
    }
    TEST_ASSERT_EQUAL_UINT32(before, s_host.telemetry_count);
    TEST_ASSERT_EQUAL(WS_HEALTH_DEGRADED, ws_host_link_vtable()->health(&s_link).state);

    s_room = SIZE_MAX;
    s_step();
    s_step();
    TEST_ASSERT_EQUAL(WS_HEALTH_HEALTHY, ws_host_link_vtable()->health(&s_link).state);
    unsigned seen = 0u;
    uint8_t last = 0u;
    const link_host_item_t *item = NULL;
    while ((item = link_host_next(&s_host, WS_PROTO_PHASE_CHANGED)) != NULL) {
        TEST_ASSERT_TRUE(seen == 0u || item->message.phase_changed.segment_index > last);
        last = item->message.phase_changed.segment_index;
        seen += 1u;
    }
    TEST_ASSERT_EQUAL_UINT8(39u, last); /* the newest got through */
    TEST_ASSERT_UINT_WITHIN(2u, 16u, seen);
    TEST_ASSERT_GREATER_THAN_UINT32(before, s_host.telemetry_count);
}

static void test_a_break_is_not_a_stuck_line(void)
{
    s_connect();
    s_step();
    const ws_phase_changed_msg_t phase = { .segment_index = 1u };
    s_publish(WS_EVT_PHASE_CHANGED, &phase, sizeof(phase), 0u);
    s_room = 0u;
    s_step();
    s_seconds(10u, false);
    s_connect(); /* still no room in the first moment */
    TEST_ASSERT_EQUAL(WS_HEALTH_HEALTHY, ws_host_link_vtable()->health(&s_link).state);
}

static void test_frames_are_numbered_without_gaps(void)
{
    s_connect();
    s_step();
    const ws_abort_run_cmd_t cmd = { .actor = { .role = WS_ROLE_OPERATOR } };
    uint32_t frames = 0u;
    uint16_t first = s_link.sequence;
    for (uint32_t i = 0u; i < 30u; ++i) {
        s_room = (i % 3u == 0u) ? 0u : SIZE_MAX;
        (void)s_host_sends(WS_PROTO_ABORT_RUN, &cmd);
        const uint32_t before =
            s_host.telemetry_count + s_host.settings_count + (uint32_t)s_host.count;
        s_step();
        frames += s_host.telemetry_count + s_host.settings_count + (uint32_t)s_host.count - before;
        s_empty_oven();
    }
    TEST_ASSERT_EQUAL_UINT32(frames, (uint32_t)(s_link.sequence - first));
}

static void test_lifecycle(void)
{
    const ws_isystem_t *sys = ws_host_link_vtable();
    const ws_host_link_cfg_t good = s_cfg();
    TEST_ASSERT_TRUE(WS_FAILED(sys->start(&s_link))); /* already running */
    TEST_ASSERT_TRUE(WS_FAILED(sys->initialize(&s_link, &good, NULL, 0u)));
    s_connect();
    TEST_ASSERT_TRUE(WS_OK(sys->stop(&s_link)));
    TEST_ASSERT_TRUE(WS_FAILED(sys->stop(&s_link)));
    TEST_ASSERT_EQUAL(WS_LINK_DOWN, ws_host_link_state(&s_link));
    TEST_ASSERT_TRUE(WS_FAILED(ws_host_link_step(&s_link)));

    const uint8_t saved[1] = { 1u };
    TEST_ASSERT_TRUE(WS_FAILED(sys->initialize(&s_link, &good, saved, 1u)));
    TEST_ASSERT_TRUE(WS_FAILED(sys->start(&s_link)));
    ws_host_link_cfg_t bad = good;
    bad.line.send = NULL;
    TEST_ASSERT_TRUE(WS_FAILED(sys->initialize(&s_link, &bad, NULL, 0u)));
    bad = good;
    bad.timeout_ms = 0u;
    TEST_ASSERT_TRUE(WS_FAILED(ws_host_link_setup(&s_link, &bad)));
    bad = good;
    bad.command_max_age_ms = 0u;
    TEST_ASSERT_TRUE(WS_FAILED(ws_host_link_setup(&s_link, &bad)));
    TEST_ASSERT_TRUE(WS_FAILED(ws_host_link_setup(NULL, &good)));

    /* Starting again on the same bus works, and old events are gone. */
    TEST_ASSERT_TRUE(WS_OK(sys->initialize(&s_link, &good, NULL, 0u)));
    const ws_run_completed_msg_t old = { .profile_id = 1u };
    s_publish(WS_EVT_RUN_COMPLETED, &old, sizeof(old), 0u);
    TEST_ASSERT_TRUE(WS_OK(sys->start(&s_link)));
    s_host = (link_host_t){ 0 };
    s_connect();
    s_step();
    TEST_ASSERT_EQUAL_UINT16(0u, s_host.log[0].header.sequence);
    TEST_ASSERT_NULL(link_host_next(&s_host, WS_PROTO_RUN_COMPLETED));
    TEST_ASSERT_EQUAL_STRING("host_link", sys->name(&s_link));
    TEST_ASSERT_EQUAL(WS_HEALTH_FAILED, sys->health(NULL).state);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_says_nothing_until_a_computer_speaks);
    RUN_TEST(test_telemetry_and_settings_keep_their_pace);
    RUN_TEST(test_a_fast_loop_does_not_send_more);
    RUN_TEST(test_get_status_tells_everything_once);
    RUN_TEST(test_status_arrives_over_a_slow_line);
    RUN_TEST(test_every_command_reaches_the_bus_with_its_actor);
    RUN_TEST(test_a_resent_command_runs_once);
    RUN_TEST(test_refusals_say_why);
    RUN_TEST(test_a_late_command_is_refused);
    RUN_TEST(test_nothing_starts_before_the_first_telemetry);
    RUN_TEST(test_an_old_start_stays_old_after_a_break);
    RUN_TEST(test_abort_always_gets_through);
    RUN_TEST(test_a_sign_of_life_must_be_whole);
    RUN_TEST(test_time_passes_within_a_step);
    RUN_TEST(test_the_clock_may_wrap);
    RUN_TEST(test_damaged_and_foreign_frames_are_counted_only);
    RUN_TEST(test_an_echo_does_not_keep_the_link_up);
    RUN_TEST(test_events_keep_their_id_source_and_time);
    RUN_TEST(test_a_saved_profile_is_sent_back);
    RUN_TEST(test_silence_when_idle_is_not_an_alert);
    RUN_TEST(test_silence_during_a_run_is_link_lost);
    RUN_TEST(test_link_lost_ends_with_the_run);
    RUN_TEST(test_a_stuck_line_drops_the_oldest_and_recovers);
    RUN_TEST(test_a_break_is_not_a_stuck_line);
    RUN_TEST(test_frames_are_numbered_without_gaps);
    RUN_TEST(test_lifecycle);
    return UNITY_END();
}
