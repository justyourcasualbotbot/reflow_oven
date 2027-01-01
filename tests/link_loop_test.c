/**
 * @file link_loop_test.c
 * @brief The real application on a simulated oven, commanded only over its serial line (P3.S3.T1).
 *
 * Nothing here touches the bus or a system: the computer's bytes go into the UART, and everything
 * that is checked comes out of it, from the SSR pin, or from the LEDs.
 */
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include <unity.h>

#include <app_test_hooks.h>

#include "link_host.h"
#include "sim/app_on_oven.h"

static app_on_oven_t s_sim;
static link_host_t s_host;
static bool s_cable; /**< The computer is connected. */
static uint32_t s_turns;
static uint32_t s_link_led_turns;
static uint32_t s_fault_led_turns;
static uint32_t s_feeds;

#define HAS_LEDS (WS_BOARD_HAS_LED2 && WS_BOARD_HAS_LED3)
#if HAS_LEDS
static bool s_led(ws_gpio_port_t port, uint8_t pin)
{
    ws_gpio_fake_pin_state_t state = { 0 };
    TEST_ASSERT_TRUE(ws_gpio_fake_get_pin_state(port, pin, &state));
    return state.level;
}
#endif

static void s_inject(const uint8_t *bytes, size_t len)
{
    if (s_cable) {
        ws_uart_fake_inject_rx(WS_BOARD_CONSOLE_UART, bytes, len);
    }
}

static uint32_t s_send(uint8_t type, const void *message)
{
    uint8_t wire[WS_PROTO_MAX_FRAME];
    const size_t len = link_host_frame(&s_host, type, message, wire);
    TEST_ASSERT_GREATER_THAN_size_t(0u, len);
    s_inject(wire, len);
    return s_host.next_id;
}

static void s_turn(void)
{
    if (s_turns % 10u == 0u) {
        (void)s_send(WS_PROTO_KEEP_ALIVE, NULL);
    }
    app_on_oven_turn(&s_sim);
    uint8_t out[1024];
    const size_t len = ws_uart_fake_take_output(WS_BOARD_CONSOLE_UART, out, sizeof(out));
    if (s_cable) {
        link_host_receive(&s_host, out, len);
    }
    s_turns += 1u;
#if HAS_LEDS
    s_link_led_turns += s_led(WS_BOARD_LED2_PORT, WS_BOARD_LED2_PIN) ? 1u : 0u;
    s_fault_led_turns += s_led(WS_BOARD_LED3_PORT, WS_BOARD_LED3_PIN) ? 1u : 0u;
#endif
    /* Whatever the computer does, every turn must feed the watchdog. */
    ws_iwdg_fake_state_t dog = { 0 };
    ws_iwdg_fake_get_state(&dog);
    TEST_ASSERT_EQUAL_UINT32(s_feeds + 1u, dog.feed_count);
    s_feeds = dog.feed_count;
}

static void s_seconds(uint32_t seconds)
{
    for (uint32_t i = 0u; i < seconds * 10u; ++i) {
        s_turn();
    }
}

static bool s_running(void)
{
    return (s_host.telemetry.flags & WS_PROTO_TLM_RUN_ACTIVE) != 0u;
}

static const ws_actor_t k_operator = { .role = WS_ROLE_OPERATOR, .account_id = 1u };

static void s_start(uint8_t profile)
{
    const ws_profile_cmd_t cmd = { .profile_id = profile, .actor = k_operator };
    const uint32_t id = s_send(WS_PROTO_START_RUN, &cmd);
    s_turn();
    s_turn();
    s_turn();
    const link_host_item_t *started = link_host_next(&s_host, WS_PROTO_RUN_STARTED);
    TEST_ASSERT_NOT_NULL(started);
    TEST_ASSERT_EQUAL_UINT32(id, started->header.correlation_id);
    TEST_ASSERT_TRUE(s_running());
}

