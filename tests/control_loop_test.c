/**
 * @file control_loop_test.c
 * @brief The real application on a simulated oven: SPI frames in, the SSR pin out (P3.S2.T2).
 *
 * Nothing here is wired by the test. app_api.c connects the sensor, safety_monitor, oven_control,
 * the heater driver and the abort button, so a mistake in that wiring shows up as an oven that
 * misbehaves. The oven is heated by the SSR pin and by nothing else.
 */
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include <unity.h>

#include <app_test_hooks.h>
#include <reflow_events.h>

#include "sim/app_on_oven.h"

static app_on_oven_t s_sim;

static ws_queue_t s_obs;
WS_BUS_QUEUE_STORAGE(s_obs_storage, 64u, 32u);

static ws_oven_control_status_t s_status(void)
{
    return ws_oven_control_status(ws_app_test_oven_control());
}

static bool s_fault(ws_fault_code_t code)
{
    return ws_safety_monitor_is_fault_active(ws_app_test_safety_monitor(), code);
}

static void s_pass_time(uint32_t ms)
{
    app_on_oven_pass_time(&s_sim, ms);
}

static void s_turn(void)
{
    app_on_oven_turn(&s_sim);
}

static void s_run_seconds(uint32_t seconds)
{
    for (uint32_t i = 0u; i < seconds * (1000u / WS_CFG_TEMP_SAMPLE_PERIOD_MS); ++i) {
        s_turn();
    }
}

static void s_send(const char *type, const void *payload, size_t len)
{
    const ws_msg_header_t hdr = { .type = type, .source = "test", .correlation_id = 5u };
    TEST_ASSERT_TRUE(WS_OK(ws_bus_publish(ws_app_test_bus(), &hdr, payload, (uint16_t)len)));
}

static void s_start_run(uint8_t profile, bool tuning)
{
    const ws_profile_cmd_t cmd = {
        .profile_id = profile,
        .tuning = tuning ? 1u : 0u,
        .actor = { .role = tuning ? WS_ROLE_ADMIN : WS_ROLE_OPERATOR, .account_id = 1u },
    };
    s_send(WS_CMD_START_RUN, &cmd, sizeof(cmd));
    s_turn();
    TEST_ASSERT_TRUE(s_status().run_active);
}

/** Skip to the next event of @p type and copy it out. */
static bool s_find_event(const char *type, void *out, uint16_t size)
{
    ws_msg_header_t hdr = { 0 };
    uint16_t len = 0u;
    uint8_t buf[32];
    while (WS_OK(ws_bus_receive(&s_obs, &hdr, buf, sizeof(buf), &len))) {
        if (strcmp(hdr.type, type) == 0) {
            return len == size && ws_copy_bytes(out, size, buf, len);
        }
    }
    return false;
}

static void s_expect_abort(ws_abort_reason_t reason, uint16_t fault)
{
    ws_run_aborted_msg_t msg = { 0 };
    TEST_ASSERT_TRUE(s_find_event(WS_EVT_RUN_ABORTED, &msg, sizeof(msg)));
    TEST_ASSERT_EQUAL(reason, msg.reason);
    TEST_ASSERT_EQUAL_UINT16(fault, msg.fault_code);
    TEST_ASSERT_FALSE(s_status().run_active);
    TEST_ASSERT_FALSE(ws_board_ssr_is_on());
}

void setUp(void)
{
    app_on_oven_reset(&s_sim);
    ws_app_test_keep_running(true);
    TEST_ASSERT_TRUE(WS_OK(ws_app_start()));

    static const char *const k_events[] = {
        WS_EVT_RUN_COMPLETED,         WS_EVT_RUN_ABORTED,      WS_EVT_COMMAND_REJECTED,
        WS_EVT_SAFETY_LIMITS_CHANGED, WS_EVT_TEMP_CAL_CHANGED, WS_EVT_CONTROL_SETTINGS_CHANGED,
    };
    const ws_queue_cfg_t obs = {
        .depth = 64u,
        .payload_size = 32u,
        .overflow = WS_OVERFLOW_DROP_OLDEST,
        .filters = k_events,
        .filter_count = 6u,
        .storage = &s_obs_storage,
    };
    s_obs = (ws_queue_t){ 0 };
    TEST_ASSERT_TRUE(WS_OK(ws_bus_subscribe(ws_app_test_bus(), &obs, &s_obs)));
    s_run_seconds(1u);
    s_sim.ssr_on_ms = 0u;
}

