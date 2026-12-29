/**
 * @file oven_control_test.c
 * @brief Unity suite for the oven_control bus system, next to the real safety_monitor (P3.S2.T1).
 */
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include <unity.h>

#include <app_cfg.h>
#include <oven_control.h>
#include <reflow_events.h>
#include <safety_monitor.h>
#include <ws/bus/bus.h>

#define STEP_MS 100u

static uint64_t s_sim_us;
static ws_bus_t s_bus;
static ws_safety_monitor_t s_safety;
static ws_oven_control_t s_oven;
static ws_queue_t s_obs;
WS_BUS_QUEUE_STORAGE(s_obs_storage, 64u, 32u);

static ws_temp_centi_c_t s_temp;
static const ws_actor_t k_operator = { .role = WS_ROLE_OPERATOR, .account_id = 7u };

static uint64_t s_now_us(void)
{
    return s_sim_us;
}

static uint32_t s_now_ms(void)
{
    return (uint32_t)(s_sim_us / UINT64_C(1000));
}

static void s_force_off(void *ctx)
{
    (void)ctx;
}

static bool s_heat_allowed(void *ctx)
{
    return ws_safety_monitor_is_output_allowed((const ws_safety_monitor_t *)ctx);
}

/* A heater that records what it was asked. */
static struct {
    bool enabled;
    uint16_t duty;
    uint32_t duty_calls;
    uint32_t window_ms;
    bool refuse_window;
    ws_oven_heater_result_t result;
} s_heater;

static ws_oven_heater_result_t s_set_duty(void *ctx, uint16_t duty_permille)
{
    TEST_ASSERT_EQUAL_PTR(&s_heater, ctx);
    s_heater.duty_calls += 1u;
    if (s_heater.result == WS_OVEN_HEATER_OK) {
        s_heater.enabled = true;
        s_heater.duty = duty_permille;
    }
    return s_heater.result;
}

static void s_heater_off(void *ctx)
{
    TEST_ASSERT_EQUAL_PTR(&s_heater, ctx);
    s_heater.enabled = false;
    s_heater.duty = 0u;
}

static bool s_set_window(void *ctx, uint32_t window_ms)
{
    TEST_ASSERT_EQUAL_PTR(&s_heater, ctx);
    TEST_ASSERT_FALSE(s_heater.enabled);
    if (!s_heater.refuse_window) {
        s_heater.window_ms = window_ms;
    }
    return !s_heater.refuse_window;
}

static const ws_safety_limits_t k_built_in_limits = {
    .max_temp_centi_c = WS_CFG_SAFETY_MAX_TEMP_CENTI_C,
    .max_runaway_slope_centi_c_per_min = WS_CFG_SAFETY_RUNAWAY_CENTI_C_PER_MIN,
    .sensor_stale_timeout_ms = WS_CFG_SAFETY_STALE_TIMEOUT_MS,
};
static ws_safety_limits_t s_limits;

static ws_safety_limits_t s_get_limits(void *ctx)
{
    TEST_ASSERT_EQUAL_PTR(&s_limits, ctx);
    return s_limits;
}

static const ws_bus_cfg_t k_bus_cfg = { .max_subscribers = 5u, .now_us = s_now_us };

static const ws_safety_cfg_t k_safety_cfg = {
    .bus = &s_bus,
    .now_us = s_now_us,
    .force_output_off = s_force_off,
    .max_temp_centi_c = WS_CFG_SAFETY_MAX_TEMP_CENTI_C,
    .max_runaway_slope_centi_c_per_min = WS_CFG_SAFETY_RUNAWAY_CENTI_C_PER_MIN,
    .runaway_window_ms = WS_CFG_SAFETY_RUNAWAY_WINDOW_MS,
    .sensor_stale_timeout_ms = WS_CFG_SAFETY_STALE_TIMEOUT_MS,
    .output_timeout_ms = WS_CFG_SAFETY_OUTPUT_TIMEOUT_MS,
    .no_rise_window_ms = WS_CFG_SAFETY_NO_RISE_WINDOW_MS,
    .no_rise_min_centi_c = WS_CFG_SAFETY_NO_RISE_MIN_CENTI_C,
    .no_rise_duty_percent = WS_CFG_SAFETY_NO_RISE_DUTY_PERCENT,
    .idle_rise_grace_ms = WS_CFG_SAFETY_IDLE_RISE_GRACE_MS,
    .idle_rise_window_ms = WS_CFG_SAFETY_IDLE_RISE_WINDOW_MS,
    .idle_rise_max_centi_c = WS_CFG_SAFETY_IDLE_RISE_MAX_CENTI_C,
};

static const ws_oven_control_cfg_t k_cfg = {
    .bus = &s_bus,
    .now_us = s_now_us,
    .heat_allowed = s_heat_allowed,
    .heat_allowed_ctx = &s_safety,
    .safety_limits = s_get_limits,
    .safety_limits_ctx = &s_limits,
    .sample_timeout_ms = WS_CFG_SAFETY_STALE_TIMEOUT_MS,
    .limits = {
        .max_target_centi_c = WS_CFG_PROFILE_MAX_TARGET_CENTI_C,
        .min_ramp_centi_c_per_s = WS_CFG_PROFILE_MIN_RAMP_CENTI_C_PER_S,
        .max_ramp_centi_c_per_s = WS_CFG_PROFILE_MAX_RAMP_CENTI_C_PER_S,
        .max_hold_s = WS_CFG_PROFILE_MAX_HOLD_S,
        .arrive_tol_centi_c = WS_CFG_PROFILE_ARRIVE_TOL_CENTI_C,
        .arrive_timeout_ms = WS_CFG_PROFILE_ARRIVE_TIMEOUT_MS,
        .cool_done_centi_c = WS_CFG_PROFILE_COOL_DONE_CENTI_C,
        .cool_timeout_ms = WS_CFG_PROFILE_COOL_TIMEOUT_MS,
    },
    .temp_margin_centi_c = WS_CFG_PROFILE_TEMP_MARGIN_CENTI_C,
    .ramp_margin_centi_c_per_s = WS_CFG_PROFILE_RAMP_MARGIN_CENTI_C_PER_S,
    .heater = {
        .set_duty = s_set_duty,
        .off = s_heater_off,
        .set_window = s_set_window,
        .ctx = &s_heater,
    },
    .control_period_ms = WS_CFG_CONTROL_PERIOD_MS,
    .gains = { .kp_milli = 10000u },
    .window_ms = 2000u,
    .window_min_ms = WS_CFG_CONTROL_WINDOW_MIN_MS,
    .window_max_ms = WS_CFG_CONTROL_WINDOW_MAX_MS,
};

static const ws_profile_t k_custom = {
    .id = WS_PROFILE_ID_RAM,
    .segment_count = 2u,
    .name = "my board",
    .segments = {
        { .target_centi_c = 10000,
          .ramp_centi_c_per_s = 200u,
          .hold_s = 5u,
          .phase = WS_PHASE_SOAK },
        { .target_centi_c = 15000, .ramp_centi_c_per_s = 250u, .phase = WS_PHASE_REFLOW },
    },
};

static ws_bus_error_t s_publish(const char *type, uint32_t cid, const void *msg, size_t len)
{
    const ws_msg_header_t hdr = { .type = type, .source = "test", .correlation_id = cid };
    return ws_bus_publish(&s_bus, &hdr, msg, (uint16_t)len);
}

static void s_sample(ws_temp_sample_validity_t validity)
{
    const ws_temp_sample_msg_t msg = {
        .temp_centi_c = s_temp,
        .raw_temp_centi_c = s_temp,
        .sample_time_ms = s_now_ms(),
        .validity = (uint8_t)validity,
    };
    TEST_ASSERT_TRUE(WS_OK(s_publish(WS_EVT_TEMPERATURE_SAMPLED, 0u, &msg, sizeof(msg))));
}

static void s_step(void)
{
    TEST_ASSERT_TRUE(WS_OK(ws_safety_monitor_step(&s_safety)));
    TEST_ASSERT_TRUE(WS_OK(ws_oven_control_step(&s_oven)));
}

/** One 100 ms turn of the main loop with a good reading. */
static void s_turn(void)
{
    s_sim_us += (uint64_t)STEP_MS * UINT64_C(1000);
    s_sample(WS_TEMP_VALID);
    s_step();
}

static void s_drain(void)
{
    ws_msg_header_t hdr;
    uint8_t buf[32];
    uint16_t len = 0u;
    while (WS_OK(ws_bus_receive(&s_obs, &hdr, buf, sizeof(buf), &len))) {
    }
}

/** Pop the next event, skipping samples and health. It must be @p type with @p cid. */
static void s_expect(const char *type, uint32_t cid, void *out, size_t size)
{
    ws_msg_header_t hdr = { 0 };
    uint8_t buf[32];
    uint16_t len = 0u;
    TEST_ASSERT_TRUE_MESSAGE(WS_OK(ws_bus_receive(&s_obs, &hdr, buf, sizeof(buf), &len)), type);
    TEST_ASSERT_EQUAL_STRING(type, hdr.type);
    TEST_ASSERT_EQUAL_UINT32(cid, hdr.correlation_id);
    TEST_ASSERT_EQUAL_STRING("oven_control", hdr.source);
    TEST_ASSERT_TRUE(len == size && ws_copy_bytes(out, size, buf, len));
}