static void s_expect_rejected(uint32_t id, uint8_t source, uint8_t error)
{
    const link_host_item_t *item = link_host_next(&s_host, WS_PROTO_COMMAND_REJECTED);
    TEST_ASSERT_NOT_NULL(item);
    TEST_ASSERT_EQUAL_UINT32(id, item->header.correlation_id);
    TEST_ASSERT_EQUAL_UINT8(source, item->header.source);
    TEST_ASSERT_EQUAL_UINT8(error, item->message.command_rejected.error);
}

void setUp(void)
{
    app_on_oven_reset(&s_sim);
    ws_app_test_keep_running(true);
    TEST_ASSERT_TRUE(WS_OK(ws_app_start()));
    s_host = (link_host_t){ 0 };
    s_cable = true;
    s_turns = 0u;
    s_feeds = 0u;
    s_seconds(2u);
    s_sim.ssr_on_ms = 0u;
    s_link_led_turns = 0u;
    s_fault_led_turns = 0u;
}

void tearDown(void)
{
    ws_uart_fake_set_tx_stall(WS_BOARD_CONSOLE_UART, false);
    if (ws_app_status().running) {
        TEST_ASSERT_TRUE(WS_OK(ws_app_stop()));
    }
    TEST_ASSERT_FALSE(ws_board_ssr_is_on());
}

static void test_a_whole_run_over_the_line(void)
{
    s_start(WS_PROFILE_ID_SAC305);
    uint32_t wrong_ssr = 0u;
    uint32_t turns = 0u;
    /* Early in the ramp: the setpoint is on its way, the target is where it goes. */
    TEST_ASSERT_EQUAL_INT32(15000, s_host.telemetry.target_centi_c);
    TEST_ASSERT_INT32_WITHIN(200, 2550, s_host.telemetry.setpoint_centi_c);
    ws_temp_centi_c_t peak = 0;
    s_host.telemetry_count = 0u;
    for (; turns < 20000u && s_running(); ++turns) {
        s_turn();
        peak = s_running() ? s_host.telemetry.peak_centi_c : peak;
        wrong_ssr += ((s_host.telemetry.flags & WS_PROTO_TLM_SSR_ON) != 0u &&
                      s_host.telemetry.duty_permille == 0u)
                         ? 1u
                         : 0u;
    }
    const link_host_item_t *done = link_host_next(&s_host, WS_PROTO_RUN_COMPLETED);
    TEST_ASSERT_NOT_NULL(done);
    TEST_ASSERT_INT32_WITHIN(600, 24000, done->message.run_completed.peak_centi_c);
    TEST_ASSERT_EQUAL_INT32(done->message.run_completed.peak_centi_c, peak);
    TEST_ASSERT_LESS_THAN_UINT32(5u, wrong_ssr); /* only the last window of a heating phase */
    TEST_ASSERT_GREATER_THAN_UINT32(60000u, s_sim.ssr_on_ms);
    TEST_ASSERT_EQUAL_UINT32(0u, s_host.undecodable);
    TEST_ASSERT_UINT32_WITHIN(20u, turns, s_host.telemetry_count); /* ten a second, none lost */
    TEST_ASSERT_EQUAL_UINT32(0u, s_fault_led_turns);
}

static void test_abort_over_the_line_stops_the_heat(void)
{
    s_start(WS_PROFILE_ID_SAC305);
    s_seconds(30u);
    TEST_ASSERT_GREATER_THAN_UINT32(0u, s_sim.ssr_on_ms);
    const ws_abort_run_cmd_t cmd = { .actor = k_operator };
    const uint32_t id = s_send(WS_PROTO_ABORT_RUN, &cmd);
    s_turn();
    s_turn();
    TEST_ASSERT_FALSE(ws_board_ssr_is_on()); /* 200 ms, one tenth of the heater window */
    s_sim.ssr_on_ms = 0u;
    s_seconds(5u);
    TEST_ASSERT_EQUAL_UINT32(0u, s_sim.ssr_on_ms);
    const link_host_item_t *aborted = link_host_next(&s_host, WS_PROTO_RUN_ABORTED);
    TEST_ASSERT_NOT_NULL(aborted);
    TEST_ASSERT_EQUAL_UINT32(id, aborted->header.correlation_id);
    TEST_ASSERT_EQUAL_UINT8(WS_ABORT_REQUESTED, aborted->message.run_aborted.reason);
    TEST_ASSERT_FALSE(s_running());
}