void tearDown(void)
{
    if (ws_app_status().running) {
        TEST_ASSERT_TRUE(WS_OK(ws_app_stop()));
    }
    TEST_ASSERT_FALSE(ws_board_ssr_is_on());
    TEST_ASSERT_FALSE(ws_system_fake_irq_masked());
}

static void test_an_idle_oven_stays_off(void)
{
    s_run_seconds(120u);
    TEST_ASSERT_EQUAL_UINT32(0u, s_sim.ssr_on_ms);
    TEST_ASSERT_EQUAL_UINT8(3u, ws_app_status().healthy_systems);
    TEST_ASSERT_EQUAL_UINT8(0u, ws_app_status().degraded_systems);
}

/* The watchdog must reset the board when any of the three systems stops working. */
static void test_a_dead_control_system_starves_the_watchdog(void)
{
    ws_iwdg_fake_state_t wd = { 0 };
    TEST_ASSERT_TRUE(WS_OK(ws_oven_control_vtable()->stop(ws_app_test_oven_control())));
    ws_iwdg_fake_get_state(&wd);
    const uint32_t feeds = wd.feed_count;
    s_turn();
    ws_iwdg_fake_get_state(&wd);
    TEST_ASSERT_EQUAL_UINT32(feeds, wd.feed_count);
}

/** Run a whole profile and check that the oven did what the profile says. */
static void s_check_full_run(uint8_t id)
{
    const ws_profile_t *p = ws_profile_builtin(id);
    s_start_run(id, false);
    float peak = 0.0f;
    float reached[3] = { 0.0f, 0.0f, 0.0f };
    uint32_t soak_turns = 0u;
    uint32_t soak_close = 0u;
    ws_iwdg_fake_state_t wd = { 0 };
    ws_iwdg_fake_get_state(&wd);
    const uint32_t feeds = wd.feed_count;
    uint32_t turns = 0u;
    for (; s_status().run_active; ++turns) {
        TEST_ASSERT_TRUE_MESSAGE(turns < 20000u, "the run never ended");
        const ws_oven_control_status_t st = s_status();
        if (st.segment_index < 3u && s_sim.oven.chamber_c > reached[st.segment_index]) {
            reached[st.segment_index] = s_sim.oven.chamber_c;
        }
        if (st.phase == WS_PHASE_SOAK) {
            soak_turns += 1u;
            const float gap = s_sim.oven.chamber_c - ((float)st.setpoint_centi_c / 100.0f);
            soak_close += (gap > -10.0f && gap < 10.0f) ? 1u : 0u;
        }
        if (st.phase == WS_PHASE_COOL) {
            TEST_ASSERT_FALSE(ws_board_ssr_is_on());
        }
        peak = (s_sim.oven.chamber_c > peak) ? s_sim.oven.chamber_c : peak;
        s_turn();
    }
    ws_run_completed_msg_t done = { 0 };
    TEST_ASSERT_TRUE(s_find_event(WS_EVT_RUN_COMPLETED, &done, sizeof(done)));
    TEST_ASSERT_EQUAL_UINT8(id, done.profile_id);

    for (uint32_t i = 0u; i < 3u; ++i) { /* every target reached within the arrival band */
        TEST_ASSERT_GREATER_OR_EQUAL_FLOAT((float)p->segments[i].target_centi_c / 100.0f - 5.5f,
                                           reached[i]);
    }
    TEST_ASSERT_FLOAT_WITHIN(6.0f, (float)p->segments[2].target_centi_c / 100.0f, peak);
    /* The soak ramp is slow enough to follow: within 10 C nearly all of the time. */
    TEST_ASSERT_GREATER_THAN_UINT32(soak_turns * 9u / 10u, soak_close);
    TEST_ASSERT_EQUAL_HEX16(0u, ws_safety_monitor_active_mask(ws_app_test_safety_monitor()));
    ws_iwdg_fake_get_state(&wd);
    TEST_ASSERT_EQUAL_UINT32(feeds + turns, wd.feed_count); /* fed on every single turn */
}

static void test_a_full_sac305_run(void)
{
    s_check_full_run(WS_PROFILE_ID_SAC305);
}

static void test_a_full_leaded_run(void)
{
    s_check_full_run(WS_PROFILE_ID_SN63PB37);
}