static void s_expect_nothing(void)
{
    TEST_ASSERT_EQUAL_UINT16(0u, s_obs.count);
}

static void s_send_profile_cmd(const char *type, uint8_t id, uint32_t cid)
{
    const ws_profile_cmd_t cmd = { .profile_id = id, .actor = k_operator };
    TEST_ASSERT_TRUE(WS_OK(s_publish(type, cid, &cmd, sizeof(cmd))));
    s_step();
}

static void s_send_save(const ws_profile_t *profile, uint32_t cid)
{
    const ws_save_profile_cmd_t cmd = { .actor = k_operator, .profile = *profile };
    TEST_ASSERT_TRUE(WS_OK(s_publish(WS_CMD_SAVE_PROFILE, cid, &cmd, sizeof(cmd))));
    s_step();
}

static void s_send_abort(uint32_t cid)
{
    const ws_abort_run_cmd_t cmd = { .actor = k_operator };
    TEST_ASSERT_TRUE(WS_OK(s_publish(WS_CMD_ABORT_RUN, cid, &cmd, sizeof(cmd))));
    s_step();
}

static void s_expect_rejected_from(const char *cmd, uint32_t cid, ws_oven_control_err_t error,
                                   ws_actor_role_t role)
{
    ws_command_rejected_msg_t msg = { 0 };
    s_expect(WS_EVT_COMMAND_REJECTED, cid, &msg, sizeof(msg));
    TEST_ASSERT_EQUAL_STRING(cmd, msg.command);
    TEST_ASSERT_EQUAL(error, msg.error);
    TEST_ASSERT_EQUAL_UINT8(role, msg.actor.role);
    TEST_ASSERT_EQUAL_UINT8((role == WS_ROLE_SYSTEM) ? 0u : 7u, msg.actor.account_id);
    s_expect_nothing();
}

static void s_expect_rejected(const char *cmd, uint32_t cid, ws_oven_control_err_t error)
{
    /* An unreadable command does not say who sent it. */
    s_expect_rejected_from(cmd, cid, error,
                           (error == WS_OVEN_CONTROL_BAD_COMMAND) ? WS_ROLE_SYSTEM
                                                                  : WS_ROLE_OPERATOR);
}

static void s_expect_aborted(uint32_t cid, ws_abort_reason_t reason, ws_run_aborted_msg_t *out)
{
    ws_run_aborted_msg_t msg = { 0 };
    s_expect(WS_EVT_RUN_ABORTED, cid, &msg, sizeof(msg));
    TEST_ASSERT_EQUAL(reason, msg.reason);
    TEST_ASSERT_FALSE(ws_oven_control_status(&s_oven).run_active);
    TEST_ASSERT_FALSE(ws_oven_control_status(&s_oven).wants_heat);
    TEST_ASSERT_FALSE(s_heater.enabled); /* every way out of a run switches the heater off */
    TEST_ASSERT_EQUAL_UINT16(0u, ws_oven_control_status(&s_oven).duty_permille);
    if (out != NULL) {
        *out = msg;
    }
}

static void s_expect_phase(ws_profile_phase_t phase, uint8_t index, ws_temp_centi_c_t target)
{
    ws_phase_changed_msg_t msg = { 0 };
    s_expect(WS_EVT_PHASE_CHANGED, 0u, &msg, sizeof(msg));
    TEST_ASSERT_EQUAL(phase, msg.phase);
    TEST_ASSERT_EQUAL_UINT8(index, msg.segment_index);
    TEST_ASSERT_EQUAL_INT32(target, msg.target_centi_c);
}

static void s_start_run(uint8_t id)
{
    s_send_profile_cmd(WS_CMD_START_RUN, id, 50u);
    TEST_ASSERT_TRUE(ws_oven_control_status(&s_oven).run_active);
    s_drain();
}

void setUp(void)
{
    static const char *const k_events[] = {
        WS_EVT_RUN_STARTED,      WS_EVT_PHASE_CHANGED,       WS_EVT_RUN_COMPLETED,
        WS_EVT_RUN_ABORTED,      WS_EVT_PROFILE_SELECTED,    WS_EVT_PROFILE_SAVED,
        WS_EVT_COMMAND_REJECTED, WS_EVT_SETPOINT_OVERRIDDEN, WS_EVT_CONTROL_SETTINGS_CHANGED,
    };
    const ws_queue_cfg_t obs_cfg = {
        .depth = 64u,
        .payload_size = 32u,
        .overflow = WS_OVERFLOW_REJECT,
        .filters = k_events,
        .filter_count = 9u,
        .storage = &s_obs_storage,
    };
    s_sim_us = UINT64_C(5000000);
    s_temp = 2500;
    s_limits = k_built_in_limits;
    s_heater.enabled = true; /* start ON to prove that starting the system switches it off */
    s_heater.duty = 1000u;
    s_heater.duty_calls = 0u;
    s_heater.refuse_window = false;
    s_heater.result = WS_OVEN_HEATER_OK;
    s_obs = (ws_queue_t){ 0 };
    s_safety = (ws_safety_monitor_t){ 0 };
    s_oven = (ws_oven_control_t){ 0 };
    TEST_ASSERT_TRUE(WS_OK(ws_bus_init(&s_bus, &k_bus_cfg)));
    TEST_ASSERT_TRUE(WS_OK(ws_bus_subscribe(&s_bus, &obs_cfg, &s_obs)));
    const ws_isystem_t *safety = ws_safety_monitor_vtable();
    const ws_isystem_t *oven = ws_oven_control_vtable();
    TEST_ASSERT_TRUE(WS_OK(safety->initialize(&s_safety, &k_safety_cfg, NULL, 0u)));
    TEST_ASSERT_TRUE(WS_OK(oven->initialize(&s_oven, &k_cfg, NULL, 0u)));
    TEST_ASSERT_TRUE(WS_OK(safety->start(&s_safety)));
    TEST_ASSERT_TRUE(WS_OK(oven->start(&s_oven)));
    TEST_ASSERT_FALSE(s_heater.enabled);
    s_turn();
    s_drain();
}

void tearDown(void)
{
}

/** A simple oven: follows the setpoint exactly while heating and cools at 1 C/s after that. */
static void s_run_to_the_end(uint8_t id)
{
    ws_run_started_msg_t started = { 0 };
    s_send_profile_cmd(WS_CMD_START_RUN, id, 41u);
    s_expect(WS_EVT_RUN_STARTED, 41u, &started, sizeof(started));
    TEST_ASSERT_EQUAL_UINT8(id, started.profile_id);
    TEST_ASSERT_EQUAL_UINT8(3u, started.segment_count);
    TEST_ASSERT_EQUAL_UINT8(7u, started.actor.account_id);
    TEST_ASSERT_EQUAL_INT32(2500, started.start_centi_c);

    const uint32_t begin = s_now_ms();
    for (uint32_t i = 0u; ws_oven_control_status(&s_oven).run_active; ++i) {
        TEST_ASSERT_TRUE_MESSAGE(i < 20000u, "the run never ended");
        const ws_oven_control_status_t st = ws_oven_control_status(&s_oven);
        s_temp = st.wants_heat ? st.setpoint_centi_c : s_temp - 10;
        TEST_ASSERT_EQUAL(st.wants_heat, s_heater.enabled);
        s_turn();
    }
    TEST_ASSERT_EQUAL_HEX16(0u, ws_safety_monitor_active_mask(&s_safety));

    const ws_profile_t *p = ws_profile_builtin(id);
    s_expect_phase(WS_PHASE_PREHEAT, 0u, p->segments[0].target_centi_c);
    s_expect_phase(WS_PHASE_SOAK, 1u, p->segments[1].target_centi_c);
    s_expect_phase(WS_PHASE_REFLOW, 2u, p->segments[2].target_centi_c);
    s_expect_phase(WS_PHASE_COOL, 3u, 5000);
    ws_run_completed_msg_t done = { 0 };
    s_expect(WS_EVT_RUN_COMPLETED, 0u, &done, sizeof(done));
    TEST_ASSERT_EQUAL_UINT8(id, done.profile_id);
    TEST_ASSERT_EQUAL_INT32(p->segments[2].target_centi_c, done.peak_centi_c);
    TEST_ASSERT_EQUAL_UINT32(s_now_ms() - begin, done.duration_ms);
    s_expect_nothing();
}

static void test_a_full_sac305_run_never_trips_the_safety_monitor(void)
{
    s_run_to_the_end(WS_PROFILE_ID_SAC305);
}

static void test_a_full_leaded_run_never_trips_the_safety_monitor(void)
{
    s_run_to_the_end(WS_PROFILE_ID_SN63PB37);
}

