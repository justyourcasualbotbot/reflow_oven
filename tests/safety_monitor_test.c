/**
 * @file safety_monitor_test.c
 * @brief Unity fault-injection suite for safety_monitor (P2.S3.T1 / P2.S3.T2).
 *
 * Proves the complete F1-F5 matrix from docs/testing_spec.md §4:
 *   - F1: thermocouple open / short / noise / SPI comm -> fault + output OFF;
 *         ClearFault refused until fresh valid sample arrives.
 *   - F2: sensor stale (no valid sample within stale timeout) -> SENSOR_STALE + output OFF.
 *   - F3: runaway slope while heating -> RUNAWAY_DETECTED + output OFF;
 *         ClearFault refused; explicit ResetFault required (with correlation ID & actor).
 *   - F4: measured temp > max threshold -> OVERTEMP + output OFF;
 *         ClearFault refused until cooled below threshold.
 *   - F5: control loop stall (output commanded ON, no window refresh) -> OUTPUT_TIMEOUT + output
 * OFF.
 *   - Independence: safety_monitor holds zero shared state with oven_control and
 *     forces output OFF even if an external heater state stays ON.
 */
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include <unity.h>

#include <reflow_events.h>
#include <safety_monitor.h>
#include <ws/bus/bus.h>

static uint64_t s_sim_us = 0u;
static bool s_ssr_on = false;
static uint32_t s_ssr_off_calls = 0u;

static uint64_t s_now_us(void)
{
    return s_sim_us;
}

static void s_force_ssr_off(void *ctx)
{
    (void)ctx;
    s_ssr_on = false;
    s_ssr_off_calls += 1u;
}

static ws_bus_t s_bus;
static ws_queue_t s_obs_queue;
WS_BUS_QUEUE_STORAGE(s_obs_storage, 32u, 32u);

static ws_safety_monitor_t s_safety;

static const ws_bus_cfg_t k_bus_cfg = {
    .max_subscribers = 4u,
    .now_us = s_now_us,
};

static void s_pub_sample(ws_temp_centi_c_t temp, ws_temp_sample_validity_t validity, uint8_t flags)
{
    const ws_temp_sample_msg_t msg = {
        .temp_centi_c = temp,
        .raw_temp_centi_c = temp,
        .internal_centi_c = 2500,
        .sample_time_ms = (ws_time_ms_t)(s_sim_us / UINT64_C(1000)),
        .validity = (uint8_t)validity,
        .fault_flags = flags,
        .reserved = 0u,
    };
    const ws_msg_header_t hdr = {
        .type = WS_EVT_TEMPERATURE_SAMPLED,
        .source = "test_temp_sampling",
        .timestamp_us = 0u,
        .correlation_id = 0u,
        .expects_response = false,
    };
    TEST_ASSERT_TRUE(WS_OK(ws_bus_publish(&s_bus, &hdr, &msg, (uint16_t)sizeof(msg))));
}

static void s_pub_window(bool on, uint8_t duty)
{
    const ws_heater_window_msg_t msg = {
        .output_commanded_on = on ? 1u : 0u,
        .duty_percent = duty,
        .window_ms = 2000u,
        .update_time_ms = (ws_time_ms_t)(s_sim_us / UINT64_C(1000)),
    };
    const ws_msg_header_t hdr = {
        .type = WS_EVT_HEATER_WINDOW_UPDATED,
        .source = "test_oven_control",
        .timestamp_us = 0u,
        .correlation_id = 0u,
        .expects_response = false,
    };
    TEST_ASSERT_TRUE(WS_OK(ws_bus_publish(&s_bus, &hdr, &msg, (uint16_t)sizeof(msg))));
}

static uint32_t s_send_fault_cmd(const char *cmd_type, ws_fault_code_t code, ws_actor_role_t role)
{
    const uint32_t cid = ws_bus_next_correlation(&s_bus);
    const ws_fault_cmd_t cmd = {
        .fault_code = (uint16_t)code,
        .actor = { .role = (uint8_t)role, .account_id = 7u },
    };
    const ws_msg_header_t hdr = {
        .type = cmd_type,
        .source = "test_gui",
        .timestamp_us = 0u,
        .correlation_id = cid,
        .expects_response = true,
    };
    TEST_ASSERT_TRUE(WS_OK(ws_bus_publish(&s_bus, &hdr, &cmd, (uint16_t)sizeof(cmd))));
    return cid;
}

static bool s_pop_fault_event(const char *expected_type, ws_msg_header_t *out_hdr,
                              ws_fault_event_t *out_ev)
{
    for (;;) {
        ws_msg_header_t hdr = { 0 };
        uint8_t buf[32];
        uint16_t len = 0u;
        if (WS_FAILED(ws_bus_receive(&s_obs_queue, &hdr, buf, sizeof(buf), &len))) {
            return false;
        }
        if (hdr.type != NULL && strcmp(hdr.type, expected_type) == 0 &&
            len == (uint16_t)sizeof(*out_ev)) {
            if (out_hdr != NULL) {
                *out_hdr = hdr;
            }
            return ws_copy_bytes(out_ev, sizeof(*out_ev), buf, sizeof(*out_ev));
        }
    }
}

static void s_drain_observer(void)
{
    ws_msg_header_t hdr = { 0 };
    uint8_t buf[32];
    uint16_t len = 0u;
    while (WS_OK(ws_bus_receive(&s_obs_queue, &hdr, buf, sizeof(buf), &len))) {
    }
}

void setUp(void)
{
    s_sim_us = 0u;
    s_ssr_on = true; /* Deliberately start ON to prove init forces OFF. */
    s_ssr_off_calls = 0u;

    s_bus = (ws_bus_t){ 0 };
    s_obs_queue = (ws_queue_t){ 0 };
    TEST_ASSERT_TRUE(WS_OK(ws_bus_init(&s_bus, &k_bus_cfg)));

    const ws_queue_cfg_t obs_cfg = {
        .depth = 32u,
        .payload_size = 32u,
        .overflow = WS_OVERFLOW_DROP_OLDEST,
        .filters = NULL,
        .filter_count = 0u,
        .storage = &s_obs_storage,
    };
    TEST_ASSERT_TRUE(WS_OK(ws_bus_subscribe(&s_bus, &obs_cfg, &s_obs_queue)));

    const ws_safety_cfg_t cfg = {
        .bus = &s_bus,
        .now_us = s_now_us,
        .force_output_off = s_force_ssr_off,
        .force_output_off_ctx = NULL,
        .max_temp_centi_c = 28000, /* 280.00 C */
        .max_runaway_slope_centi_c_per_min = 24000, /* 240.00 C/min = 4.0 C/s */
        .runaway_window_ms = 1000u,
        .sensor_stale_timeout_ms = 1000u,
        .output_timeout_ms = 5000u,
    };
    s_safety = (ws_safety_monitor_t){ 0 };
    TEST_ASSERT_TRUE(WS_OK(ws_safety_monitor_setup(&s_safety, &cfg)));
    TEST_ASSERT_TRUE(WS_OK(s_safety.vtable->initialize(&s_safety, NULL, NULL, 0u)));
    TEST_ASSERT_FALSE(s_ssr_on); /* Default-off verified on init */
    TEST_ASSERT_TRUE(WS_OK(s_safety.vtable->start(&s_safety)));
    s_drain_observer();
}

void tearDown(void)
{
}