static void test_the_ssr_pin_follows_the_duty(void)
{
    s_start_run(WS_PROFILE_ID_SAC305, false);
    s_run_seconds(60u);
    s_sim.ssr_on_ms = 0u;
    uint32_t asked = 0u;
    for (uint32_t i = 0u; i < 40u; ++i) {
        asked += s_status().duty_permille;
        s_run_seconds(1u);
    }
    /* 40 s: permille x 1 s is milliseconds. Whole windows and minimum pulses cost a little. */
    TEST_ASSERT_GREATER_THAN_UINT32(10000u, asked);
    TEST_ASSERT_UINT32_WITHIN(3000u, asked, s_sim.ssr_on_ms);
}

static void test_the_button_ends_a_run(void)
{
    s_start_run(WS_PROFILE_ID_SAC305, false);
    s_run_seconds(30u);
    TEST_ASSERT_GREATER_THAN_UINT32(1000u, s_sim.ssr_on_ms);
    app_on_oven_press_button(true);
    s_turn();
    s_expect_abort(WS_ABORT_REQUESTED, WS_FAULT_NONE);
    s_sim.ssr_on_ms = 0u;

    /* Held down: a new run is ended again right away. */
    const ws_profile_cmd_t cmd = { .profile_id = WS_PROFILE_ID_SAC305 };
    s_send(WS_CMD_START_RUN, &cmd, sizeof(cmd));
    s_turn();
    s_turn();
    s_expect_abort(WS_ABORT_REQUESTED, WS_FAULT_NONE);

    TEST_ASSERT_EQUAL_UINT32(0u, s_sim.ssr_on_ms);

    /* Released: pressing it earlier has no effect on the next run. */
    app_on_oven_press_button(false);
    s_turn();
    s_start_run(WS_PROFILE_ID_SAC305, false);
    s_run_seconds(5u);
    TEST_ASSERT_TRUE(s_status().run_active);
}

static void test_the_button_does_nothing_when_idle(void)
{
    app_on_oven_press_button(true);
    s_run_seconds(2u);
    app_on_oven_press_button(false);
    ws_command_rejected_msg_t msg = { 0 };
    TEST_ASSERT_FALSE(s_find_event(WS_EVT_COMMAND_REJECTED, &msg, sizeof(msg)));
}

/* 40 ms, entirely between two turns of the 100 ms loop. */
static void test_a_short_tap_on_the_button_is_not_missed(void)
{
    s_start_run(WS_PROFILE_ID_SAC305, false);
    s_run_seconds(30u);
    app_on_oven_press_button(true);
    s_pass_time(40u);
    app_on_oven_press_button(false);
    s_pass_time(40u);
    TEST_ASSERT_TRUE(s_status().run_active);
    s_turn();
    s_expect_abort(WS_ABORT_REQUESTED, WS_FAULT_NONE);
}

static void test_the_button_works_with_a_full_command_queue(void)
{
    s_start_run(WS_PROFILE_ID_SAC305, false);
    const uint8_t junk = 0u;
    for (uint32_t i = 0u; i < WS_OVEN_CONTROL_QUEUE_DEPTH; ++i) {
        s_send(WS_CMD_SELECT_PROFILE, &junk, sizeof(junk));
    }
    app_on_oven_press_button(true);
    s_turn(); /* the queue refuses the first try */
    app_on_oven_press_button(false);
    s_turn();
    s_expect_abort(WS_ABORT_REQUESTED, WS_FAULT_NONE);
}

static void test_a_broken_probe_ends_a_run(void)
{
    s_start_run(WS_PROFILE_ID_SAC305, false);
    s_run_seconds(30u);
    s_sim.probe_open = true;
    s_turn();
    s_expect_abort(WS_ABORT_SAFETY, WS_FAULT_SENSOR_OPEN);

    /* The probe is back and the fault is cleared: still OFF until someone starts a run. */
    s_sim.probe_open = false;
    s_run_seconds(1u);
    const ws_profile_cmd_t start = { .profile_id = WS_PROFILE_ID_SAC305 };
    ws_command_rejected_msg_t no = { 0 };
    s_send(WS_CMD_START_RUN, &start, sizeof(start));
    s_turn();
    TEST_ASSERT_TRUE(s_find_event(WS_EVT_COMMAND_REJECTED, &no, sizeof(no)));
    TEST_ASSERT_EQUAL(WS_OVEN_CONTROL_HEAT_NOT_ALLOWED, no.error);
    const ws_fault_cmd_t clear = { .fault_code = WS_FAULT_NONE };
    s_send(WS_CMD_CLEAR_FAULT, &clear, sizeof(clear));
    s_sim.ssr_on_ms = 0u;
    s_run_seconds(30u);
    TEST_ASSERT_EQUAL_UINT32(0u, s_sim.ssr_on_ms);
    TEST_ASSERT_EQUAL_HEX16(0u, ws_safety_monitor_active_mask(ws_app_test_safety_monitor()));
    s_start_run(WS_PROFILE_ID_SAC305, false);
    s_run_seconds(10u);
    TEST_ASSERT_GREATER_THAN_UINT32(0u, s_sim.ssr_on_ms);
}