static void test_abort_run(void)
{
    s_send_abort(10u);
    s_expect_rejected(WS_CMD_ABORT_RUN, 10u, WS_OVEN_CONTROL_RUN_STATE_CONFLICT);

    s_start_run(WS_PROFILE_ID_SAC305);
    s_turn();
    s_send_abort(11u);
    ws_run_aborted_msg_t msg = { 0 };
    s_expect_aborted(11u, WS_ABORT_REQUESTED, &msg);
    TEST_ASSERT_EQUAL_UINT8(WS_PROFILE_ID_SAC305, msg.profile_id);
    TEST_ASSERT_EQUAL_UINT8(WS_ROLE_OPERATOR, msg.actor.role);
    TEST_ASSERT_EQUAL_INT32(2500, msg.temp_centi_c);
    TEST_ASSERT_EQUAL_UINT32(STEP_MS, msg.duration_ms);
    s_turn();
    s_expect_nothing(); /* and it stays ended */
}

static void test_refused_starts(void)
{
    s_send_profile_cmd(WS_CMD_START_RUN, WS_PROFILE_ID_NONE, 1u);
    s_expect_rejected(WS_CMD_START_RUN, 1u, WS_OVEN_CONTROL_PROFILE_INVALID);
    s_send_profile_cmd(WS_CMD_START_RUN, 99u, 2u);
    s_expect_rejected(WS_CMD_START_RUN, 2u, WS_OVEN_CONTROL_PROFILE_INVALID);
    s_send_profile_cmd(WS_CMD_START_RUN, WS_PROFILE_ID_RAM, 3u); /* empty slot */
    s_expect_rejected(WS_CMD_START_RUN, 3u, WS_OVEN_CONTROL_PROFILE_INVALID);

    s_start_run(WS_PROFILE_ID_SAC305);
    s_send_profile_cmd(WS_CMD_START_RUN, WS_PROFILE_ID_SN63PB37, 4u);
    s_expect_rejected(WS_CMD_START_RUN, 4u, WS_OVEN_CONTROL_RUN_STATE_CONFLICT);
    TEST_ASSERT_EQUAL_UINT8(WS_PROFILE_ID_SAC305, ws_oven_control_status(&s_oven).profile_id);

    const uint8_t junk[1] = { 1u };
    TEST_ASSERT_TRUE(WS_OK(s_publish(WS_CMD_START_RUN, 5u, junk, sizeof(junk))));
    s_step();
    s_expect_rejected(WS_CMD_START_RUN, 5u, WS_OVEN_CONTROL_BAD_COMMAND);
}

static void test_start_needs_a_good_sensor_and_permission_to_heat(void)
{
    /* No new sample since the restart. */
    const ws_isystem_t *oven = ws_oven_control_vtable();
    TEST_ASSERT_TRUE(WS_OK(oven->stop(&s_oven)));
    s_sample(WS_TEMP_VALID); /* from before the start: must be thrown away */
    TEST_ASSERT_TRUE(WS_OK(oven->start(&s_oven)));
    s_send_profile_cmd(WS_CMD_START_RUN, WS_PROFILE_ID_SAC305, 1u);
    s_expect_rejected(WS_CMD_START_RUN, 1u, WS_OVEN_CONTROL_SENSOR_NOT_READY);

    s_sample(WS_TEMP_FAULT_OPEN);
    s_send_profile_cmd(WS_CMD_START_RUN, WS_PROFILE_ID_SAC305, 2u);
    s_expect_rejected(WS_CMD_START_RUN, 2u, WS_OVEN_CONTROL_SENSOR_NOT_READY);

    /* The sensor is back, but the fault is still latched. */
    s_turn();
    TEST_ASSERT_TRUE(ws_safety_monitor_is_fault_active(&s_safety, WS_FAULT_SENSOR_OPEN));
    s_send_profile_cmd(WS_CMD_START_RUN, WS_PROFILE_ID_SAC305, 3u);
    s_expect_rejected(WS_CMD_START_RUN, 3u, WS_OVEN_CONTROL_HEAT_NOT_ALLOWED);

    const ws_fault_cmd_t clear = { .fault_code = WS_FAULT_NONE, .actor = k_operator };
    TEST_ASSERT_TRUE(WS_OK(s_publish(WS_CMD_CLEAR_FAULT, 4u, &clear, sizeof(clear))));
    s_step();
    s_start_run(WS_PROFILE_ID_SAC305);
}

static void test_a_fault_ends_the_run_and_it_never_resumes(void)
{
    s_start_run(WS_PROFILE_ID_SAC305);
    s_sim_us += UINT64_C(100000);
    s_sample(WS_TEMP_FAULT_SHORT);
    s_step();
    ws_run_aborted_msg_t msg = { 0 };
    s_expect_aborted(0u, WS_ABORT_SAFETY, &msg);
    TEST_ASSERT_EQUAL_UINT16(WS_FAULT_SENSOR_SHORT, msg.fault_code);
    TEST_ASSERT_EQUAL_UINT8(WS_ROLE_SYSTEM, msg.actor.role);

    s_turn();
    const ws_fault_cmd_t clear = { .fault_code = WS_FAULT_NONE, .actor = k_operator };
    TEST_ASSERT_TRUE(WS_OK(s_publish(WS_CMD_CLEAR_FAULT, 4u, &clear, sizeof(clear))));
    s_turn();
    TEST_ASSERT_TRUE(ws_safety_monitor_is_output_allowed(&s_safety));
    TEST_ASSERT_FALSE(ws_oven_control_status(&s_oven).run_active);
    s_expect_nothing();
}

/* Raised and cleared before oven_control looked: the heater was cut, so the run is over. */
static void test_a_fault_cleared_between_two_steps_still_ends_the_run(void)
{
    s_start_run(WS_PROFILE_ID_SAC305);
    s_sample(WS_TEMP_FAULT_OPEN);
    TEST_ASSERT_TRUE(WS_OK(ws_safety_monitor_step(&s_safety)));
    s_sample(WS_TEMP_VALID);
    const ws_fault_cmd_t clear = { .fault_code = WS_FAULT_NONE, .actor = k_operator };
    TEST_ASSERT_TRUE(WS_OK(s_publish(WS_CMD_CLEAR_FAULT, 4u, &clear, sizeof(clear))));
    s_step();
    TEST_ASSERT_TRUE(ws_safety_monitor_is_output_allowed(&s_safety));
    s_expect_aborted(0u, WS_ABORT_SAFETY, NULL);
}

/* The opposite case: a fault that was over before the run began must not end it. */
static void test_an_old_fault_does_not_end_a_run_started_in_the_same_step(void)
{
    s_sample(WS_TEMP_FAULT_OPEN);
    TEST_ASSERT_TRUE(WS_OK(ws_safety_monitor_step(&s_safety)));
    s_sample(WS_TEMP_VALID);
    const ws_fault_cmd_t clear = { .fault_code = WS_FAULT_NONE, .actor = k_operator };
    TEST_ASSERT_TRUE(WS_OK(s_publish(WS_CMD_CLEAR_FAULT, 4u, &clear, sizeof(clear))));
    s_send_profile_cmd(WS_CMD_START_RUN, WS_PROFILE_ID_SAC305, 5u);
    TEST_ASSERT_TRUE(ws_oven_control_status(&s_oven).run_active);
    ws_run_started_msg_t started = { 0 };
    s_expect(WS_EVT_RUN_STARTED, 5u, &started, sizeof(started));
    s_expect_phase(WS_PHASE_PREHEAT, 0u, 15000);
    s_expect_nothing();
}

/* The fault event can be lost when the queue is full, so the permission is checked as well. */
static void test_losing_permission_ends_the_run_without_a_fault_event(void)
{
    s_start_run(WS_PROFILE_ID_SAC305);
    TEST_ASSERT_TRUE(WS_OK(ws_safety_monitor_vtable()->stop(&s_safety)));
    TEST_ASSERT_TRUE(WS_OK(ws_oven_control_step(&s_oven)));
    s_expect_aborted(0u, WS_ABORT_SAFETY, NULL);
}

static bool s_always_allowed(void *ctx)
{
    (void)ctx;
    return true;
}

static void test_a_silent_sensor_ends_the_run(void)
{
    s_start_run(WS_PROFILE_ID_SAC305);
    s_oven.cfg.heat_allowed = s_always_allowed; /* judge oven_control on its own */
    s_sim_us += UINT64_C(999000);
    TEST_ASSERT_TRUE(WS_OK(ws_oven_control_step(&s_oven)));
    TEST_ASSERT_TRUE(ws_oven_control_status(&s_oven).run_active);
    s_sim_us += UINT64_C(1000);
    TEST_ASSERT_TRUE(WS_OK(ws_oven_control_step(&s_oven)));
    s_expect_aborted(0u, WS_ABORT_SENSOR_LOST, NULL);
}