/* F1: thermocouple open / short / noise / SPI comm -> output OFF; clear only after valid. */
static void test_f1_sensor_open_short_noise_and_clear_semantics(void)
{
    /* Establish healthy baseline + simulated SSR ON. */
    s_pub_sample(2500, WS_TEMP_VALID, 0u);
    TEST_ASSERT_TRUE(WS_OK(ws_safety_monitor_step(&s_safety)));
    TEST_ASSERT_TRUE(ws_safety_monitor_is_output_allowed(&s_safety));
    s_ssr_on = true;

    /* Inject thermocouple OPEN. */
    s_sim_us += UINT64_C(100000);
    s_pub_sample(0, WS_TEMP_FAULT_OPEN, 0x01u);
    TEST_ASSERT_TRUE(WS_OK(ws_safety_monitor_step(&s_safety)));

    TEST_ASSERT_FALSE(s_ssr_on);
    TEST_ASSERT_FALSE(ws_safety_monitor_is_output_allowed(&s_safety));
    TEST_ASSERT_TRUE(ws_safety_monitor_is_fault_active(&s_safety, WS_FAULT_SENSOR_OPEN));

    ws_fault_event_t ev = { 0 };
    TEST_ASSERT_TRUE(s_pop_fault_event(WS_EVT_FAULT_RAISED, NULL, &ev));
    TEST_ASSERT_EQUAL_UINT16((uint16_t)WS_FAULT_SENSOR_OPEN, ev.fault_code);
    TEST_ASSERT_EQUAL_UINT8((uint8_t)WS_SEVERITY_FATAL, ev.severity);

    /* Attempt ClearFault while sensor is still OPEN -> MUST BE REFUSED. */
    s_send_fault_cmd(WS_CMD_CLEAR_FAULT, WS_FAULT_SENSOR_OPEN, WS_ROLE_OPERATOR);
    TEST_ASSERT_TRUE(WS_OK(ws_safety_monitor_step(&s_safety)));
    TEST_ASSERT_TRUE(ws_safety_monitor_is_fault_active(&s_safety, WS_FAULT_SENSOR_OPEN));
    TEST_ASSERT_FALSE(s_pop_fault_event(WS_EVT_FAULT_CLEARED, NULL, &ev));

    /* Sensor recovers to valid 26.00 C -> now ClearFault succeeds with matching correlation ID. */
    s_sim_us += UINT64_C(100000);
    s_pub_sample(2600, WS_TEMP_VALID, 0u);
    const uint32_t cid =
        s_send_fault_cmd(WS_CMD_CLEAR_FAULT, WS_FAULT_SENSOR_OPEN, WS_ROLE_OPERATOR);
    TEST_ASSERT_TRUE(WS_OK(ws_safety_monitor_step(&s_safety)));
    TEST_ASSERT_FALSE(ws_safety_monitor_is_fault_active(&s_safety, WS_FAULT_SENSOR_OPEN));
    TEST_ASSERT_TRUE(ws_safety_monitor_is_output_allowed(&s_safety));

    ws_msg_header_t chdr = { 0 };
    TEST_ASSERT_TRUE(s_pop_fault_event(WS_EVT_FAULT_CLEARED, &chdr, &ev));
    TEST_ASSERT_TRUE(ws_bus_correlation_matches(&chdr, cid));
    TEST_ASSERT_EQUAL_UINT8((uint8_t)WS_ROLE_OPERATOR, ev.actor.role);

    /* Inject SHORT and NOISE as well to verify full F1 coverage. */
    s_ssr_on = true;
    s_sim_us += UINT64_C(100000);
    s_pub_sample(0, WS_TEMP_FAULT_SHORT, 0x02u);
    TEST_ASSERT_TRUE(WS_OK(ws_safety_monitor_step(&s_safety)));
    TEST_ASSERT_FALSE(s_ssr_on);
    TEST_ASSERT_TRUE(ws_safety_monitor_is_fault_active(&s_safety, WS_FAULT_SENSOR_SHORT));

    s_sim_us += UINT64_C(100000);
    s_pub_sample(0, WS_TEMP_FAULT_NOISE, 0u);
    TEST_ASSERT_TRUE(WS_OK(ws_safety_monitor_step(&s_safety)));
    TEST_ASSERT_TRUE(ws_safety_monitor_is_fault_active(&s_safety, WS_FAULT_SENSOR_NOISE));
}

/* F2: sensor stale (no new valid sample within 1000 ms) -> SENSOR_STALE + output OFF. */
static void test_f2_sensor_stale_trips_and_recovers(void)
{
    s_pub_sample(3000, WS_TEMP_VALID, 0u);
    TEST_ASSERT_TRUE(WS_OK(ws_safety_monitor_step(&s_safety)));
    s_ssr_on = true;

    /* At +900 ms: still fresh. */
    s_sim_us = UINT64_C(900000);
    TEST_ASSERT_TRUE(WS_OK(ws_safety_monitor_step(&s_safety)));
    TEST_ASSERT_TRUE(s_ssr_on);
    TEST_ASSERT_FALSE(ws_safety_monitor_is_fault_active(&s_safety, WS_FAULT_SENSOR_STALE));

    /* At +1000 ms: stale timeout reached -> trip SENSOR_STALE + SSR OFF. */
    s_sim_us = UINT64_C(1000000);
    TEST_ASSERT_TRUE(WS_OK(ws_safety_monitor_step(&s_safety)));
    TEST_ASSERT_FALSE(s_ssr_on);
    TEST_ASSERT_TRUE(ws_safety_monitor_is_fault_active(&s_safety, WS_FAULT_SENSOR_STALE));

    /* Clear refused while still stale. */
    s_send_fault_cmd(WS_CMD_CLEAR_FAULT, WS_FAULT_NONE, WS_ROLE_OPERATOR);
    TEST_ASSERT_TRUE(WS_OK(ws_safety_monitor_step(&s_safety)));
    TEST_ASSERT_TRUE(ws_safety_monitor_is_fault_active(&s_safety, WS_FAULT_SENSOR_STALE));

    /* Fresh valid sample arrives -> ClearFault succeeds. */
    s_sim_us = UINT64_C(1100000);
    s_pub_sample(3100, WS_TEMP_VALID, 0u);
    s_send_fault_cmd(WS_CMD_CLEAR_FAULT, WS_FAULT_NONE, WS_ROLE_OPERATOR);
    TEST_ASSERT_TRUE(WS_OK(ws_safety_monitor_step(&s_safety)));
    TEST_ASSERT_FALSE(ws_safety_monitor_is_fault_active(&s_safety, WS_FAULT_SENSOR_STALE));
    TEST_ASSERT_TRUE(ws_safety_monitor_is_output_allowed(&s_safety));
    TEST_ASSERT_FALSE(s_safety.heater_commanded_on);
    TEST_ASSERT_FALSE(s_safety.slope_base_valid);
}

/* F3: temperature slope > runaway limit while heating -> RUNAWAY_DETECTED, requires ResetFault. */
static void test_f3_runaway_slope_latched_requires_explicit_reset(void)
{
    /* Heating commanded ON at t=0, temp=50.00 C. */
    s_pub_window(true, 80u);
    s_pub_sample(5000, WS_TEMP_VALID, 0u);
    TEST_ASSERT_TRUE(WS_OK(ws_safety_monitor_step(&s_safety)));
    s_ssr_on = true;

    /* Normal reflow ramp: +2.5 C in 1.0 s = 150 C/min (<= 240 C/min limit) -> OK. */
    s_sim_us = UINT64_C(1000000);
    s_pub_window(true, 80u);
    s_pub_sample(5250, WS_TEMP_VALID, 0u);
    TEST_ASSERT_TRUE(WS_OK(ws_safety_monitor_step(&s_safety)));
    TEST_ASSERT_TRUE(s_ssr_on);
    TEST_ASSERT_FALSE(ws_safety_monitor_is_fault_active(&s_safety, WS_FAULT_RUNAWAY_DETECTED));

    /* Runaway surge: +6.0 C in 1.0 s = 360 C/min (> 240 C/min limit) -> TRIP! */
    s_sim_us = UINT64_C(2000000);
    s_pub_sample(5850, WS_TEMP_VALID, 0u);
    TEST_ASSERT_TRUE(WS_OK(ws_safety_monitor_step(&s_safety)));

    TEST_ASSERT_FALSE(s_ssr_on);
    TEST_ASSERT_TRUE(ws_safety_monitor_is_fault_active(&s_safety, WS_FAULT_RUNAWAY_DETECTED));
    TEST_ASSERT_TRUE(ws_safety_monitor_requires_reset(&s_safety, WS_FAULT_RUNAWAY_DETECTED));

    ws_fault_event_t ev = { 0 };
    TEST_ASSERT_TRUE(s_pop_fault_event(WS_EVT_FAULT_RAISED, NULL, &ev));
    TEST_ASSERT_EQUAL_UINT16((uint16_t)WS_FAULT_RUNAWAY_DETECTED, ev.fault_code);
    TEST_ASSERT_EQUAL_UINT8(1u, ev.requires_reset);
    TEST_ASSERT_EQUAL_INT32(36000, ev.detail_value); /* 360.00 C/min */

    /* Plain ClearFault MUST BE REFUSED even with valid cool samples! */
    s_sim_us = UINT64_C(2100000);
    s_pub_sample(5500, WS_TEMP_VALID, 0u);
    s_send_fault_cmd(WS_CMD_CLEAR_FAULT, WS_FAULT_RUNAWAY_DETECTED, WS_ROLE_ADMIN);
    TEST_ASSERT_TRUE(WS_OK(ws_safety_monitor_step(&s_safety)));
    TEST_ASSERT_TRUE(ws_safety_monitor_is_fault_active(&s_safety, WS_FAULT_RUNAWAY_DETECTED));

    /* Explicit ResetFault clears RUNAWAY_DETECTED and publishes correlated FaultCleared. */
    const uint32_t rcid =
        s_send_fault_cmd(WS_CMD_RESET_FAULT, WS_FAULT_RUNAWAY_DETECTED, WS_ROLE_ADMIN);
    TEST_ASSERT_TRUE(WS_OK(ws_safety_monitor_step(&s_safety)));
    TEST_ASSERT_FALSE(ws_safety_monitor_is_fault_active(&s_safety, WS_FAULT_RUNAWAY_DETECTED));
    TEST_ASSERT_TRUE(ws_safety_monitor_is_output_allowed(&s_safety));

    ws_msg_header_t chdr = { 0 };
    TEST_ASSERT_TRUE(s_pop_fault_event(WS_EVT_FAULT_CLEARED, &chdr, &ev));
    TEST_ASSERT_TRUE(ws_bus_correlation_matches(&chdr, rcid));
    TEST_ASSERT_EQUAL_UINT8((uint8_t)WS_ROLE_ADMIN, ev.actor.role);
}