static void test_a_pulled_cable_does_not_disturb_the_run(void)
{
    s_start(WS_PROFILE_ID_SN63PB37);
    s_seconds(20u);
    TEST_ASSERT_EQUAL_UINT32(0u, s_fault_led_turns);
    s_cable = false;
    s_seconds(2u);
    TEST_ASSERT_EQUAL(WS_LINK_UP, ws_host_link_state(ws_app_test_host_link()));
    s_seconds(2u);
    TEST_ASSERT_EQUAL(WS_LINK_LOST, ws_host_link_state(ws_app_test_host_link()));
    TEST_ASSERT_TRUE(ws_oven_control_status(ws_app_test_oven_control()).run_active);

    /* LD2 is out, and LD3 blinks: on half of the time. */
    s_link_led_turns = 0u;
    s_fault_led_turns = 0u;
    s_seconds(20u);
    TEST_ASSERT_EQUAL_UINT32(0u, s_link_led_turns);
    TEST_ASSERT_UINT32_WITHIN(10u, HAS_LEDS ? 100u : 0u, s_fault_led_turns);

    /* The run finishes as if nothing had happened, and the alert ends with it. */
    for (uint32_t i = 0u; i < 20000u; ++i) {
        if (!ws_oven_control_status(ws_app_test_oven_control()).run_active) {
            break;
        }
        s_turn();
    }
    s_seconds(1u);
    TEST_ASSERT_EQUAL(WS_LINK_DOWN, ws_host_link_state(ws_app_test_host_link()));
    s_fault_led_turns = 0u;
    s_seconds(3u);
    TEST_ASSERT_EQUAL_UINT32(0u, s_fault_led_turns);

    /* Plugged in again, the computer hears how it went. */
    s_cable = true;
    s_seconds(2u);
    const link_host_item_t *done = link_host_next(&s_host, WS_PROTO_RUN_COMPLETED);
    TEST_ASSERT_NOT_NULL(done);
    TEST_ASSERT_INT32_WITHIN(600, 21000, done->message.run_completed.peak_centi_c);
}

static void test_the_button_works_without_the_computer(void)
{
    s_start(WS_PROFILE_ID_SAC305);
    s_seconds(10u);
    s_cable = false;
    s_seconds(5u);
    app_on_oven_press_button(true);
    s_turn();
    s_turn();
    app_on_oven_press_button(false);
    TEST_ASSERT_FALSE(ws_oven_control_status(ws_app_test_oven_control()).run_active);
    TEST_ASSERT_FALSE(ws_board_ssr_is_on());
}

static void test_a_fault_wins_over_the_link_alert(void)
{
    s_start(WS_PROFILE_ID_SAC305);
    s_seconds(10u);
    s_cable = false;
    s_seconds(5u);
    s_sim.probe_open = true;
    s_seconds(1u);
    TEST_ASSERT_FALSE(ws_board_ssr_is_on());
    s_fault_led_turns = 0u;
    s_seconds(5u);
    TEST_ASSERT_EQUAL_UINT32(HAS_LEDS ? 50u : 0u, s_fault_led_turns); /* steady */
    s_cable = true;
    s_seconds(2u);
    TEST_ASSERT_EQUAL_HEX16((1u << WS_FAULT_SENSOR_OPEN) | (1u << WS_FAULT_SENSOR_STALE),
                            s_host.telemetry.fault_mask);
    TEST_ASSERT_EQUAL_UINT8(WS_TEMP_FAULT_OPEN, s_host.telemetry.validity);
    const link_host_item_t *aborted = link_host_next(&s_host, WS_PROTO_RUN_ABORTED);
    TEST_ASSERT_NOT_NULL(aborted);
    TEST_ASSERT_EQUAL_UINT16(WS_FAULT_SENSOR_OPEN, aborted->message.run_aborted.fault_code);
}