static void test_a_sample_stamped_after_the_step_began_is_fresh(void)
{
    const ws_temp_sample_msg_t msg = { .temp_centi_c = 2500,
                                       .raw_temp_centi_c = 2500,
                                       .sample_time_ms = s_now_ms() + 1u };
    TEST_ASSERT_TRUE(WS_OK(s_publish(WS_EVT_TEMPERATURE_SAMPLED, 0u, &msg, sizeof(msg))));
    s_start_run(WS_PROFILE_ID_SAC305);
}

static void test_an_oven_that_stays_cold_ends_the_run(void)
{
    s_oven.gains.kp_milli = 1000u; /* low duty, or safety_monitor (F15) would notice first */
    s_start_run(WS_PROFILE_ID_SAC305);
    /* 25 -> 150 C at 1.5 C/s is 83.3 s, then 120 s of patience. */
    for (uint32_t i = 0u; i < 2033u; ++i) {
        s_turn();
    }
    TEST_ASSERT_TRUE(ws_oven_control_status(&s_oven).run_active);
    s_turn();
    s_expect_aborted(0u, WS_ABORT_TOO_SLOW, NULL);
}

static void test_an_oven_that_stays_hot_ends_the_run(void)
{
    s_send_save(&k_custom, 1u);
    s_temp = 15000; /* already at the peak, so no waiting for the oven */
    s_turn();
    s_start_run(WS_PROFILE_ID_RAM);
    while (ws_oven_control_status(&s_oven).wants_heat) {
        s_turn();
    }
    s_drain();
    for (uint32_t i = 0u; i < 35999u; ++i) {
        s_turn();
    }
    TEST_ASSERT_TRUE(ws_oven_control_status(&s_oven).run_active);
    s_turn();
    s_expect_aborted(0u, WS_ABORT_COOL_TIMEOUT, NULL);
}

static void test_ram_profile_round_trip(void)
{
    ws_profile_t out = { 0 };
    TEST_ASSERT_FALSE(ws_oven_control_get_profile(&s_oven, WS_PROFILE_ID_RAM, &out));

    s_send_save(&k_custom, 21u);
    ws_profile_event_t saved = { 0 };
    s_expect(WS_EVT_PROFILE_SAVED, 21u, &saved, sizeof(saved));
    TEST_ASSERT_EQUAL_UINT8(WS_PROFILE_ID_RAM, saved.profile_id);
    TEST_ASSERT_EQUAL_UINT8(7u, saved.actor.account_id);
    TEST_ASSERT_TRUE(ws_oven_control_get_profile(&s_oven, WS_PROFILE_ID_RAM, &out));
    TEST_ASSERT_EQUAL_MEMORY(&k_custom, &out, sizeof(out));

    /* Edit it, and run what was edited. */
    ws_profile_t edited = k_custom;
    edited.segments[0].target_centi_c = 11000;
    s_send_save(&edited, 22u);
    s_drain();
    s_send_profile_cmd(WS_CMD_START_RUN, WS_PROFILE_ID_RAM, 23u);
    ws_run_started_msg_t started = { 0 };
    s_expect(WS_EVT_RUN_STARTED, 23u, &started, sizeof(started));
    s_expect_phase(WS_PHASE_SOAK, 0u, 11000);
}

static void test_refused_saves_change_nothing(void)
{
    s_send_save(&k_custom, 1u);
    s_drain();

    ws_profile_t bad = k_custom;
    bad.segments[1].target_centi_c = WS_CFG_PROFILE_MAX_TARGET_CENTI_C + 1;
    s_send_save(&bad, 2u);
    s_expect_rejected(WS_CMD_SAVE_PROFILE, 2u, WS_OVEN_CONTROL_PROFILE_INVALID);

    bad = k_custom;
    bad.id = WS_PROFILE_ID_SAC305; /* built in: read-only */
    s_send_save(&bad, 3u);
    s_expect_rejected(WS_CMD_SAVE_PROFILE, 3u, WS_OVEN_CONTROL_PROFILE_INVALID);

    s_start_run(WS_PROFILE_ID_RAM);
    bad = k_custom;
    bad.segments[0].hold_s = 9u;
    s_send_save(&bad, 4u);
    s_expect_rejected(WS_CMD_SAVE_PROFILE, 4u, WS_OVEN_CONTROL_RUN_STATE_CONFLICT);

    ws_profile_t out = { 0 };
    TEST_ASSERT_TRUE(ws_oven_control_get_profile(&s_oven, WS_PROFILE_ID_RAM, &out));
    TEST_ASSERT_EQUAL_MEMORY(&k_custom, &out, sizeof(out));
}

static void test_select_profile(void)
{
    TEST_ASSERT_EQUAL_UINT8(WS_PROFILE_ID_NONE, ws_oven_control_status(&s_oven).selected_id);
    s_send_profile_cmd(WS_CMD_SELECT_PROFILE, WS_PROFILE_ID_SN63PB37, 1u);
    ws_profile_event_t selected = { 0 };
    s_expect(WS_EVT_PROFILE_SELECTED, 1u, &selected, sizeof(selected));
    TEST_ASSERT_EQUAL_UINT8(WS_PROFILE_ID_SN63PB37, selected.profile_id);

    s_send_profile_cmd(WS_CMD_SELECT_PROFILE, WS_PROFILE_ID_RAM, 2u); /* empty slot */
    s_expect_rejected(WS_CMD_SELECT_PROFILE, 2u, WS_OVEN_CONTROL_PROFILE_INVALID);
    TEST_ASSERT_EQUAL_UINT8(WS_PROFILE_ID_SN63PB37, ws_oven_control_status(&s_oven).selected_id);

    s_start_run(WS_PROFILE_ID_SAC305);
    TEST_ASSERT_EQUAL_UINT8(WS_PROFILE_ID_SAC305, ws_oven_control_status(&s_oven).selected_id);
    s_send_profile_cmd(WS_CMD_SELECT_PROFILE, WS_PROFILE_ID_SN63PB37, 3u);
    s_expect_rejected(WS_CMD_SELECT_PROFILE, 3u, WS_OVEN_CONTROL_RUN_STATE_CONFLICT);
}

static void test_stop_ends_the_run_and_restart_is_clean(void)
{
    const ws_isystem_t *oven = ws_oven_control_vtable();
    s_send_save(&k_custom, 1u);
    s_start_run(WS_PROFILE_ID_RAM);
    TEST_ASSERT_TRUE(WS_FAILED(ws_oven_control_setup(&s_oven, &k_cfg)));
    TEST_ASSERT_TRUE(WS_FAILED(oven->initialize(&s_oven, &k_cfg, NULL, 0u)));
    TEST_ASSERT_TRUE(ws_oven_control_status(&s_oven).run_active);

    TEST_ASSERT_TRUE(WS_OK(oven->stop(&s_oven)));
    s_expect_aborted(0u, WS_ABORT_STOPPED, NULL);
    TEST_ASSERT_TRUE(WS_FAILED(ws_oven_control_step(&s_oven)));

    /* A StartRun that was waiting while the system was stopped must not start a run. */
    const ws_profile_cmd_t cmd = { .profile_id = WS_PROFILE_ID_SAC305, .actor = k_operator };
    TEST_ASSERT_TRUE(WS_OK(s_publish(WS_CMD_START_RUN, 2u, &cmd, sizeof(cmd))));
    TEST_ASSERT_TRUE(WS_OK(oven->initialize(&s_oven, &k_cfg, NULL, 0u)));
    TEST_ASSERT_TRUE(WS_OK(oven->start(&s_oven)));
    s_turn();
    TEST_ASSERT_FALSE(ws_oven_control_status(&s_oven).run_active);
    s_expect_nothing();

    ws_profile_t out = { 0 };
    TEST_ASSERT_TRUE(ws_oven_control_get_profile(&s_oven, WS_PROFILE_ID_RAM, &out));
    s_start_run(WS_PROFILE_ID_RAM);
}

static void test_a_full_queue_tells_the_sender(void)
{
    const ws_abort_run_cmd_t cmd = { .actor = k_operator };
    for (uint32_t i = 0u; i < WS_OVEN_CONTROL_QUEUE_DEPTH; ++i) {
        TEST_ASSERT_TRUE(WS_OK(s_publish(WS_CMD_ABORT_RUN, 1u, &cmd, sizeof(cmd))));
    }
    TEST_ASSERT_EQUAL(WS_BUS_REJECTED, s_publish(WS_CMD_ABORT_RUN, 1u, &cmd, sizeof(cmd)).code);
}

/* A failed publish of a sample would keep the app from feeding the watchdog. */
static void test_oven_control_never_makes_a_sample_fail(void)
{
    const ws_abort_run_cmd_t cmd = { .actor = k_operator };
    for (uint32_t i = 0u; i < WS_OVEN_CONTROL_QUEUE_DEPTH; ++i) {
        TEST_ASSERT_TRUE(WS_OK(s_publish(WS_CMD_ABORT_RUN, 1u, &cmd, sizeof(cmd))));
    }
    s_sample(WS_TEMP_VALID); /* asserts that the publish worked */

    TEST_ASSERT_TRUE(WS_OK(ws_oven_control_vtable()->stop(&s_oven)));
    for (uint32_t i = 0u; i < 50u; ++i) {
        s_sample(WS_TEMP_VALID);
    }
}