/* F4: measured temp > max threshold (280.00 C) -> OVERTEMP + output OFF. */
static void test_f4_overtemp_trips_and_blocks_clear_until_cooled(void)
{
    s_ssr_on = true;
    s_pub_sample(28000, WS_TEMP_VALID, 0u); /* Exactly at limit -> allowed */
    TEST_ASSERT_TRUE(WS_OK(ws_safety_monitor_step(&s_safety)));
    TEST_ASSERT_TRUE(s_ssr_on);

    /* 280.25 C > 280.00 C -> trip OVERTEMP + output OFF. */
    s_sim_us = UINT64_C(100000);
    s_pub_sample(28025, WS_TEMP_VALID, 0u);
    TEST_ASSERT_TRUE(WS_OK(ws_safety_monitor_step(&s_safety)));
    TEST_ASSERT_FALSE(s_ssr_on);
    TEST_ASSERT_TRUE(ws_safety_monitor_is_fault_active(&s_safety, WS_FAULT_OVERTEMP));

    /* ClearFault refused while still over threshold. */
    s_send_fault_cmd(WS_CMD_CLEAR_FAULT, WS_FAULT_OVERTEMP, WS_ROLE_OPERATOR);
    TEST_ASSERT_TRUE(WS_OK(ws_safety_monitor_step(&s_safety)));
    TEST_ASSERT_TRUE(ws_safety_monitor_is_fault_active(&s_safety, WS_FAULT_OVERTEMP));

    /* Cool down to 250.00 C -> ClearFault succeeds. */
    s_sim_us = UINT64_C(200000);
    s_pub_sample(25000, WS_TEMP_VALID, 0u);
    s_send_fault_cmd(WS_CMD_CLEAR_FAULT, WS_FAULT_OVERTEMP, WS_ROLE_OPERATOR);
    TEST_ASSERT_TRUE(WS_OK(ws_safety_monitor_step(&s_safety)));
    TEST_ASSERT_FALSE(ws_safety_monitor_is_fault_active(&s_safety, WS_FAULT_OVERTEMP));
    TEST_ASSERT_TRUE(ws_safety_monitor_is_output_allowed(&s_safety));
}

/* F5: control loop stall (output commanded ON, no window heartbeat for 5000 ms) -> OUTPUT_TIMEOUT.
 */
static void test_f5_output_timeout_trips_on_control_stall(void)
{
    /* Command heater ON at t=0, keep sensor fresh every 500 ms so F2 does not trip. */
    s_pub_window(true, 50u);
    s_pub_sample(10000, WS_TEMP_VALID, 0u);
    TEST_ASSERT_TRUE(WS_OK(ws_safety_monitor_step(&s_safety)));
    s_ssr_on = true;

    for (uint32_t ms = 500u; ms <= 4500u; ms += 500u) {
        s_sim_us = (uint64_t)ms * UINT64_C(1000);
        s_pub_sample(10000, WS_TEMP_VALID, 0u);
        TEST_ASSERT_TRUE(WS_OK(ws_safety_monitor_step(&s_safety)));
        TEST_ASSERT_TRUE(s_ssr_on);
    }

    /* At t=5000 ms with no HeaterWindowUpdated since t=0 -> OUTPUT_TIMEOUT + SSR OFF! */
    s_sim_us = UINT64_C(5000000);
    s_pub_sample(10000, WS_TEMP_VALID, 0u);
    TEST_ASSERT_TRUE(WS_OK(ws_safety_monitor_step(&s_safety)));

    TEST_ASSERT_FALSE(s_ssr_on);
    TEST_ASSERT_TRUE(ws_safety_monitor_is_fault_active(&s_safety, WS_FAULT_OUTPUT_TIMEOUT));

    ws_fault_event_t ev = { 0 };
    TEST_ASSERT_TRUE(s_pop_fault_event(WS_EVT_FAULT_RAISED, NULL, &ev));
    TEST_ASSERT_EQUAL_UINT16((uint16_t)WS_FAULT_OUTPUT_TIMEOUT, ev.fault_code);

    /* Operator clears fault once output is safely off. */
    s_send_fault_cmd(WS_CMD_CLEAR_FAULT, WS_FAULT_OUTPUT_TIMEOUT, WS_ROLE_OPERATOR);
    TEST_ASSERT_TRUE(WS_OK(ws_safety_monitor_step(&s_safety)));
    TEST_ASSERT_FALSE(ws_safety_monitor_is_fault_active(&s_safety, WS_FAULT_OUTPUT_TIMEOUT));
}

/* Verify duplicate command handler registration fails loudly (single-handler invariant). */
static void test_single_handler_fault_command_seam(void)
{
    TEST_ASSERT_EQUAL_INT(WS_BUS_DUPLICATE_HANDLER,
                          ws_bus_register_command(&s_bus, WS_CMD_CLEAR_FAULT, &s_obs_queue).code);
    TEST_ASSERT_EQUAL_INT(WS_BUS_DUPLICATE_HANDLER,
                          ws_bus_register_command(&s_bus, WS_CMD_RESET_FAULT, &s_obs_queue).code);
}

/* Edge cases: stale OVERTEMP clear refusal, stale queued sample rejection, stale window,
 * heater enable blocked during active fault, and uint32_t ms timestamp wrap-around. */