static void test_a_latched_fault_says_so(void)
{
    s_start(WS_PROFILE_ID_SAC305);
    s_sim.probe_fell_out = true; /* heats, but reads the room */
    for (uint32_t i = 0u; i < 300u && s_host.telemetry.fault_mask == 0u; ++i) {
        s_seconds(1u);
    }
    TEST_ASSERT_EQUAL_HEX16(1u << WS_FAULT_NO_TEMP_RISE, s_host.telemetry.fault_mask);
    TEST_ASSERT_EQUAL_HEX16(1u << WS_FAULT_NO_TEMP_RISE, s_host.telemetry.latched_mask);
    TEST_ASSERT_FALSE(ws_board_ssr_is_on());

    ws_fault_cmd_t cmd = { .actor = k_operator };
    (void)s_send(WS_PROTO_CLEAR_FAULT, &cmd); /* not enough for this one */
    s_seconds(1u);
    TEST_ASSERT_NOT_EQUAL_HEX16(0u, s_host.telemetry.fault_mask);
    (void)s_send(WS_PROTO_RESET_FAULT, &cmd);
    s_seconds(1u);
    TEST_ASSERT_EQUAL_HEX16(0u, s_host.telemetry.fault_mask);
    TEST_ASSERT_EQUAL_HEX16(0u, s_host.telemetry.latched_mask);
}

static void test_the_oven_still_decides(void)
{
    ws_profile_cmd_t run = { .profile_id = WS_PROFILE_ID_SAC305,
                             .tuning = 1u,
                             .actor = k_operator };
    uint32_t id = s_send(WS_PROTO_START_RUN, &run); /* tuning runs are for admins */
    s_seconds(1u);
    s_expect_rejected(id, WS_PROTO_OVEN_CONTROL, WS_OVEN_CONTROL_NOT_PERMITTED);

    const ws_set_safety_limits_cmd_t looser = {
        .limits = { .max_temp_centi_c = 30000,
                    .max_runaway_slope_centi_c_per_min = 24000,
                    .sensor_stale_timeout_ms = 1000u },
        .actor = { .role = WS_ROLE_ADMIN },
    };
    id = s_send(WS_PROTO_SET_SAFETY_LIMITS, &looser);
    s_seconds(1u);
    s_expect_rejected(id, WS_PROTO_SAFETY_MONITOR, WS_SAFETY_LIMIT_OUT_OF_RANGE);

    const ws_set_temp_cal_cmd_t far_off = { .cal_offset_centi_c = 1001 };
    id = s_send(WS_PROTO_SET_TEMP_CAL, &far_off);
    s_seconds(1u);
    s_expect_rejected(id, WS_PROTO_TEMP_SAMPLING, WS_TEMP_SAMPLING_CAL_OUT_OF_RANGE);

    s_sim.probe_open = true;
    s_seconds(2u);
    run.tuning = 0u;
    id = s_send(WS_PROTO_START_RUN, &run);
    s_seconds(1u);
    const link_host_item_t *item = link_host_next(&s_host, WS_PROTO_COMMAND_REJECTED);
    TEST_ASSERT_NOT_NULL(item);
    TEST_ASSERT_EQUAL_UINT32(id, item->header.correlation_id);
    TEST_ASSERT_FALSE(s_running());
    TEST_ASSERT_EQUAL_UINT32(0u, s_sim.ssr_on_ms);
}