static void test_waiting_samples_never_block_an_abort(void)
{
    s_start_run(WS_PROFILE_ID_SAC305);
    for (uint32_t i = 0u; i < 50u; ++i) {
        s_sample(WS_TEMP_VALID);
    }
    s_send_abort(9u);
    s_expect_aborted(9u, WS_ABORT_REQUESTED, NULL);
}

/* The clock distance wraps after 25 days; an old reading must not look new again. */
static void test_an_old_sample_never_becomes_fresh_again(void)
{
    s_oven.cfg.heat_allowed = s_always_allowed; /* judge oven_control on its own */
    s_sim_us += UINT64_C(2000000);
    TEST_ASSERT_TRUE(WS_OK(ws_oven_control_step(&s_oven)));
    s_sim_us += UINT64_C(26) * 86400u * 1000000u;
    s_send_profile_cmd(WS_CMD_START_RUN, WS_PROFILE_ID_SAC305, 1u);
    s_expect_rejected(WS_CMD_START_RUN, 1u, WS_OVEN_CONTROL_SENSOR_NOT_READY);
}

/** Restart oven_control with a lower temperature limit. */
static void s_restart_with_max_target(ws_temp_centi_c_t max_target)
{
    const ws_isystem_t *oven = ws_oven_control_vtable();
    ws_oven_control_cfg_t cfg = k_cfg;
    cfg.limits.max_target_centi_c = max_target;
    TEST_ASSERT_TRUE(WS_OK(oven->stop(&s_oven)));
    TEST_ASSERT_TRUE(WS_OK(oven->initialize(&s_oven, &cfg, NULL, 0u)));
    TEST_ASSERT_TRUE(WS_OK(oven->start(&s_oven)));
    s_turn();
    s_drain();
}

static void test_tighter_limits_retire_the_saved_profile(void)
{
    s_send_save(&k_custom, 1u);
    s_send_profile_cmd(WS_CMD_SELECT_PROFILE, WS_PROFILE_ID_RAM, 2u);
    TEST_ASSERT_EQUAL_UINT8(WS_PROFILE_ID_RAM, ws_oven_control_status(&s_oven).selected_id);

    s_restart_with_max_target(15000); /* still fits: stays selected */
    TEST_ASSERT_EQUAL_UINT8(WS_PROFILE_ID_RAM, ws_oven_control_status(&s_oven).selected_id);

    /* The new limits count from setup on, not only once the system runs again. */
    ws_oven_control_cfg_t tight = k_cfg;
    tight.limits.max_target_centi_c = 14999;
    TEST_ASSERT_TRUE(WS_OK(ws_oven_control_vtable()->stop(&s_oven)));
    TEST_ASSERT_TRUE(WS_OK(ws_oven_control_setup(&s_oven, &tight)));
    TEST_ASSERT_EQUAL_UINT8(WS_PROFILE_ID_NONE, ws_oven_control_status(&s_oven).selected_id);
    TEST_ASSERT_TRUE(WS_OK(ws_oven_control_vtable()->initialize(&s_oven, NULL, NULL, 0u)));
    TEST_ASSERT_TRUE(WS_OK(ws_oven_control_vtable()->start(&s_oven)));
    s_drain();
    TEST_ASSERT_EQUAL_UINT8(WS_PROFILE_ID_NONE, ws_oven_control_status(&s_oven).selected_id);
    s_send_profile_cmd(WS_CMD_SELECT_PROFILE, WS_PROFILE_ID_RAM, 3u);
    s_expect_rejected(WS_CMD_SELECT_PROFILE, 3u, WS_OVEN_CONTROL_PROFILE_OUT_OF_RANGE);
}

/* A default profile the oven will not run must not look usable, and the user must be told why. */
static void test_a_default_profile_outside_the_limits_is_blocked_with_a_warning(void)
{
    const ws_isystem_t *oven = ws_oven_control_vtable();
    ws_profile_t out = { 0 };
    TEST_ASSERT_EQUAL(WS_HEALTH_HEALTHY, oven->health(&s_oven).state);
    s_send_profile_cmd(WS_CMD_SELECT_PROFILE, WS_PROFILE_ID_SAC305, 1u);

    static ws_queue_t health_obs;
    WS_BUS_QUEUE_STORAGE(health_storage, 8u, 32u);
    static const char *const k_health[] = { WS_EVT_HEALTH_CHANGED };
    const ws_queue_cfg_t health_cfg = {
        .depth = 8u,
        .payload_size = 32u,
        .overflow = WS_OVERFLOW_REJECT,
        .filters = k_health,
        .filter_count = 1u,
        .storage = &health_storage,
    };
    health_obs = (ws_queue_t){ 0 };
    TEST_ASSERT_TRUE(WS_OK(ws_bus_subscribe(&s_bus, &health_cfg, &health_obs)));

    s_restart_with_max_target(23999); /* SAC305 peaks at 240 C, Sn63Pb37 at 210 C */
    TEST_ASSERT_EQUAL(WS_HEALTH_DEGRADED, oven->health(&s_oven).state);
    TEST_ASSERT_EQUAL_STRING("a default profile is set outside the allowed range",
                             oven->health(&s_oven).detail);
    ws_msg_header_t hdr = { 0 };
    ws_health_changed_msg_t msg = { 0 };
    uint16_t len = 0u;
    TEST_ASSERT_TRUE(WS_OK(ws_bus_receive(&health_obs, &hdr, &msg, sizeof(msg), &len)));
    TEST_ASSERT_EQUAL(WS_HEALTH_STOPPED, msg.state);
    TEST_ASSERT_TRUE(WS_OK(ws_bus_receive(&health_obs, &hdr, &msg, sizeof(msg), &len)));
    TEST_ASSERT_EQUAL(WS_HEALTH_DEGRADED, msg.state);

    TEST_ASSERT_EQUAL_UINT8(WS_PROFILE_ID_NONE, ws_oven_control_status(&s_oven).selected_id);
    TEST_ASSERT_FALSE(ws_oven_control_get_profile(&s_oven, WS_PROFILE_ID_SAC305, &out));
    s_send_profile_cmd(WS_CMD_SELECT_PROFILE, WS_PROFILE_ID_SAC305, 2u);
    s_expect_rejected(WS_CMD_SELECT_PROFILE, 2u, WS_OVEN_CONTROL_PROFILE_OUT_OF_RANGE);
    s_send_profile_cmd(WS_CMD_START_RUN, WS_PROFILE_ID_SAC305, 3u);
    s_expect_rejected(WS_CMD_START_RUN, 3u, WS_OVEN_CONTROL_PROFILE_OUT_OF_RANGE);

    /* The one that still fits works as before. */
    TEST_ASSERT_TRUE(ws_oven_control_get_profile(&s_oven, WS_PROFILE_ID_SN63PB37, &out));
    s_start_run(WS_PROFILE_ID_SN63PB37);
    s_send_abort(4u);

    /* Limits that fit again clear the warning. */
    s_restart_with_max_target(24000);
    TEST_ASSERT_EQUAL(WS_HEALTH_HEALTHY, oven->health(&s_oven).state);
    s_start_run(WS_PROFILE_ID_SAC305);
}

static void test_status_is_blank_when_idle(void)
{
    s_send_save(&k_custom, 1u);
    s_temp = 15000;
    s_turn();
    s_start_run(WS_PROFILE_ID_RAM);
    while (ws_oven_control_status(&s_oven).segment_index == 0u) {
        s_turn();
    }
    s_drain();
    s_send_abort(2u);
    ws_run_aborted_msg_t msg = { 0 };
    s_expect_aborted(2u, WS_ABORT_REQUESTED, &msg);
    TEST_ASSERT_EQUAL_UINT8(1u, msg.segment_index); /* the event still says where it ended */
    const ws_oven_control_status_t st = ws_oven_control_status(&s_oven);
    TEST_ASSERT_EQUAL_UINT8(0u, st.segment_index);
    TEST_ASSERT_EQUAL_INT32(0, st.setpoint_centi_c);
    TEST_ASSERT_EQUAL(WS_PHASE_NONE, st.phase);
    TEST_ASSERT_EQUAL_INT32(0, ws_profile_engine_target(&s_oven.engine));
}