static void test_staleness_clear_guards_and_uint32_wrap(void)
{
    /* 1) Trip F4 OVERTEMP at t=0, then cool sample at t=100ms, then jump +1500ms (stale).
     * ClearFault(OVERTEMP) MUST be refused because the cool sample is now stale! */
    s_pub_sample(28500, WS_TEMP_VALID, 0u);
    TEST_ASSERT_TRUE(WS_OK(ws_safety_monitor_step(&s_safety)));
    TEST_ASSERT_TRUE(ws_safety_monitor_is_fault_active(&s_safety, WS_FAULT_OVERTEMP));

    /* HeaterWindowUpdated(on=true) while fault is active must be rejected and force SSR OFF. */
    s_ssr_on = true;
    s_pub_window(true, 100u);
    TEST_ASSERT_TRUE(WS_OK(ws_safety_monitor_step(&s_safety)));
    TEST_ASSERT_FALSE(s_ssr_on);
    TEST_ASSERT_FALSE(s_safety.heater_commanded_on);

    /* Publish cool sample at t=100ms, then let clock advance to t=1200ms BEFORE ClearFault. */
    s_sim_us = UINT64_C(100000);
    s_pub_sample(24000, WS_TEMP_VALID, 0u);
    TEST_ASSERT_TRUE(WS_OK(ws_safety_monitor_step(&s_safety)));

    s_sim_us = UINT64_C(1200000);
    s_send_fault_cmd(WS_CMD_CLEAR_FAULT, WS_FAULT_OVERTEMP, WS_ROLE_OPERATOR);
    TEST_ASSERT_TRUE(WS_OK(ws_safety_monitor_step(&s_safety)));
    TEST_ASSERT_EQUAL_INT32(24000, s_safety.last_valid_temp_centi_c);
    TEST_ASSERT_TRUE(ws_safety_monitor_is_fault_active(&s_safety, WS_FAULT_OVERTEMP));
    TEST_ASSERT_TRUE(ws_safety_monitor_is_fault_active(&s_safety, WS_FAULT_SENSOR_STALE));

    /* 2) Queue a stale cool sample (timestamp = 100ms while now = 2500ms): must NOT allow clear. */
    s_sim_us = UINT64_C(2500000);
    const ws_temp_sample_msg_t stale_cool = {
        .temp_centi_c = 20000,
        .raw_temp_centi_c = 20000,
        .internal_centi_c = 2500,
        .sample_time_ms = 100u,
        .validity = (uint8_t)WS_TEMP_VALID,
        .fault_flags = 0u,
        .reserved = 0u,
    };
    const ws_msg_header_t thdr = {
        .type = WS_EVT_TEMPERATURE_SAMPLED,
        .source = "test_stale",
        .timestamp_us = 0u,
        .correlation_id = 0u,
        .expects_response = false,
    };
    TEST_ASSERT_TRUE(
        WS_OK(ws_bus_publish(&s_bus, &thdr, &stale_cool, (uint16_t)sizeof(stale_cool))));
    s_send_fault_cmd(WS_CMD_CLEAR_FAULT, WS_FAULT_NONE, WS_ROLE_OPERATOR);
    TEST_ASSERT_TRUE(WS_OK(ws_safety_monitor_step(&s_safety)));
    TEST_ASSERT_EQUAL_INT32(24000, s_safety.last_valid_temp_centi_c);
    TEST_ASSERT_TRUE(ws_safety_monitor_is_fault_active(&s_safety, WS_FAULT_OVERTEMP));
    TEST_ASSERT_TRUE(ws_safety_monitor_is_fault_active(&s_safety, WS_FAULT_SENSOR_STALE));

    /* Fresh cool sample at t=2500ms clears both OVERTEMP and SENSOR_STALE. */
    s_pub_sample(24000, WS_TEMP_VALID, 0u);
    s_send_fault_cmd(WS_CMD_CLEAR_FAULT, WS_FAULT_NONE, WS_ROLE_OPERATOR);
    TEST_ASSERT_TRUE(WS_OK(ws_safety_monitor_step(&s_safety)));
    TEST_ASSERT_EQUAL_UINT16(0u, ws_safety_monitor_active_mask(&s_safety));

    /* 3) Delayed HeaterWindowUpdated already older than output_timeout_ms trips F5 immediately. */
    s_sim_us = UINT64_C(10000000); /* 10000 ms */
    s_pub_sample(10000, WS_TEMP_VALID, 0u);
    const ws_heater_window_msg_t stale_win = {
        .output_commanded_on = 1u,
        .duty_percent = 50u,
        .window_ms = 2000u,
        .update_time_ms = 4000u, /* 6000 ms old >= 5000 ms output_timeout_ms */
    };
    const ws_msg_header_t whdr = {
        .type = WS_EVT_HEATER_WINDOW_UPDATED,
        .source = "test_stale_ctrl",
        .timestamp_us = 0u,
        .correlation_id = 0u,
        .expects_response = false,
    };
    TEST_ASSERT_TRUE(WS_OK(ws_bus_publish(&s_bus, &whdr, &stale_win, (uint16_t)sizeof(stale_win))));
    TEST_ASSERT_TRUE(WS_OK(ws_safety_monitor_step(&s_safety)));
    TEST_ASSERT_TRUE(ws_safety_monitor_is_fault_active(&s_safety, WS_FAULT_OUTPUT_TIMEOUT));
    s_send_fault_cmd(WS_CMD_CLEAR_FAULT, WS_FAULT_OUTPUT_TIMEOUT, WS_ROLE_OPERATOR);
    TEST_ASSERT_TRUE(WS_OK(ws_safety_monitor_step(&s_safety)));
    TEST_ASSERT_EQUAL_UINT16(0u, ws_safety_monitor_active_mask(&s_safety));

    /* 4) uint32_t ms wrap-around (0xFFFFFF9C -> 0x00000032 = +150 ms) keeps F2 fresh and F3 exact.
     */
    s_sim_us = (uint64_t)0xFFFFFF9Cu * UINT64_C(1000);
    s_pub_sample(5000, WS_TEMP_VALID, 0u);
    s_pub_window(true, 80u);
    TEST_ASSERT_TRUE(WS_OK(ws_safety_monitor_step(&s_safety)));
    TEST_ASSERT_EQUAL_UINT16(0u, ws_safety_monitor_active_mask(&s_safety));

    /* Step +150 ms across 32-bit ms wrap boundary: still fresh, no spurious stale fault. */
    s_sim_us += UINT64_C(150000);
    s_pub_sample(5025, WS_TEMP_VALID, 0u);
    TEST_ASSERT_TRUE(WS_OK(ws_safety_monitor_step(&s_safety)));
    TEST_ASSERT_EQUAL_UINT16(0u, ws_safety_monitor_active_mask(&s_safety));

    /* Step +1000 ms across wrapped ms with +6.0 C jump -> F3 trips cleanly across wrap! */
    s_sim_us += UINT64_C(1000000);
    s_pub_sample(5625, WS_TEMP_VALID, 0u);
    TEST_ASSERT_TRUE(WS_OK(ws_safety_monitor_step(&s_safety)));
    TEST_ASSERT_TRUE(ws_safety_monitor_is_fault_active(&s_safety, WS_FAULT_RUNAWAY_DETECTED));
}

static const ws_safety_cfg_t k_plausibility_cfg = {
    .bus = &s_bus,
    .now_us = s_now_us,
    .force_output_off = s_force_ssr_off,
    .max_temp_centi_c = 28000,
    .max_runaway_slope_centi_c_per_min = 24000,
    .runaway_window_ms = 1000u,
    .sensor_stale_timeout_ms = 1000u,
    .output_timeout_ms = 5000u,
    .no_rise_window_ms = 60000u,
    .no_rise_min_centi_c = 300,
    .no_rise_duty_percent = 80u,
    .idle_rise_grace_ms = 60000u,
    .idle_rise_window_ms = 120000u,
    .idle_rise_max_centi_c = 3000,
};

static void s_restart_with(const ws_safety_cfg_t *cfg)
{
    TEST_ASSERT_TRUE(WS_OK(ws_bus_init(&s_bus, &k_bus_cfg)));
    s_safety = (ws_safety_monitor_t){ 0 };
    TEST_ASSERT_TRUE(WS_OK(ws_safety_monitor_setup(&s_safety, cfg)));
    TEST_ASSERT_TRUE(WS_OK(s_safety.vtable->initialize(&s_safety, NULL, NULL, 0u)));
    TEST_ASSERT_TRUE(WS_OK(s_safety.vtable->start(&s_safety)));
}

/** One second of samples at 2 Hz with the heater at @p duty, ending at @p temp. */
static void s_run_second(ws_temp_centi_c_t temp, uint8_t duty)
{
    for (uint32_t i = 0u; i < 2u; ++i) {
        s_sim_us += UINT64_C(500000);
        s_pub_window(duty > 0u, duty);
        s_pub_sample(temp, WS_TEMP_VALID, 0u);
        TEST_ASSERT_TRUE(WS_OK(ws_safety_monitor_step(&s_safety)));
    }
}

static void test_output_held_until_first_valid_sample(void)
{
    s_ssr_on = true;
    TEST_ASSERT_TRUE(WS_OK(ws_safety_monitor_step(&s_safety)));
    TEST_ASSERT_FALSE(ws_safety_monitor_is_output_allowed(&s_safety));
    TEST_ASSERT_FALSE(s_ssr_on);
    s_pub_sample(2500, WS_TEMP_VALID, 0u);
    TEST_ASSERT_TRUE(WS_OK(ws_safety_monitor_step(&s_safety)));
    TEST_ASSERT_TRUE(ws_safety_monitor_is_output_allowed(&s_safety));
}

/* A publisher that preempts the step stamps a time newer than the step's own clock reading. */
static void test_newer_timestamps_are_fresh_not_ancient(void)
{
    s_sim_us = UINT64_C(10000000);
    s_pub_sample(2500, WS_TEMP_VALID, 0u);
    s_sim_us += UINT64_C(1000);
    s_pub_window(true, 50u);
    s_pub_sample(2500, WS_TEMP_VALID, 0u);
    s_sim_us -= UINT64_C(1000);
    TEST_ASSERT_TRUE(WS_OK(ws_safety_monitor_step(&s_safety)));
    TEST_ASSERT_EQUAL_UINT16(0u, ws_safety_monitor_active_mask(&s_safety));
    TEST_ASSERT_TRUE(s_safety.heater_commanded_on);

    /* A bogus far-future stamp must not postpone the F5 timeout. */
    const ws_heater_window_msg_t future = { .output_commanded_on = 1u,
                                            .duty_percent = 50u,
                                            .update_time_ms = 1000000u };
    const ws_msg_header_t hdr = { .type = WS_EVT_HEATER_WINDOW_UPDATED, .source = "test" };
    TEST_ASSERT_TRUE(WS_OK(ws_bus_publish(&s_bus, &hdr, &future, (uint16_t)sizeof(future))));
    TEST_ASSERT_TRUE(WS_OK(ws_safety_monitor_step(&s_safety)));
    s_sim_us += UINT64_C(5000000);
    s_pub_sample(2500, WS_TEMP_VALID, 0u);
    TEST_ASSERT_TRUE(WS_OK(ws_safety_monitor_step(&s_safety)));
    TEST_ASSERT_TRUE(ws_safety_monitor_is_fault_active(&s_safety, WS_FAULT_OUTPUT_TIMEOUT));
}

static void test_surge_through_overtemp_still_latches_runaway(void)
{
    s_pub_window(true, 100u);
    s_pub_sample(24000, WS_TEMP_VALID, 0u);
    TEST_ASSERT_TRUE(WS_OK(ws_safety_monitor_step(&s_safety)));
    s_sim_us = UINT64_C(1000000);
    s_pub_sample(28500, WS_TEMP_VALID, 0u);
    s_ssr_on = true;
    TEST_ASSERT_TRUE(WS_OK(ws_safety_monitor_step(&s_safety)));
    TEST_ASSERT_FALSE(s_ssr_on);
    TEST_ASSERT_TRUE(ws_safety_monitor_is_fault_active(&s_safety, WS_FAULT_OVERTEMP));
    TEST_ASSERT_TRUE(ws_safety_monitor_requires_reset(&s_safety, WS_FAULT_RUNAWAY_DETECTED));
}