static void test_settings_and_a_profile_round_trip(void)
{
    const ws_actor_t admin = { .role = WS_ROLE_ADMIN, .account_id = 2u };
    const ws_set_control_settings_cmd_t pid = {
        .gains = { .kp_milli = 30000u, .ki_milli = 150u, .kd_milli = 90000u },
        .window_ms = 3000u,
        .actor = admin,
    };
    const ws_set_temp_cal_cmd_t cal = { .cal_offset_centi_c = -125, .actor = admin };
    ws_save_profile_cmd_t save = {
        .actor = admin,
        .profile = { .id = WS_PROFILE_ID_RAM, .segment_count = 1u, .name = "Test 90" },
    };
    save.profile.segments[0] = (ws_profile_segment_t){
        .target_centi_c = 9000, .ramp_centi_c_per_s = 100u, .hold_s = 5u, .phase = WS_PHASE_SOAK
    };
    (void)s_send(WS_PROTO_SET_CONTROL_SETTINGS, &pid);
    (void)s_send(WS_PROTO_SET_TEMP_CAL, &cal);
    (void)s_send(WS_PROTO_SAVE_PROFILE, &save);
    s_seconds(2u);
    TEST_ASSERT_EQUAL_MEMORY(&pid.gains, &s_host.settings.gains, sizeof(pid.gains));
    TEST_ASSERT_EQUAL_UINT16(3000u, s_host.settings.window_ms);
    TEST_ASSERT_EQUAL_INT32(-125, s_host.settings.cal_offset_centi_c);
    TEST_ASSERT_EQUAL_HEX8(0x0Eu, s_host.settings.usable_profiles);
    TEST_ASSERT_EQUAL_INT32(125, s_host.telemetry.raw_centi_c - s_host.telemetry.temp_centi_c);
    const link_host_item_t *item = link_host_next(&s_host, WS_PROTO_PROFILE);
    TEST_ASSERT_NOT_NULL(item);
    TEST_ASSERT_EQUAL_MEMORY(&save.profile, &item->message.profile, sizeof(save.profile));

    s_start(WS_PROFILE_ID_RAM);
    s_seconds(5u);
    TEST_ASSERT_EQUAL_INT32(9000, s_host.telemetry.target_centi_c);
    TEST_ASSERT_UINT32_WITHIN(300u, 5200u, s_host.telemetry.run_ms);
}

static void test_a_computer_gone_mad_cannot_hurt(void)
{
    s_start(WS_PROFILE_ID_SAC305);
    uint32_t seed = 99u;
    for (uint32_t i = 0u; i < 600u; ++i) { /* a minute of noise, as fast as the line can carry */
        uint8_t noise[1152];
        for (size_t k = 0u; k < sizeof(noise); ++k) {
            seed = seed * 1664525u + 1013904223u;
            noise[k] = (uint8_t)(seed >> 24);
        }
        s_inject(noise, sizeof(noise));
        s_turn();
    }
    s_seconds(1u);
    TEST_ASSERT_TRUE(s_running());
    TEST_ASSERT_EQUAL_HEX16(0u, s_host.telemetry.fault_mask);
    TEST_ASSERT_GREATER_THAN_UINT16(1000u, s_host.telemetry.bad_frames);
    TEST_ASSERT_EQUAL_UINT16(0u, s_host.telemetry.rx_lost);

    for (uint32_t i = 0u; i < 100u; ++i) { /* and commands, far faster than they can be handled */
        const ws_profile_cmd_t again = { .profile_id = WS_PROFILE_ID_SAC305, .actor = k_operator };
        for (uint32_t k = 0u; k < 30u; ++k) {
            (void)s_send(WS_PROTO_START_RUN, &again);
        }
        s_turn();
    }
    s_seconds(1u);
    TEST_ASSERT_TRUE(s_running());
    const ws_abort_run_cmd_t cmd = { .actor = k_operator };
    (void)s_send(WS_PROTO_ABORT_RUN, &cmd);
    s_turn();
    s_turn();
    TEST_ASSERT_FALSE(ws_oven_control_status(ws_app_test_oven_control()).run_active);
}

/** Eight or more commands in every turn, as a broken or hostile program might send them. */
static void s_flood(uint8_t type, const void *message, uint32_t turns)
{
    for (uint32_t i = 0u; i < turns; ++i) {
        for (uint32_t k = 0u; k < 12u; ++k) {
            (void)s_send(type, message);
        }
        s_turn();
    }
}

static void test_the_button_works_during_a_flood(void)
{
    const ws_profile_cmd_t select = { .profile_id = WS_PROFILE_ID_SAC305, .actor = k_operator };
    s_start(WS_PROFILE_ID_SAC305);
    s_seconds(5u);
    s_flood(WS_PROTO_SELECT_PROFILE, &select, 20u);
    TEST_ASSERT_TRUE(ws_oven_control_status(ws_app_test_oven_control()).run_active);
    app_on_oven_press_button(true);
    s_flood(WS_PROTO_SELECT_PROFILE, &select, 1u);
    app_on_oven_press_button(false);
    TEST_ASSERT_FALSE(ws_oven_control_status(ws_app_test_oven_control()).run_active);
    TEST_ASSERT_FALSE(ws_board_ssr_is_on());
}