/* F15 in the whole system: the loop pushes full power at a probe that reads the room. */
static void test_a_probe_that_fell_out_ends_a_run(void)
{
    s_start_run(WS_PROFILE_ID_SAC305, false);
    s_sim.probe_fell_out = true;
    for (uint32_t s = 0u; s < 120u && s_status().run_active; ++s) {
        s_run_seconds(1u);
    }
    s_expect_abort(WS_ABORT_SAFETY, WS_FAULT_NO_TEMP_RISE);
    TEST_ASSERT_LESS_THAN_FLOAT(200.0f, s_sim.oven.chamber_c);

    /* Latched even across an app restart, until someone resets it. */
    TEST_ASSERT_TRUE(WS_OK(ws_app_stop()));
    TEST_ASSERT_TRUE(WS_OK(ws_app_start()));
    s_sim.probe_fell_out = false;
    s_run_seconds(1u);
    TEST_ASSERT_TRUE(s_fault(WS_FAULT_NO_TEMP_RISE));
    const ws_fault_cmd_t reset = { .fault_code = WS_FAULT_NONE };
    s_send(WS_CMD_RESET_FAULT, &reset, sizeof(reset));
    s_turn();
    TEST_ASSERT_FALSE(s_fault(WS_FAULT_NO_TEMP_RISE));
}

/* F5: the main loop hangs while the heater interrupt keeps running. */
static void test_a_stalled_loop_loses_the_heater(void)
{
    s_start_run(WS_PROFILE_ID_SAC305, false);
    s_run_seconds(40u);
    TEST_ASSERT_GREATER_THAN_UINT16(500u, s_status().duty_permille);
    s_pass_time(WS_CFG_HEATER_COMMAND_TIMEOUT_MS + WS_CFG_HEATER_TICK_MS);
    TEST_ASSERT_FALSE(ws_board_ssr_is_on());
    s_sim.ssr_on_ms = 0u;
    s_pass_time(3000u);
    TEST_ASSERT_EQUAL_UINT32(0u, s_sim.ssr_on_ms);
    s_turn(); /* and when the loop comes back, the run is over */
    TEST_ASSERT_FALSE(s_status().run_active);
    TEST_ASSERT_TRUE(s_fault(WS_FAULT_OUTPUT_TIMEOUT));
}