/* The user offset may only make the trip earlier, never later. */
static void test_overtemp_ignores_a_negative_calibration_offset(void)
{
    ws_temp_sample_msg_t msg = { .temp_centi_c = 27500,
                                 .raw_temp_centi_c = 32500,
                                 .validity = (uint8_t)WS_TEMP_VALID };
    const ws_msg_header_t hdr = { .type = WS_EVT_TEMPERATURE_SAMPLED, .source = "test" };
    TEST_ASSERT_TRUE(WS_OK(ws_bus_publish(&s_bus, &hdr, &msg, (uint16_t)sizeof(msg))));
    TEST_ASSERT_TRUE(WS_OK(ws_safety_monitor_step(&s_safety)));
    TEST_ASSERT_TRUE(ws_safety_monitor_is_fault_active(&s_safety, WS_FAULT_OVERTEMP));

    /* Calibrated 275 C must not clear it either. */
    s_send_fault_cmd(WS_CMD_CLEAR_FAULT, WS_FAULT_OVERTEMP, WS_ROLE_OPERATOR);
    TEST_ASSERT_TRUE(WS_OK(ws_safety_monitor_step(&s_safety)));
    TEST_ASSERT_TRUE(ws_safety_monitor_is_fault_active(&s_safety, WS_FAULT_OVERTEMP));
}

/* F15: the probe fell out and reads a perfectly valid room temperature. */
static void test_f15_no_temperature_rise_at_high_duty(void)
{
    s_restart_with(&k_plausibility_cfg);
    for (uint32_t s = 0u; s < 60u; ++s) {
        s_run_second(2500, 100u);
        TEST_ASSERT_EQUAL_UINT16(0u, ws_safety_monitor_active_mask(&s_safety));
    }
    s_ssr_on = true;
    s_run_second(2500, 100u);
    TEST_ASSERT_TRUE(ws_safety_monitor_is_fault_active(&s_safety, WS_FAULT_NO_TEMP_RISE));
    TEST_ASSERT_TRUE(ws_safety_monitor_requires_reset(&s_safety, WS_FAULT_NO_TEMP_RISE));
    TEST_ASSERT_FALSE(s_ssr_on);

    s_send_fault_cmd(WS_CMD_CLEAR_FAULT, WS_FAULT_NONE, WS_ROLE_ADMIN);
    TEST_ASSERT_TRUE(WS_OK(ws_safety_monitor_step(&s_safety)));
    TEST_ASSERT_TRUE(ws_safety_monitor_is_fault_active(&s_safety, WS_FAULT_NO_TEMP_RISE));
    s_send_fault_cmd(WS_CMD_RESET_FAULT, WS_FAULT_NO_TEMP_RISE, WS_ROLE_ADMIN);
    TEST_ASSERT_TRUE(WS_OK(ws_safety_monitor_step(&s_safety)));
    TEST_ASSERT_EQUAL_UINT16(0u, ws_safety_monitor_active_mask(&s_safety));
}

static void test_f15_quiet_on_real_ramps_and_holds(void)
{
    s_restart_with(&k_plausibility_cfg);
    ws_temp_centi_c_t temp = 2500;
    for (uint32_t s = 0u; s < 180u; ++s) { /* slow 6 C/min ramp at full power */
        temp += 10;
        s_run_second(temp, 100u);
    }
    for (uint32_t s = 0u; s < 180u; ++s) { /* long flat soak at holding duty */
        s_run_second(temp, 40u);
    }
    TEST_ASSERT_EQUAL_UINT16(0u, ws_safety_monitor_active_mask(&s_safety));
}

/* F16: a shorted SSR keeps heating after the controller switched it off. */
static void test_f16_uncommanded_heat(void)
{
    s_restart_with(&k_plausibility_cfg);
    s_run_second(10000, 50u);

    /* Overshoot from residual element heat inside the grace period is normal. */
    ws_temp_centi_c_t temp = 10000;
    for (uint32_t s = 0u; s < 50u; ++s) {
        temp += 100;
        s_run_second(temp, 0u);
    }
    TEST_ASSERT_EQUAL_UINT16(0u, ws_safety_monitor_active_mask(&s_safety));
    for (uint32_t s = 0u; s < 60u; ++s) { /* cooling, then a hand warming the probe by 10 C */
        temp -= 50;
        s_run_second(temp, 0u);
    }
    for (uint32_t s = 0u; s < 10u; ++s) {
        temp += 100;
        s_run_second(temp, 0u);
    }
    TEST_ASSERT_EQUAL_UINT16(0u, ws_safety_monitor_active_mask(&s_safety));

    /* 2 C/s with the heater commanded OFF: trips long before the 280 C limit. */
    for (uint32_t s = 0u; s < 40u; ++s) {
        temp += 200;
        s_run_second(temp, 0u);
    }
    TEST_ASSERT_TRUE(ws_safety_monitor_requires_reset(&s_safety, WS_FAULT_UNCOMMANDED_HEAT));
    TEST_ASSERT_FALSE(ws_safety_monitor_is_fault_active(&s_safety, WS_FAULT_OVERTEMP));
}

/* A small oven on a shorted SSR can climb slower than any short window would notice. */
static void test_f16_catches_a_slow_steady_climb(void)
{
    /* 0.25 C/s is the slowest climb app_cfg.h promises to catch. */
    static const ws_temp_centi_c_t k_rates[] = { 25, 26, 35, 60, 100 };
    for (size_t i = 0u; i < (sizeof(k_rates) / sizeof(k_rates[0])); ++i) {
        s_restart_with(&k_plausibility_cfg);
        ws_temp_centi_c_t temp = 2500;
        uint32_t seconds = 0u;
        while (seconds < 600u && ws_safety_monitor_active_mask(&s_safety) == 0u) {
            temp += k_rates[i];
            s_run_second(temp, 0u);
            seconds += 1u;
        }
        TEST_ASSERT_TRUE(ws_safety_monitor_is_fault_active(&s_safety, WS_FAULT_UNCOMMANDED_HEAT));
        TEST_ASSERT_TRUE(temp < 13000); /* long before the 280 C limit */
    }
}

/* A 30 C rise that just fits the window counts in full, wherever it falls between two anchors. */
static void test_f16_slow_burst_is_caught_at_any_phase(void)
{
    for (uint32_t phase = 0u; phase < 20u; ++phase) {
        s_restart_with(&k_plausibility_cfg);
        for (uint32_t s = 0u; s < 200u + phase; ++s) {
            s_run_second(2500, 0u);
        }
        TEST_ASSERT_EQUAL_UINT16(0u, ws_safety_monitor_active_mask(&s_safety));
        for (int32_t s = 1; s <= 118; ++s) {
            s_run_second(2500 + ((3000 * s) / 118), 0u);
        }
        TEST_ASSERT_TRUE(ws_safety_monitor_is_fault_active(&s_safety, WS_FAULT_UNCOMMANDED_HEAT));
    }
}

/* A slow drift, such as a warming workshop or a neighbouring heat source, is not a fault. */
static void test_f16_ignores_a_slow_drift(void)
{
    s_restart_with(&k_plausibility_cfg);
    ws_temp_centi_c_t temp = 2000;
    for (uint32_t s = 0u; s < 900u; ++s) {
        temp += 15; /* 0.15 C/s */
        s_run_second(temp, 0u);
    }
    TEST_ASSERT_EQUAL_UINT16(0u, ws_safety_monitor_active_mask(&s_safety));
}

/* The same burst must trip wherever it falls relative to the sampling of the window. */
static void test_f16_burst_is_caught_at_any_phase(void)
{
    for (uint32_t phase = 0u; phase < 130u; phase += 7u) {
        s_restart_with(&k_plausibility_cfg);
        for (uint32_t s = 0u; s < 61u + phase; ++s) {
            s_run_second(2500, 0u);
        }
        ws_temp_centi_c_t temp = 2500;
        for (uint32_t s = 0u; s < 21u; ++s) {
            TEST_ASSERT_EQUAL_UINT16(0u, ws_safety_monitor_active_mask(&s_safety));
            temp += 150;
            s_run_second(temp, 0u);
            if (temp >= 5500) {
                break;
            }
        }
        TEST_ASSERT_TRUE(ws_safety_monitor_is_fault_active(&s_safety, WS_FAULT_UNCOMMANDED_HEAT));
    }
}

/* The 32-bit millisecond clock must not switch F16 off after weeks of idling. */
static void test_f16_still_armed_after_a_month_idle(void)
{
    s_restart_with(&k_plausibility_cfg);
    for (uint32_t s = 0u; s < 70u; ++s) {
        s_run_second(2500, 0u);
    }
    for (uint32_t day = 0u; day < 30u; ++day) { /* visit every day so nothing counts as stale */
        s_sim_us += UINT64_C(86400000000);
        s_pub_sample(2500, WS_TEMP_VALID, 0u);
        TEST_ASSERT_TRUE(WS_OK(ws_safety_monitor_step(&s_safety)));
        TEST_ASSERT_EQUAL_UINT16(0u, ws_safety_monitor_active_mask(&s_safety));
    }
    ws_temp_centi_c_t temp = 2500;
    for (uint32_t s = 0u; s < 20u; ++s) {
        temp += 200;
        s_run_second(temp, 0u);
    }
    TEST_ASSERT_TRUE(ws_safety_monitor_is_fault_active(&s_safety, WS_FAULT_UNCOMMANDED_HEAT));
}