static void test_safety_sees_everything_during_a_flood(void)
{
    /* A short run first: for the next minute, a rise with the heater OFF is not suspicious, so only
     * the checks that need to know that the heater is ON can notice. */
    s_start(WS_PROFILE_ID_SAC305);
    s_seconds(3u);
    const ws_abort_run_cmd_t stop = { .actor = k_operator };
    (void)s_send(WS_PROTO_ABORT_RUN, &stop);
    s_seconds(1u);

    const ws_fault_cmd_t clear = { .actor = k_operator };
    s_flood(WS_PROTO_CLEAR_FAULT, &clear, 5u);
    const ws_profile_cmd_t run = { .profile_id = WS_PROFILE_ID_SAC305, .actor = k_operator };
    (void)s_send(WS_PROTO_START_RUN, &run);
    s_sim.push_c_per_s = 6.0f; /* one and a half times what F3 allows */
    s_sim.push_until_c = 200.0f;
    for (uint32_t i = 0u; i < 150u; ++i) {
        s_flood(WS_PROTO_CLEAR_FAULT, &clear, 1u);
        if (ws_safety_monitor_active_mask(ws_app_test_safety_monitor()) != 0u) {
            break;
        }
    }
    TEST_ASSERT_EQUAL_HEX16(1u << WS_FAULT_RUNAWAY_DETECTED,
                            ws_safety_monitor_active_mask(ws_app_test_safety_monitor()));
    TEST_ASSERT_FALSE(ws_board_ssr_is_on());
    (void)s_send(WS_PROTO_RESET_FAULT, &clear); /* it would outlive a restart */
    s_turn();
    s_turn();
    TEST_ASSERT_EQUAL_HEX16(0u, ws_safety_monitor_active_mask(ws_app_test_safety_monitor()));
}

static void test_a_blocked_line_does_not_slow_the_oven(void)
{
    s_start(WS_PROFILE_ID_SAC305);
    s_seconds(5u);
    ws_uart_fake_set_tx_stall(WS_BOARD_CONSOLE_UART, true);
    const uint64_t before_us = ws_board_time_us();
    s_seconds(30u);
    TEST_ASSERT_EQUAL_UINT64(30000000u, ws_board_time_us() - before_us); /* nothing waited */
    const ws_oven_control_status_t oven = ws_oven_control_status(ws_app_test_oven_control());
    TEST_ASSERT_TRUE(oven.run_active);
    TEST_ASSERT_EQUAL_HEX16(0u, ws_safety_monitor_active_mask(ws_app_test_safety_monitor()));
    ws_uart_fake_set_tx_stall(WS_BOARD_CONSOLE_UART, false);
    s_seconds(1u);
    TEST_ASSERT_TRUE(s_running());
    TEST_ASSERT_UINT32_WITHIN(1000u, oven.run_ms + 1000u, s_host.telemetry.run_ms);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_a_whole_run_over_the_line);
    RUN_TEST(test_abort_over_the_line_stops_the_heat);
    RUN_TEST(test_a_pulled_cable_does_not_disturb_the_run);
    RUN_TEST(test_the_button_works_without_the_computer);
    RUN_TEST(test_a_fault_wins_over_the_link_alert);
    RUN_TEST(test_a_latched_fault_says_so);
    RUN_TEST(test_the_oven_still_decides);
    RUN_TEST(test_settings_and_a_profile_round_trip);
    RUN_TEST(test_a_computer_gone_mad_cannot_hurt);
    RUN_TEST(test_the_button_works_during_a_flood);
    RUN_TEST(test_safety_sees_everything_during_a_flood);
    RUN_TEST(test_a_blocked_line_does_not_slow_the_oven);
    return UNITY_END();
}