static void test_settings_wait_until_the_run_is_over(void)
{
    const ws_set_temp_cal_cmd_t cal = { .cal_offset_centi_c = 200 };
    const ws_set_safety_limits_cmd_t limits = {
        .limits = { .max_temp_centi_c = 26000,
                    .max_runaway_slope_centi_c_per_min = 24000,
                    .sensor_stale_timeout_ms = 1000u },
    };
    ws_command_rejected_msg_t no = { 0 };
    s_start_run(WS_PROFILE_ID_SAC305, false);
    s_send(WS_CMD_SET_TEMP_CAL, &cal, sizeof(cal));
    s_turn();
    TEST_ASSERT_TRUE(s_find_event(WS_EVT_COMMAND_REJECTED, &no, sizeof(no)));
    TEST_ASSERT_EQUAL_STRING(WS_CMD_SET_TEMP_CAL, no.command);
    s_send(WS_CMD_SET_SAFETY_LIMITS, &limits, sizeof(limits));
    s_turn();
    TEST_ASSERT_TRUE(s_find_event(WS_EVT_COMMAND_REJECTED, &no, sizeof(no)));
    TEST_ASSERT_EQUAL_STRING(WS_CMD_SET_SAFETY_LIMITS, no.command);

    const ws_abort_run_cmd_t abort_cmd = { 0 };
    s_send(WS_CMD_ABORT_RUN, &abort_cmd, sizeof(abort_cmd));
    s_turn();
    s_send(WS_CMD_SET_TEMP_CAL, &cal, sizeof(cal));
    s_turn();
    ws_temp_cal_changed_msg_t cal_done = { 0 };
    TEST_ASSERT_TRUE(s_find_event(WS_EVT_TEMP_CAL_CHANGED, &cal_done, sizeof(cal_done)));

    /* 260 C leaves room for 230 C, so SAC305 (240 C) is blocked and the user is told. */
    s_send(WS_CMD_SET_SAFETY_LIMITS, &limits, sizeof(limits));
    s_turn();
    TEST_ASSERT_EQUAL_UINT8(1u, ws_app_status().degraded_systems);
    TEST_ASSERT_EQUAL_STRING("a default profile is set outside the allowed range",
                             ws_app_status().degraded_detail);
    ws_iwdg_fake_state_t wd = { 0 };
    ws_iwdg_fake_get_state(&wd);
    const uint32_t feeds = wd.feed_count;
    s_turn();
    ws_iwdg_fake_get_state(&wd);
    TEST_ASSERT_EQUAL_UINT32(feeds + 1u, wd.feed_count); /* a warning, not a reason to reset */
    s_start_run(WS_PROFILE_ID_SN63PB37, false);
}

static void test_the_window_reaches_the_heater_driver(void)
{
    ws_set_control_settings_cmd_t cmd = {
        .gains = { .kp_milli = WS_CFG_PID_KP_MILLI },
        .window_ms = 1010u, /* not a whole number of 20 ms ticks */
    };
    ws_command_rejected_msg_t no = { 0 };
    s_send(WS_CMD_SET_CONTROL_SETTINGS, &cmd, sizeof(cmd));
    s_turn();
    TEST_ASSERT_TRUE(s_find_event(WS_EVT_COMMAND_REJECTED, &no, sizeof(no)));
    TEST_ASSERT_EQUAL(WS_OVEN_CONTROL_VALUE_OUT_OF_RANGE, no.error);

    cmd.window_ms = 1000u;
    ws_control_settings_changed_msg_t yes = { 0 };
    s_send(WS_CMD_SET_CONTROL_SETTINGS, &cmd, sizeof(cmd));
    s_turn();
    TEST_ASSERT_TRUE(s_find_event(WS_EVT_CONTROL_SETTINGS_CHANGED, &yes, sizeof(yes)));

    /* Count windows by their rising edges: one per second now, not one every two seconds. */
    s_start_run(WS_PROFILE_ID_SAC305, false);
    s_run_seconds(150u); /* settled into part power */
    ws_gpio_fake_pin_state_t pin = { 0 };
    TEST_ASSERT_TRUE(ws_gpio_fake_get_pin_state(WS_BOARD_SSR_PORT, WS_BOARD_SSR_PIN, &pin));
    const uint32_t before = pin.rising_edges;
    s_run_seconds(20u);
    TEST_ASSERT_TRUE(ws_gpio_fake_get_pin_state(WS_BOARD_SSR_PORT, WS_BOARD_SSR_PIN, &pin));
    TEST_ASSERT_GREATER_THAN_UINT32(15u, pin.rising_edges - before);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_an_idle_oven_stays_off);
    RUN_TEST(test_a_dead_control_system_starves_the_watchdog);
    RUN_TEST(test_a_full_sac305_run);
    RUN_TEST(test_a_full_leaded_run);
    RUN_TEST(test_the_ssr_pin_follows_the_duty);
    RUN_TEST(test_the_button_ends_a_run);
    RUN_TEST(test_the_button_does_nothing_when_idle);
    RUN_TEST(test_a_short_tap_on_the_button_is_not_missed);
    RUN_TEST(test_the_button_works_with_a_full_command_queue);
    RUN_TEST(test_a_broken_probe_ends_a_run);
    RUN_TEST(test_a_probe_that_fell_out_ends_a_run);
    RUN_TEST(test_a_stalled_loop_loses_the_heater);
    RUN_TEST(test_settings_wait_until_the_run_is_over);
    RUN_TEST(test_the_window_reaches_the_heater_driver);
    return UNITY_END();
}