static void test_restart_holds_output_for_a_new_sample(void)
{
    s_pub_sample(2500, WS_TEMP_VALID, 0u);
    TEST_ASSERT_TRUE(WS_OK(ws_safety_monitor_step(&s_safety)));
    TEST_ASSERT_TRUE(ws_safety_monitor_is_output_allowed(&s_safety));

    TEST_ASSERT_TRUE(WS_OK(s_safety.vtable->stop(&s_safety)));
    s_sim_us += UINT64_C(60000000);
    TEST_ASSERT_TRUE(WS_OK(s_safety.vtable->start(&s_safety)));
    s_ssr_on = true;
    TEST_ASSERT_TRUE(WS_OK(ws_safety_monitor_step(&s_safety)));
    TEST_ASSERT_FALSE(ws_safety_monitor_is_output_allowed(&s_safety));
    TEST_ASSERT_FALSE(s_ssr_on);
}

static void test_latched_fault_survives_an_app_restart(void)
{
    /* Runaway (needs ResetFault) plus an open thermocouple (does not). */
    s_pub_window(true, 80u);
    s_pub_sample(5000, WS_TEMP_VALID, 0u);
    TEST_ASSERT_TRUE(WS_OK(ws_safety_monitor_step(&s_safety)));
    s_sim_us = UINT64_C(1000000);
    s_pub_sample(5600, WS_TEMP_VALID, 0u);
    s_pub_sample(0, WS_TEMP_FAULT_OPEN, 0x01u);
    TEST_ASSERT_TRUE(WS_OK(ws_safety_monitor_step(&s_safety)));
    TEST_ASSERT_TRUE(ws_safety_monitor_is_fault_active(&s_safety, WS_FAULT_RUNAWAY_DETECTED));
    TEST_ASSERT_TRUE(ws_safety_monitor_is_fault_active(&s_safety, WS_FAULT_SENSOR_OPEN));

    /* Restart twice, the way ws_app_stop() and ws_app_start() do it. */
    const ws_safety_cfg_t cfg = s_safety.cfg;
    for (uint32_t i = 0u; i < 2u; ++i) {
        TEST_ASSERT_TRUE(WS_OK(s_safety.vtable->stop(&s_safety)));
        TEST_ASSERT_TRUE(WS_OK(ws_bus_init(&s_bus, &k_bus_cfg)));
        TEST_ASSERT_TRUE(WS_OK(s_safety.vtable->initialize(&s_safety, &cfg, NULL, 0u)));
        TEST_ASSERT_TRUE(WS_OK(s_safety.vtable->start(&s_safety)));
        TEST_ASSERT_EQUAL_INT(WS_HEALTH_DEGRADED, s_safety.vtable->health(&s_safety).state);
    }

    /* Good readings and ClearFault are not enough. The open-sensor fault did not carry over. */
    s_ssr_on = true;
    s_pub_sample(2500, WS_TEMP_VALID, 0u);
    s_send_fault_cmd(WS_CMD_CLEAR_FAULT, WS_FAULT_NONE, WS_ROLE_ADMIN);
    TEST_ASSERT_TRUE(WS_OK(ws_safety_monitor_step(&s_safety)));
    TEST_ASSERT_EQUAL_HEX16(1u << WS_FAULT_RUNAWAY_DETECTED,
                            ws_safety_monitor_active_mask(&s_safety));
    TEST_ASSERT_TRUE(ws_safety_monitor_requires_reset(&s_safety, WS_FAULT_RUNAWAY_DETECTED));
    TEST_ASSERT_FALSE(ws_safety_monitor_is_output_allowed(&s_safety));
    TEST_ASSERT_FALSE(s_ssr_on);

    s_send_fault_cmd(WS_CMD_RESET_FAULT, WS_FAULT_RUNAWAY_DETECTED, WS_ROLE_ADMIN);
    TEST_ASSERT_TRUE(WS_OK(ws_safety_monitor_step(&s_safety)));
    TEST_ASSERT_TRUE(ws_safety_monitor_is_output_allowed(&s_safety));
}

static void test_initialize_again_on_a_live_bus(void)
{
    const ws_isystem_t *vt = s_safety.vtable;
    const ws_safety_cfg_t cfg = s_safety.cfg;

    /* Refused while running, and the running monitor keeps working. */
    TEST_ASSERT_EQUAL_INT(WS_SYSTEM_INVALID_STATE, vt->initialize(&s_safety, &cfg, NULL, 0u).code);
    TEST_ASSERT_TRUE(WS_FAILED(ws_safety_monitor_setup(&s_safety, &cfg)));

    /* The bus is not reset here: with a config, without one, and after a separate setup(). */
    for (uint32_t i = 0u; i < 3u; ++i) {
        TEST_ASSERT_TRUE(WS_OK(vt->stop(&s_safety)));
        if (i == 2u) {
            TEST_ASSERT_TRUE(WS_OK(ws_safety_monitor_setup(&s_safety, &cfg)));
        }
        TEST_ASSERT_TRUE(WS_OK(vt->initialize(&s_safety, (i == 0u) ? &cfg : NULL, NULL, 0u)));
        TEST_ASSERT_TRUE(WS_OK(vt->start(&s_safety)));
        s_pub_sample(2500, WS_TEMP_VALID, 0u);
        TEST_ASSERT_TRUE(WS_OK(ws_safety_monitor_step(&s_safety)));
        TEST_ASSERT_TRUE(ws_safety_monitor_is_output_allowed(&s_safety));
    }

    /* The bus was reset, but no new config was given: it must attach again. */
    TEST_ASSERT_TRUE(WS_OK(vt->stop(&s_safety)));
    TEST_ASSERT_TRUE(WS_OK(ws_bus_init(&s_bus, &k_bus_cfg)));
    TEST_ASSERT_TRUE(WS_OK(vt->initialize(&s_safety, NULL, NULL, 0u)));
    TEST_ASSERT_TRUE(WS_OK(vt->start(&s_safety)));
    s_pub_sample(2500, WS_TEMP_VALID, 0u);
    TEST_ASSERT_TRUE(WS_OK(ws_safety_monitor_step(&s_safety)));
    TEST_ASSERT_TRUE(ws_safety_monitor_is_output_allowed(&s_safety));
}

static void test_failed_initialize_leaves_the_output_off(void)
{
    const ws_isystem_t *vt = s_safety.vtable;
    ws_safety_cfg_t bad = s_safety.cfg;
    ws_bus_t other = { 0 };
    TEST_ASSERT_TRUE(WS_OK(vt->stop(&s_safety)));

    s_ssr_on = true;
    bad.max_temp_centi_c = 0;
    TEST_ASSERT_TRUE(WS_FAILED(vt->initialize(&s_safety, &bad, NULL, 0u)));
    TEST_ASSERT_FALSE(s_ssr_on);

    /* The first bus still points at the queue, so moving to another one is refused. */
    s_ssr_on = true;
    TEST_ASSERT_TRUE(WS_OK(ws_bus_init(&other, &k_bus_cfg)));
    bad = s_safety.cfg;
    bad.bus = &other;
    TEST_ASSERT_TRUE(WS_FAILED(vt->initialize(&s_safety, &bad, NULL, 0u)));
    TEST_ASSERT_FALSE(s_ssr_on);
    TEST_ASSERT_EQUAL_PTR(&s_bus, s_safety.cfg.bus);

    /* A failed initialize cannot be started, even though an earlier one worked. */
    TEST_ASSERT_TRUE(WS_FAILED(vt->start(&s_safety)));
    TEST_ASSERT_EQUAL_INT(WS_HEALTH_FAILED, vt->health(&s_safety).state);

    /* The same when another queue already owns ResetFault on the new bus. */
    ws_queue_t thief = { 0 };
    WS_BUS_QUEUE_STORAGE(thief_store, 2u, 32u);
    const ws_queue_cfg_t thief_cfg = { .depth = 2u, .payload_size = 32u, .storage = &thief_store };
    TEST_ASSERT_TRUE(WS_OK(ws_bus_init(&s_bus, &k_bus_cfg)));
    TEST_ASSERT_TRUE(WS_OK(ws_bus_subscribe(&s_bus, &thief_cfg, &thief)));
    TEST_ASSERT_TRUE(WS_OK(ws_bus_register_command(&s_bus, WS_CMD_RESET_FAULT, &thief)));
    s_ssr_on = true;
    TEST_ASSERT_TRUE(WS_FAILED(vt->initialize(&s_safety, NULL, NULL, 0u)));
    TEST_ASSERT_FALSE(s_ssr_on);
    TEST_ASSERT_TRUE(WS_FAILED(vt->start(&s_safety)));

    /* Stray bits are not faults, and nothing could ever clear them. */
    TEST_ASSERT_TRUE(WS_OK(ws_bus_init(&s_bus, &k_bus_cfg)));
    s_safety.active_fault_mask = UINT16_MAX;
    s_safety.reset_required_mask = UINT16_MAX;
    TEST_ASSERT_TRUE(WS_OK(vt->initialize(&s_safety, NULL, NULL, 0u)));
    TEST_ASSERT_TRUE(WS_OK(vt->start(&s_safety)));
    s_pub_sample(2500, WS_TEMP_VALID, 0u);
    s_send_fault_cmd(WS_CMD_RESET_FAULT, WS_FAULT_NONE, WS_ROLE_ADMIN);
    TEST_ASSERT_TRUE(WS_OK(ws_safety_monitor_step(&s_safety)));
    TEST_ASSERT_TRUE(ws_safety_monitor_is_output_allowed(&s_safety));
}