static void test_config_validation(void)
{
    static ws_oven_control_t sys;
    const ws_isystem_t *oven = ws_oven_control_vtable();
    sys = (ws_oven_control_t){ 0 };
    TEST_ASSERT_TRUE(WS_FAILED(oven->start(&sys)));
    TEST_ASSERT_TRUE(WS_FAILED(oven->initialize(&sys, NULL, NULL, 0u)));
    ws_oven_control_cfg_t bad = k_cfg;
    bad.heat_allowed = NULL;
    TEST_ASSERT_TRUE(WS_FAILED(ws_oven_control_setup(&sys, &bad)));
    bad = k_cfg;
    bad.sample_timeout_ms = 0u;
    TEST_ASSERT_TRUE(WS_FAILED(ws_oven_control_setup(&sys, &bad)));
    bad = k_cfg;
    bad.limits.max_ramp_centi_c_per_s = 0u;
    TEST_ASSERT_TRUE(WS_FAILED(ws_oven_control_setup(&sys, &bad)));
    const uint8_t override = 1u;
    TEST_ASSERT_TRUE(WS_FAILED(oven->initialize(&sys, &k_cfg, &override, 1u)));
    /* The commands already belong to s_oven, and a command can have only one handler. */
    TEST_ASSERT_TRUE(WS_FAILED(oven->initialize(&sys, &k_cfg, NULL, 0u)));
    TEST_ASSERT_EQUAL(WS_HEALTH_FAILED, oven->health(&sys).state);
    TEST_ASSERT_TRUE(WS_FAILED(oven->start(&sys)));
}

/* ---- Control loop (P3.S2.T2) ---- */

/** Subscribe a second observer to one event type. */
static ws_queue_t s_extra;
WS_BUS_QUEUE_STORAGE(s_extra_storage, 64u, 32u);

static void s_watch(const char *type)
{
    static const char *filter[1];
    filter[0] = type;
    const ws_queue_cfg_t cfg = {
        .depth = 64u,
        .payload_size = 32u,
        .overflow = WS_OVERFLOW_DROP_OLDEST,
        .filters = filter,
        .filter_count = 1u,
        .storage = &s_extra_storage,
    };
    s_extra = (ws_queue_t){ 0 };
    TEST_ASSERT_TRUE(WS_OK(ws_bus_subscribe(&s_bus, &cfg, &s_extra)));
}

static bool s_next_window(ws_heater_window_msg_t *out)
{
    ws_msg_header_t hdr = { 0 };
    uint16_t len = 0u;
    return WS_OK(ws_bus_receive(&s_extra, &hdr, out, sizeof(*out), &len));
}

static void test_the_loop_runs_once_per_second_and_reports_it(void)
{
    s_oven.gains = (ws_pid_gains_t){ .kp_milli = 100000u }; /* 100 permille per C */
    s_watch(WS_EVT_HEATER_WINDOW_UPDATED);
    s_send_profile_cmd(WS_CMD_START_RUN, WS_PROFILE_ID_SAC305, 1u);
    TEST_ASSERT_EQUAL_UINT32(1u, s_heater.duty_calls); /* at once: the setpoint is 25 C */
    TEST_ASSERT_EQUAL_UINT16(0u, s_heater.duty);

    for (uint32_t i = 0u; i < 9u; ++i) {
        s_turn();
    }
    TEST_ASSERT_EQUAL_UINT32(1u, s_heater.duty_calls);
    s_turn();
    TEST_ASSERT_EQUAL_UINT32(2u, s_heater.duty_calls);
    TEST_ASSERT_EQUAL_UINT16(150u, s_heater.duty); /* 1.5 C behind after one second */
    TEST_ASSERT_EQUAL_UINT16(150u, ws_oven_control_status(&s_oven).duty_permille);

    ws_heater_window_msg_t win = { 0 };
    TEST_ASSERT_TRUE(s_next_window(&win));
    TEST_ASSERT_EQUAL_UINT8(1u, win.output_commanded_on);
    TEST_ASSERT_TRUE(s_next_window(&win));
    TEST_ASSERT_EQUAL_UINT8(1u, win.output_commanded_on);
    TEST_ASSERT_EQUAL_UINT8(15u, win.duty_percent);
    TEST_ASSERT_EQUAL_UINT16(2000u, win.window_ms);
    TEST_ASSERT_EQUAL_UINT32(s_now_ms(), win.update_time_ms);
    TEST_ASSERT_FALSE(s_next_window(&win));

    s_send_abort(2u);
    TEST_ASSERT_TRUE(s_next_window(&win));
    TEST_ASSERT_EQUAL_UINT8(0u, win.output_commanded_on);
    TEST_ASSERT_EQUAL_UINT8(0u, win.duty_percent);
    for (uint32_t i = 0u; i < 20u; ++i) {
        s_turn();
    }
    TEST_ASSERT_FALSE(s_next_window(&win)); /* reported once */
}

/* A short pause must not restart the safety rate-of-rise check; a long one counts as OFF. */
static void test_a_short_pause_still_counts_as_heating(void)
{
    s_oven.gains = (ws_pid_gains_t){ .kp_milli = 100000u };
    s_watch(WS_EVT_HEATER_WINDOW_UPDATED);
    s_start_run(WS_PROFILE_ID_SAC305);
    s_temp = 10000; /* far too hot: duty 0 from now on */
    ws_heater_window_msg_t win = { 0 };
    while (s_next_window(&win)) {
    }
    for (uint32_t second = 1u; second <= 7u; ++second) {
        for (uint32_t i = 0u; i < 10u; ++i) {
            s_turn();
        }
        TEST_ASSERT_TRUE(s_next_window(&win));
        TEST_ASSERT_EQUAL_UINT8(0u, win.duty_percent);
        TEST_ASSERT_EQUAL_UINT8((second < 5u) ? 1u : 0u, win.output_commanded_on);
    }
    s_temp = 2500; /* and heating again is reported again */
    for (uint32_t i = 0u; i < 10u; ++i) {
        s_turn();
    }
    TEST_ASSERT_TRUE(s_next_window(&win));
    TEST_ASSERT_EQUAL_UINT8(1u, win.output_commanded_on);
}

static void test_a_heater_that_does_not_obey_ends_the_run(void)
{
    s_start_run(WS_PROFILE_ID_SAC305);
    s_heater.result = WS_OVEN_HEATER_INHIBITED;
    for (uint32_t i = 0u; i < 10u; ++i) {
        s_turn();
    }
    s_expect_aborted(0u, WS_ABORT_OUTPUT_INHIBITED, NULL);

    s_heater.result = WS_OVEN_HEATER_FAULT;
    s_send_profile_cmd(WS_CMD_START_RUN, WS_PROFILE_ID_SAC305, 1u);
    ws_run_started_msg_t started = { 0 };
    s_expect(WS_EVT_RUN_STARTED, 1u, &started, sizeof(started));
    s_expect_phase(WS_PHASE_PREHEAT, 0u, 15000);
    s_expect_aborted(0u, WS_ABORT_OUTPUT_FAULT, NULL);
}

static void test_a_new_run_forgets_the_old_integral(void)
{
    s_oven.gains = (ws_pid_gains_t){ .kp_milli = 1u, .ki_milli = 10000u };
    s_start_run(WS_PROFILE_ID_SAC305);
    for (uint32_t i = 0u; i < 100u; ++i) {
        s_turn();
    }
    TEST_ASSERT_GREATER_THAN_UINT16(300u, s_heater.duty);
    s_send_abort(1u);
    s_start_run(WS_PROFILE_ID_SAC305);
    TEST_ASSERT_EQUAL_UINT16(0u, s_heater.duty);
}

static void s_send_override(ws_temp_centi_c_t target, bool clear, uint32_t cid)
{
    const ws_override_setpoint_cmd_t cmd = {
        .target_centi_c = target,
        .clear = clear ? 1u : 0u,
        .actor = k_operator,
    };
    TEST_ASSERT_TRUE(WS_OK(s_publish(WS_CMD_OVERRIDE_SETPOINT, cid, &cmd, sizeof(cmd))));
    s_step();
}

static void test_override_command(void)
{
    s_send_override(16000, false, 1u);
    s_expect_rejected(WS_CMD_OVERRIDE_SETPOINT, 1u, WS_OVEN_CONTROL_RUN_STATE_CONFLICT);

    s_start_run(WS_PROFILE_ID_SAC305);
    s_send_override(25001, false, 2u);
    s_expect_rejected(WS_CMD_OVERRIDE_SETPOINT, 2u, WS_OVEN_CONTROL_VALUE_OUT_OF_RANGE);
    s_send_override(0, true, 3u); /* nothing to clear */
    s_expect_rejected(WS_CMD_OVERRIDE_SETPOINT, 3u, WS_OVEN_CONTROL_RUN_STATE_CONFLICT);

    s_send_override(16000, false, 4u);
    ws_setpoint_overridden_msg_t msg = { 0 };
    s_expect(WS_EVT_SETPOINT_OVERRIDDEN, 4u, &msg, sizeof(msg));
    TEST_ASSERT_EQUAL_UINT8(WS_PROFILE_ID_SAC305, msg.profile_id);
    TEST_ASSERT_EQUAL_UINT8(0u, msg.segment_index);
    TEST_ASSERT_EQUAL_UINT8(1u, msg.active);
    TEST_ASSERT_EQUAL_INT32(16000, msg.target_centi_c);
    TEST_ASSERT_EQUAL_UINT8(7u, msg.actor.account_id);
    TEST_ASSERT_TRUE(ws_oven_control_status(&s_oven).overridden);

    s_send_override(0, true, 5u);
    s_expect(WS_EVT_SETPOINT_OVERRIDDEN, 5u, &msg, sizeof(msg));
    TEST_ASSERT_EQUAL_UINT8(0u, msg.active);
    TEST_ASSERT_EQUAL_INT32(15000, msg.target_centi_c);
    TEST_ASSERT_FALSE(ws_oven_control_status(&s_oven).overridden);

    /* It dies with the run, and it never reaches the profile. */
    s_send_override(16000, false, 6u);
    s_send_abort(7u);
    TEST_ASSERT_FALSE(ws_oven_control_status(&s_oven).overridden);
    s_drain();
    s_send_profile_cmd(WS_CMD_START_RUN, WS_PROFILE_ID_SAC305, 8u);
    ws_run_started_msg_t started = { 0 };
    s_expect(WS_EVT_RUN_STARTED, 8u, &started, sizeof(started));
    s_expect_phase(WS_PHASE_PREHEAT, 0u, 15000);
}