static void test_restart_ignores_messages_from_before_the_stop(void)
{
    const ws_isystem_t *vt = s_safety.vtable;
    for (uint32_t i = 0u; i < 2u; ++i) {
        s_pub_window(true, 80u);
        s_pub_sample(2500, WS_TEMP_VALID, 0u); /* fresh enough to be believed, but never read */
        TEST_ASSERT_TRUE(WS_OK(vt->stop(&s_safety)));
        if (i == 1u) {
            TEST_ASSERT_TRUE(WS_OK(vt->initialize(&s_safety, NULL, NULL, 0u)));
        }
        TEST_ASSERT_TRUE(WS_OK(vt->start(&s_safety)));
        TEST_ASSERT_TRUE(WS_OK(ws_safety_monitor_step(&s_safety)));
        TEST_ASSERT_FALSE(ws_safety_monitor_is_output_allowed(&s_safety));
        TEST_ASSERT_FALSE(s_safety.heater_commanded_on);
    }
}

static void test_wiped_monitor_is_refused_until_the_bus_is_reset(void)
{
    const ws_safety_cfg_t cfg = s_safety.cfg;
    s_safety = (ws_safety_monitor_t){ 0 }; /* wrong: the bus still points at its queue */
    s_ssr_on = true;
    TEST_ASSERT_TRUE(WS_FAILED(ws_safety_monitor_vtable()->initialize(&s_safety, &cfg, NULL, 0u)));
    TEST_ASSERT_FALSE(s_ssr_on);
    TEST_ASSERT_TRUE(WS_OK(ws_bus_init(&s_bus, &k_bus_cfg)));
    TEST_ASSERT_TRUE(WS_OK(ws_safety_monitor_vtable()->initialize(&s_safety, &cfg, NULL, 0u)));
}

static void test_initialize_takes_a_config_and_refuses_what_it_cannot_apply(void)
{
    /* Only one system may handle the fault commands, so this one needs its own bus. */
    TEST_ASSERT_TRUE(WS_OK(ws_bus_init(&s_bus, &k_bus_cfg)));
    const ws_isystem_t *vt = ws_safety_monitor_vtable();
    ws_safety_monitor_t mon = { 0 };
    ws_safety_cfg_t cfg = k_plausibility_cfg;
    const uint8_t saved[1] = { 0u };
    TEST_ASSERT_TRUE(WS_FAILED(vt->initialize(&mon, NULL, NULL, 0u))); /* never configured */
    s_ssr_on = true;
    TEST_ASSERT_TRUE(WS_FAILED(vt->initialize(&mon, &cfg, saved, sizeof(saved))));
    TEST_ASSERT_FALSE(s_ssr_on); /* switched off through the config it refused */
    TEST_ASSERT_TRUE(WS_FAILED(vt->initialize(NULL, &cfg, NULL, 0u)));
    cfg.force_output_off = NULL;
    TEST_ASSERT_TRUE(WS_FAILED(vt->initialize(&mon, &cfg, NULL, 0u)));
    TEST_ASSERT_TRUE(WS_OK(vt->initialize(&mon, &k_plausibility_cfg, NULL, 0u)));
    TEST_ASSERT_EQUAL_INT32(28000, mon.cfg.max_temp_centi_c);
}

static void test_plausibility_config_validation(void)
{
    ws_safety_monitor_t mon = { 0 };
    ws_safety_cfg_t bad = k_plausibility_cfg;
    bad.no_rise_min_centi_c = 0;
    TEST_ASSERT_TRUE(WS_FAILED(ws_safety_monitor_setup(&mon, &bad)));
    bad = k_plausibility_cfg;
    bad.no_rise_duty_percent = 101u;
    TEST_ASSERT_TRUE(WS_FAILED(ws_safety_monitor_setup(&mon, &bad)));
    bad = k_plausibility_cfg;
    bad.idle_rise_max_centi_c = 0;
    TEST_ASSERT_TRUE(WS_FAILED(ws_safety_monitor_setup(&mon, &bad)));
    bad = k_plausibility_cfg;
    bad.idle_rise_window_ms = WS_SAFETY_IDLE_ANCHORS - 1u;
    TEST_ASSERT_TRUE(WS_FAILED(ws_safety_monitor_setup(&mon, &bad)));
}

static bool s_locked;

static bool s_is_locked(void *ctx)
{
    TEST_ASSERT_EQUAL_PTR(&s_locked, ctx);
    return s_locked;
}

static const ws_safety_limits_t k_built_in = {
    .max_temp_centi_c = 28000,
    .max_runaway_slope_centi_c_per_min = 24000,
    .sensor_stale_timeout_ms = 1000u,
};
static const ws_safety_limits_t k_floor = {
    .max_temp_centi_c = 15000,
    .max_runaway_slope_centi_c_per_min = 12000,
    .sensor_stale_timeout_ms = 500u,
};

/** Send SetSafetyLimits and return the type of its answer. */
static const char *s_set_limits(const void *cmd, uint16_t len, void *answer, uint16_t size)
{
    const ws_msg_header_t cmd_hdr = {
        .type = WS_CMD_SET_SAFETY_LIMITS,
        .source = "test_settings",
        .correlation_id = 88u,
    };
    ws_msg_header_t hdr = { 0 };
    uint16_t got = 0u;
    s_drain_observer();
    TEST_ASSERT_TRUE(WS_OK(ws_bus_publish(&s_bus, &cmd_hdr, cmd, len)));
    TEST_ASSERT_TRUE(WS_OK(ws_safety_monitor_step(&s_safety)));
    TEST_ASSERT_TRUE(WS_OK(ws_bus_receive(&s_obs_queue, &hdr, answer, size, &got)));
    TEST_ASSERT_EQUAL_UINT16(size, got);
    TEST_ASSERT_EQUAL_UINT32(88u, hdr.correlation_id);
    TEST_ASSERT_EQUAL_STRING("safety_monitor", hdr.source);
    return hdr.type;
}

static void s_expect_limits_refused(const ws_safety_limits_t *want, ws_safety_err_t error)
{
    const ws_safety_limits_t before = ws_safety_monitor_limits(&s_safety);
    const ws_set_safety_limits_cmd_t cmd = { .limits = *want, .actor = { .role = WS_ROLE_ADMIN } };
    ws_command_rejected_msg_t msg = { 0 };
    TEST_ASSERT_EQUAL_STRING(WS_EVT_COMMAND_REJECTED,
                             s_set_limits(&cmd, sizeof(cmd), &msg, sizeof(msg)));
    TEST_ASSERT_EQUAL_STRING(WS_CMD_SET_SAFETY_LIMITS, msg.command);
    TEST_ASSERT_EQUAL(error, msg.error);
    TEST_ASSERT_EQUAL_UINT8(WS_ROLE_ADMIN, msg.actor.role);
    const ws_safety_limits_t after = ws_safety_monitor_limits(&s_safety);
    TEST_ASSERT_EQUAL_MEMORY(&before, &after, sizeof(after));
}

static void s_accept_limits(const ws_safety_limits_t *want)
{
    const ws_set_safety_limits_cmd_t cmd = { .limits = *want, .actor = { .role = WS_ROLE_ADMIN } };
    ws_safety_limits_changed_msg_t msg = { 0 };
    TEST_ASSERT_EQUAL_STRING(WS_EVT_SAFETY_LIMITS_CHANGED,
                             s_set_limits(&cmd, sizeof(cmd), &msg, sizeof(msg)));
    TEST_ASSERT_EQUAL_MEMORY(want, &msg.limits, sizeof(*want));
    TEST_ASSERT_EQUAL_UINT8(WS_ROLE_ADMIN, msg.actor.role);
    const ws_safety_limits_t now = ws_safety_monitor_limits(&s_safety);
    TEST_ASSERT_EQUAL_MEMORY(want, &now, sizeof(now));
}