/* The override ramps from the measured temperature, so it needs one it can trust. */
static void test_override_needs_a_fresh_temperature(void)
{
    s_oven.cfg.heat_allowed = s_always_allowed;
    s_start_run(WS_PROFILE_ID_SAC305);
    s_sim_us += UINT64_C(1000000);
    const ws_override_setpoint_cmd_t cmd = { .target_centi_c = 16000, .actor = k_operator };
    TEST_ASSERT_TRUE(WS_OK(s_publish(WS_CMD_OVERRIDE_SETPOINT, 1u, &cmd, sizeof(cmd))));
    TEST_ASSERT_TRUE(WS_OK(ws_oven_control_step(&s_oven)));
    ws_command_rejected_msg_t msg = { 0 };
    s_expect(WS_EVT_COMMAND_REJECTED, 1u, &msg, sizeof(msg));
    TEST_ASSERT_EQUAL(WS_OVEN_CONTROL_SENSOR_NOT_READY, msg.error);
    s_expect_aborted(0u, WS_ABORT_SENSOR_LOST, NULL);
}

static void s_send_settings(uint32_t kp_milli, uint16_t window_ms, ws_actor_t actor, uint32_t cid)
{
    const ws_set_control_settings_cmd_t cmd = {
        .gains = { .kp_milli = kp_milli, .ki_milli = 5u, .kd_milli = 6u },
        .window_ms = window_ms,
        .actor = actor,
    };
    TEST_ASSERT_TRUE(WS_OK(s_publish(WS_CMD_SET_CONTROL_SETTINGS, cid, &cmd, sizeof(cmd))));
    s_step();
}

static void s_expect_settings(uint32_t cid, uint32_t kp_milli, uint16_t window_ms)
{
    ws_control_settings_changed_msg_t msg = { 0 };
    s_expect(WS_EVT_CONTROL_SETTINGS_CHANGED, cid, &msg, sizeof(msg));
    TEST_ASSERT_EQUAL_UINT32(kp_milli, msg.gains.kp_milli);
    TEST_ASSERT_EQUAL_UINT32(5u, msg.gains.ki_milli);
    TEST_ASSERT_EQUAL_UINT32(6u, msg.gains.kd_milli);
    TEST_ASSERT_EQUAL_UINT16(window_ms, msg.window_ms);
    const ws_oven_control_status_t st = ws_oven_control_status(&s_oven);
    TEST_ASSERT_EQUAL_MEMORY(&msg.gains, &st.gains, sizeof(st.gains));
    TEST_ASSERT_EQUAL_UINT16(window_ms, st.window_ms);
}

static const ws_actor_t k_admin = { .role = WS_ROLE_ADMIN, .account_id = 7u };

static void test_settings_while_idle(void)
{
    s_heater.window_ms = 0u;
    s_send_settings(1234u, 2000u, k_operator, 1u); /* same window: the heater is left alone */
    s_expect_settings(1u, 1234u, 2000u);
    TEST_ASSERT_EQUAL_UINT32(0u, s_heater.window_ms);
    s_send_settings(1234u, 1000u, k_operator, 2u);
    s_expect_settings(2u, 1234u, 1000u);
    TEST_ASSERT_EQUAL_UINT32(1000u, s_heater.window_ms);
    s_send_settings(1234u, 5000u, k_operator, 3u);
    s_expect_settings(3u, 1234u, 5000u);

    s_send_settings(1u, 999u, k_operator, 4u);
    s_expect_rejected(WS_CMD_SET_CONTROL_SETTINGS, 4u, WS_OVEN_CONTROL_VALUE_OUT_OF_RANGE);
    s_send_settings(1u, 5001u, k_operator, 5u);
    s_expect_rejected(WS_CMD_SET_CONTROL_SETTINGS, 5u, WS_OVEN_CONTROL_VALUE_OUT_OF_RANGE);
    s_send_settings(0u, 2000u, k_operator, 6u); /* no Kp */
    s_expect_rejected(WS_CMD_SET_CONTROL_SETTINGS, 6u, WS_OVEN_CONTROL_VALUE_OUT_OF_RANGE);
    s_heater.refuse_window = true; /* the driver cannot use it */
    s_send_settings(1u, 2010u, k_operator, 7u);
    s_expect_rejected(WS_CMD_SET_CONTROL_SETTINGS, 7u, WS_OVEN_CONTROL_VALUE_OUT_OF_RANGE);

    /* Refused means nothing changed. */
    const ws_oven_control_status_t st = ws_oven_control_status(&s_oven);
    TEST_ASSERT_EQUAL_UINT32(1234u, st.gains.kp_milli);
    TEST_ASSERT_EQUAL_UINT16(5000u, st.window_ms);
}

static void s_start_tuning(ws_actor_t actor, uint32_t cid)
{
    const ws_profile_cmd_t cmd = {
        .profile_id = WS_PROFILE_ID_SAC305,
        .tuning = 1u,
        .actor = actor,
    };
    TEST_ASSERT_TRUE(WS_OK(s_publish(WS_CMD_START_RUN, cid, &cmd, sizeof(cmd))));
    s_step();
}

static void test_settings_during_a_run_need_an_admin_tuning_run(void)
{
    s_start_run(WS_PROFILE_ID_SAC305); /* a normal run: refused, even for an admin */
    s_send_settings(1234u, 2000u, k_admin, 1u);
    s_expect_rejected_from(WS_CMD_SET_CONTROL_SETTINGS, 1u, WS_OVEN_CONTROL_RUN_STATE_CONFLICT,
                           WS_ROLE_ADMIN);
    TEST_ASSERT_FALSE(ws_oven_control_status(&s_oven).tuning);
    s_send_abort(2u);
    s_drain();

    s_start_tuning(k_operator, 3u);
    s_expect_rejected(WS_CMD_START_RUN, 3u, WS_OVEN_CONTROL_NOT_PERMITTED);
    s_start_tuning((ws_actor_t){ .role = WS_ROLE_SYSTEM }, 4u);
    s_drain();
    TEST_ASSERT_FALSE(ws_oven_control_status(&s_oven).run_active);

    s_start_tuning(k_admin, 5u);
    ws_run_started_msg_t started = { 0 };
    s_expect(WS_EVT_RUN_STARTED, 5u, &started, sizeof(started));
    TEST_ASSERT_EQUAL_UINT8(1u, started.tuning);
    TEST_ASSERT_TRUE(ws_oven_control_status(&s_oven).tuning);
    s_drain();

    s_send_settings(1234u, 2000u, k_operator, 6u);
    s_expect_rejected(WS_CMD_SET_CONTROL_SETTINGS, 6u, WS_OVEN_CONTROL_NOT_PERMITTED);
    s_send_settings(1234u, 1000u, k_admin, 7u); /* the window waits until the run is over */
    s_expect_rejected_from(WS_CMD_SET_CONTROL_SETTINGS, 7u, WS_OVEN_CONTROL_RUN_STATE_CONFLICT,
                           WS_ROLE_ADMIN);
    s_send_settings(1234u, 2000u, k_admin, 8u);
    s_expect_settings(8u, 1234u, 2000u);

    /* The permission ends with the run. */
    s_send_abort(9u);
    TEST_ASSERT_FALSE(ws_oven_control_status(&s_oven).tuning);
    s_start_run(WS_PROFILE_ID_SAC305);
    s_send_settings(99u, 2000u, k_admin, 10u);
    s_expect_rejected_from(WS_CMD_SET_CONTROL_SETTINGS, 10u, WS_OVEN_CONTROL_RUN_STATE_CONFLICT,
                           WS_ROLE_ADMIN);
}

static void s_change_limits(ws_temp_centi_c_t max_temp, ws_temp_centi_c_t slope, uint32_t stale)
{
    s_limits = (ws_safety_limits_t){ .max_temp_centi_c = max_temp,
                                     .max_runaway_slope_centi_c_per_min = slope,
                                     .sensor_stale_timeout_ms = stale };
    s_step();
}