static void s_start_with_adjustable_limits(void)
{
    ws_safety_cfg_t cfg = k_plausibility_cfg;
    cfg.settings_locked = s_is_locked;
    cfg.settings_locked_ctx = &s_locked;
    cfg.limit_floor = k_floor;
    s_locked = false;
    s_restart_with(&cfg);
    const ws_queue_cfg_t obs_cfg = {
        .depth = 32u,
        .payload_size = 32u,
        .overflow = WS_OVERFLOW_DROP_OLDEST,
        .storage = &s_obs_storage,
    };
    s_obs_queue = (ws_queue_t){ 0 };
    TEST_ASSERT_TRUE(WS_OK(ws_bus_subscribe(&s_bus, &obs_cfg, &s_obs_queue)));
}

static void test_limits_can_only_get_stricter_than_the_build(void)
{
    s_start_with_adjustable_limits();
    s_accept_limits(&k_floor);
    s_accept_limits(&k_built_in); /* back up to the built-in values, but no further */

    for (uint32_t field = 0u; field < 3u; ++field) {
        ws_safety_limits_t high = k_built_in;
        ws_safety_limits_t low = k_floor;
        if (field == 0u) {
            high.max_temp_centi_c += 1;
            low.max_temp_centi_c -= 1;
        } else if (field == 1u) {
            high.max_runaway_slope_centi_c_per_min += 1;
            low.max_runaway_slope_centi_c_per_min -= 1;
        } else {
            high.sensor_stale_timeout_ms += 1u;
            low.sensor_stale_timeout_ms -= 1u;
        }
        s_expect_limits_refused(&high, WS_SAFETY_LIMIT_OUT_OF_RANGE);
        s_expect_limits_refused(&low, WS_SAFETY_LIMIT_OUT_OF_RANGE);
    }

    s_locked = true; /* a run is active */
    s_expect_limits_refused(&k_floor, WS_SAFETY_SETTINGS_LOCKED);

    const uint8_t junk[3] = { 0u };
    ws_command_rejected_msg_t msg = { 0 };
    TEST_ASSERT_EQUAL_STRING(WS_EVT_COMMAND_REJECTED,
                             s_set_limits(junk, sizeof(junk), &msg, sizeof(msg)));
    TEST_ASSERT_EQUAL(WS_SAFETY_BAD_COMMAND, msg.error);
    TEST_ASSERT_EQUAL_UINT8(WS_ROLE_SYSTEM, msg.actor.role);
}

static void test_stricter_limits_really_trip_earlier(void)
{
    s_start_with_adjustable_limits();
    s_accept_limits(&k_floor);
    s_pub_sample(15000, WS_TEMP_VALID, 0u);
    TEST_ASSERT_TRUE(WS_OK(ws_safety_monitor_step(&s_safety)));
    TEST_ASSERT_TRUE(ws_safety_monitor_is_output_allowed(&s_safety));
    s_pub_sample(15025, WS_TEMP_VALID, 0u);
    TEST_ASSERT_TRUE(WS_OK(ws_safety_monitor_step(&s_safety)));
    TEST_ASSERT_TRUE(ws_safety_monitor_is_fault_active(&s_safety, WS_FAULT_OVERTEMP));

    s_start_with_adjustable_limits();
    s_accept_limits(&k_floor);
    s_pub_window(true, 50u);
    s_pub_sample(5000, WS_TEMP_VALID, 0u);
    TEST_ASSERT_TRUE(WS_OK(ws_safety_monitor_step(&s_safety)));
    s_sim_us += UINT64_C(499000);
    TEST_ASSERT_TRUE(WS_OK(ws_safety_monitor_step(&s_safety)));
    TEST_ASSERT_FALSE(ws_safety_monitor_is_fault_active(&s_safety, WS_FAULT_SENSOR_STALE));
    s_sim_us += UINT64_C(1000);
    TEST_ASSERT_TRUE(WS_OK(ws_safety_monitor_step(&s_safety)));
    TEST_ASSERT_TRUE(ws_safety_monitor_is_fault_active(&s_safety, WS_FAULT_SENSOR_STALE));

    s_start_with_adjustable_limits();
    s_accept_limits(&k_floor);
    s_pub_window(true, 50u);
    for (uint32_t i = 0u; i <= 4u; ++i) { /* 3 C/s: allowed by the build, not by the floor */
        s_pub_sample(5000 + ((ws_temp_centi_c_t)i * 75), WS_TEMP_VALID, 0u);
        TEST_ASSERT_TRUE(WS_OK(ws_safety_monitor_step(&s_safety)));
        s_sim_us += UINT64_C(250000);
    }
    TEST_ASSERT_TRUE(ws_safety_monitor_is_fault_active(&s_safety, WS_FAULT_RUNAWAY_DETECTED));
}

/* The oven is already hotter than the new limit: trip now, not with the next sample. */
static void test_a_lower_limit_is_checked_at_once(void)
{
    s_start_with_adjustable_limits();
    s_pub_sample(20000, WS_TEMP_VALID, 0u);
    TEST_ASSERT_TRUE(WS_OK(ws_safety_monitor_step(&s_safety)));
    TEST_ASSERT_TRUE(ws_safety_monitor_is_output_allowed(&s_safety));
    s_accept_limits(&k_floor); /* 150 C */
    TEST_ASSERT_TRUE(ws_safety_monitor_is_fault_active(&s_safety, WS_FAULT_OVERTEMP));
    TEST_ASSERT_FALSE(ws_safety_monitor_is_output_allowed(&s_safety));
}

/* A new configuration brings the built-in limits back, and stays the ceiling. */
static void test_a_new_configuration_undoes_the_limits(void)
{
    s_start_with_adjustable_limits();
    s_accept_limits(&k_floor);
    const ws_isystem_t *vt = s_safety.vtable;
    ws_safety_cfg_t cfg = s_safety.cfg;
    cfg.max_temp_centi_c = 26000;
    TEST_ASSERT_TRUE(WS_OK(vt->stop(&s_safety)));
    TEST_ASSERT_TRUE(WS_OK(vt->initialize(&s_safety, &cfg, NULL, 0u)));
    TEST_ASSERT_TRUE(WS_OK(vt->start(&s_safety)));
    TEST_ASSERT_EQUAL_INT32(26000, ws_safety_monitor_limits(&s_safety).max_temp_centi_c);
    ws_safety_limits_t want = k_floor;
    want.max_temp_centi_c = 26001;
    s_expect_limits_refused(&want, WS_SAFETY_LIMIT_OUT_OF_RANGE);
    TEST_ASSERT_EQUAL_INT32(0, ws_safety_monitor_limits(NULL).max_temp_centi_c);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_f1_sensor_open_short_noise_and_clear_semantics);
    RUN_TEST(test_f2_sensor_stale_trips_and_recovers);
    RUN_TEST(test_f3_runaway_slope_latched_requires_explicit_reset);
    RUN_TEST(test_f4_overtemp_trips_and_blocks_clear_until_cooled);
    RUN_TEST(test_f5_output_timeout_trips_on_control_stall);
    RUN_TEST(test_single_handler_fault_command_seam);
    RUN_TEST(test_staleness_clear_guards_and_uint32_wrap);
    RUN_TEST(test_output_held_until_first_valid_sample);
    RUN_TEST(test_newer_timestamps_are_fresh_not_ancient);
    RUN_TEST(test_surge_through_overtemp_still_latches_runaway);
    RUN_TEST(test_overtemp_ignores_a_negative_calibration_offset);
    RUN_TEST(test_f15_no_temperature_rise_at_high_duty);
    RUN_TEST(test_f15_quiet_on_real_ramps_and_holds);
    RUN_TEST(test_f16_uncommanded_heat);
    RUN_TEST(test_f16_catches_a_slow_steady_climb);
    RUN_TEST(test_f16_slow_burst_is_caught_at_any_phase);
    RUN_TEST(test_f16_ignores_a_slow_drift);
    RUN_TEST(test_f16_burst_is_caught_at_any_phase);
    RUN_TEST(test_f16_still_armed_after_a_month_idle);
    RUN_TEST(test_restart_holds_output_for_a_new_sample);
    RUN_TEST(test_latched_fault_survives_an_app_restart);
    RUN_TEST(test_initialize_again_on_a_live_bus);
    RUN_TEST(test_failed_initialize_leaves_the_output_off);
    RUN_TEST(test_restart_ignores_messages_from_before_the_stop);
    RUN_TEST(test_wiped_monitor_is_refused_until_the_bus_is_reset);
    RUN_TEST(test_initialize_takes_a_config_and_refuses_what_it_cannot_apply);
    RUN_TEST(test_plausibility_config_validation);
    RUN_TEST(test_limits_can_only_get_stricter_than_the_build);
    RUN_TEST(test_stricter_limits_really_trip_earlier);
    RUN_TEST(test_a_lower_limit_is_checked_at_once);
    RUN_TEST(test_a_new_configuration_undoes_the_limits);
    return UNITY_END();
}