/* Changed while oven_control was stopped, or before it was set up again: it must still notice. */
static void test_safety_limits_apply_after_a_restart(void)
{
    const ws_isystem_t *oven = ws_oven_control_vtable();
    TEST_ASSERT_TRUE(WS_OK(oven->stop(&s_oven)));
    s_limits.max_temp_centi_c = 26000;
    TEST_ASSERT_TRUE(WS_OK(oven->start(&s_oven)));
    TEST_ASSERT_EQUAL(WS_HEALTH_DEGRADED, oven->health(&s_oven).state);
    s_send_profile_cmd(WS_CMD_START_RUN, WS_PROFILE_ID_SAC305, 1u);
    s_expect_rejected(WS_CMD_START_RUN, 1u, WS_OVEN_CONTROL_PROFILE_OUT_OF_RANGE);

    TEST_ASSERT_TRUE(WS_OK(oven->stop(&s_oven)));
    TEST_ASSERT_TRUE(WS_OK(oven->initialize(&s_oven, &k_cfg, NULL, 0u)));
    TEST_ASSERT_TRUE(WS_OK(oven->start(&s_oven)));
    TEST_ASSERT_EQUAL(WS_HEALTH_DEGRADED, oven->health(&s_oven).state);
}

static void test_profile_limits_follow_the_safety_limits(void)
{
    const ws_isystem_t *oven = ws_oven_control_vtable();
    s_send_profile_cmd(WS_CMD_SELECT_PROFILE, WS_PROFILE_ID_SAC305, 1u);
    s_change_limits(27000, 24000, 1000u); /* 240 C still fits, exactly */
    TEST_ASSERT_EQUAL(WS_HEALTH_HEALTHY, oven->health(&s_oven).state);
    TEST_ASSERT_EQUAL_UINT8(WS_PROFILE_ID_SAC305, ws_oven_control_status(&s_oven).selected_id);

    s_change_limits(26999, 24000, 1000u);
    s_drain();
    TEST_ASSERT_EQUAL(WS_HEALTH_DEGRADED, oven->health(&s_oven).state);
    TEST_ASSERT_EQUAL_UINT8(WS_PROFILE_ID_NONE, ws_oven_control_status(&s_oven).selected_id);
    s_send_profile_cmd(WS_CMD_START_RUN, WS_PROFILE_ID_SAC305, 2u);
    s_expect_rejected(WS_CMD_START_RUN, 2u, WS_OVEN_CONTROL_PROFILE_OUT_OF_RANGE);
    s_send_profile_cmd(WS_CMD_SELECT_PROFILE, WS_PROFILE_ID_SN63PB37, 3u);
    TEST_ASSERT_EQUAL_UINT8(WS_PROFILE_ID_SN63PB37, ws_oven_control_status(&s_oven).selected_id);

    /* 2.5 C/s trip less the 1 C/s margin is exactly the 1.5 C/s the profiles need. */
    s_change_limits(28000, 15000, 1000u);
    TEST_ASSERT_EQUAL(WS_HEALTH_HEALTHY, oven->health(&s_oven).state);
    s_change_limits(28000, 14999, 1000u);
    TEST_ASSERT_EQUAL(WS_HEALTH_DEGRADED, oven->health(&s_oven).state);

    /* Nonsense blocks everything, and looser limits never widen the configured ones. */
    s_change_limits(1, 1, 1000u);
    TEST_ASSERT_EQUAL(WS_HEALTH_DEGRADED, oven->health(&s_oven).state);
    s_change_limits(99999, 99999, 99999u);
    TEST_ASSERT_EQUAL(WS_HEALTH_HEALTHY, oven->health(&s_oven).state);
    s_drain();
    ws_profile_t hot = k_custom;
    hot.segments[1].target_centi_c = WS_CFG_PROFILE_MAX_TARGET_CENTI_C + 1;
    s_send_save(&hot, 4u);
    s_expect_rejected(WS_CMD_SAVE_PROFILE, 4u, WS_OVEN_CONTROL_PROFILE_INVALID);
    hot = k_custom;
    hot.segments[1].ramp_centi_c_per_s = WS_CFG_PROFILE_MAX_RAMP_CENTI_C_PER_S + 1u;
    s_send_save(&hot, 5u);
    s_expect_rejected(WS_CMD_SAVE_PROFILE, 5u, WS_OVEN_CONTROL_PROFILE_INVALID);

    /* A shorter sensor timeout applies here as well, also when nothing else changes. */
    s_change_limits(28000, 24000, 1000u);
    s_change_limits(28000, 24000, 500u);
    s_oven.cfg.heat_allowed = s_always_allowed;
    s_start_run(WS_PROFILE_ID_SAC305);
    s_sim_us += UINT64_C(499000);
    TEST_ASSERT_TRUE(WS_OK(ws_oven_control_step(&s_oven)));
    TEST_ASSERT_TRUE(ws_oven_control_status(&s_oven).run_active);
    s_sim_us += UINT64_C(1000);
    TEST_ASSERT_TRUE(WS_OK(ws_oven_control_step(&s_oven)));
    s_expect_aborted(0u, WS_ABORT_SENSOR_LOST, NULL);
}

static void test_control_config_validation(void)
{
    static ws_oven_control_t sys;
    sys = (ws_oven_control_t){ 0 };
    TEST_ASSERT_TRUE(WS_OK(ws_oven_control_setup(&sys, &k_cfg)));
#define REJECTS(change)                                                                            \
    do {                                                                                           \
        ws_oven_control_cfg_t bad = k_cfg;                                                         \
        change;                                                                                    \
        TEST_ASSERT_TRUE_MESSAGE(WS_FAILED(ws_oven_control_setup(&sys, &bad)), #change);           \
    } while (0)
    REJECTS(bad.safety_limits = NULL);
    REJECTS(bad.heater.set_duty = NULL);
    REJECTS(bad.heater.off = NULL);
    REJECTS(bad.heater.set_window = NULL);
    REJECTS(bad.control_period_ms = 0u);
    REJECTS(bad.gains.kp_milli = 0u);
    REJECTS(bad.window_ms = 999u);
    REJECTS(bad.window_ms = 5001u);
    REJECTS(bad.window_min_ms = 0u);
    REJECTS(bad.temp_margin_centi_c = -1);
#undef REJECTS
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_a_full_sac305_run_never_trips_the_safety_monitor);
    RUN_TEST(test_a_full_leaded_run_never_trips_the_safety_monitor);
    RUN_TEST(test_abort_run);
    RUN_TEST(test_refused_starts);
    RUN_TEST(test_start_needs_a_good_sensor_and_permission_to_heat);
    RUN_TEST(test_a_fault_ends_the_run_and_it_never_resumes);
    RUN_TEST(test_a_fault_cleared_between_two_steps_still_ends_the_run);
    RUN_TEST(test_an_old_fault_does_not_end_a_run_started_in_the_same_step);
    RUN_TEST(test_losing_permission_ends_the_run_without_a_fault_event);
    RUN_TEST(test_a_silent_sensor_ends_the_run);
    RUN_TEST(test_a_sample_stamped_after_the_step_began_is_fresh);
    RUN_TEST(test_an_oven_that_stays_cold_ends_the_run);
    RUN_TEST(test_an_oven_that_stays_hot_ends_the_run);
    RUN_TEST(test_ram_profile_round_trip);
    RUN_TEST(test_refused_saves_change_nothing);
    RUN_TEST(test_select_profile);
    RUN_TEST(test_stop_ends_the_run_and_restart_is_clean);
    RUN_TEST(test_a_full_queue_tells_the_sender);
    RUN_TEST(test_oven_control_never_makes_a_sample_fail);
    RUN_TEST(test_waiting_samples_never_block_an_abort);
    RUN_TEST(test_an_old_sample_never_becomes_fresh_again);
    RUN_TEST(test_tighter_limits_retire_the_saved_profile);
    RUN_TEST(test_a_default_profile_outside_the_limits_is_blocked_with_a_warning);
    RUN_TEST(test_status_is_blank_when_idle);
    RUN_TEST(test_config_validation);
    RUN_TEST(test_the_loop_runs_once_per_second_and_reports_it);
    RUN_TEST(test_a_short_pause_still_counts_as_heating);
    RUN_TEST(test_a_heater_that_does_not_obey_ends_the_run);
    RUN_TEST(test_a_new_run_forgets_the_old_integral);
    RUN_TEST(test_override_command);
    RUN_TEST(test_override_needs_a_fresh_temperature);
    RUN_TEST(test_settings_while_idle);
    RUN_TEST(test_settings_during_a_run_need_an_admin_tuning_run);
    RUN_TEST(test_profile_limits_follow_the_safety_limits);
    RUN_TEST(test_safety_limits_apply_after_a_restart);
    RUN_TEST(test_control_config_validation);
    return UNITY_END();
}
