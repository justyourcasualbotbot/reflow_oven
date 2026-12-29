/**
 * @file temp_sampling_test.c
 * @brief Unity host tests for the temp_sampling system (P2.S2.T2).
 *
 * Tests against an in-process ws-bus with steerable clock:
 *   - ws_isystem_t lifecycle & health transitions
 *   - 100 ms sample cadence
 *   - C * 100 conversion, moving-average filter, calibration offset, filter reset on fault
 *   - fault classification (OPEN, SHORT, NOISE frame, NOISE spike, SPI_COMM)
 *   - 8 x 16 B DropOldest inbound queue behavior (project_understanding.md §3.3)
 */
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include <unity.h>

#include <reflow_events.h>
#include <temp_sampling.h>
#include <ws/bus/bus.h>

static uint64_t s_sim_us = 0u;

static uint64_t s_now_us(void)
{
    return s_sim_us;
}

typedef struct {
    ws_max31855_err_t next_err;
    ws_temp_centi_c_t tc_centi_c;
    ws_temp_centi_c_t cjc_centi_c;
    uint8_t fault_bits;
    uint32_t read_count;
} fake_reader_t;

static ws_max31855_error_t s_fake_read(void *ctx, ws_max31855_reading_t *out)
{
    fake_reader_t *r = (fake_reader_t *)ctx;
    r->read_count += 1u;
    *out = (ws_max31855_reading_t){
        .thermocouple_centi_c = r->tc_centi_c,
        .internal_centi_c = r->cjc_centi_c,
        .raw_frame = 0u,
        .fault_bits = r->fault_bits,
    };
    if (r->next_err != WS_MAX31855_OK) {
        return WS_ERR(ws_max31855_error_t, r->next_err, WS_SEVERITY_DEGRADED, "injected fault",
                      "fake_reader");
    }
    return WS_ERR_OK(ws_max31855_error_t);
}

static ws_bus_t s_bus;
static ws_queue_t s_obs_queue;
WS_BUS_QUEUE_STORAGE(s_obs_storage, 16u, 32u);

static ws_temp_sampling_t s_sys;
static fake_reader_t s_reader;

static const ws_bus_cfg_t k_bus_cfg = {
    .max_subscribers = 4u,
    .now_us = s_now_us,
};

static bool s_pop_sample(ws_temp_sample_msg_t *out)
{
    for (;;) {
        ws_msg_header_t hdr = { 0 };
        uint8_t payload[32];
        uint16_t len = 0u;
        if (WS_FAILED(ws_bus_receive(&s_obs_queue, &hdr, payload, sizeof(payload), &len))) {
            return false;
        }
        if (hdr.type != NULL && strcmp(hdr.type, WS_EVT_TEMPERATURE_SAMPLED) == 0 &&
            len == (uint16_t)sizeof(*out)) {
            return ws_copy_bytes(out, sizeof(*out), payload, sizeof(*out));
        }
    }
}

void setUp(void)
{
    s_sim_us = 0u;
    s_reader = (fake_reader_t){
        .next_err = WS_MAX31855_OK,
        .tc_centi_c = 2500,
        .cjc_centi_c = 2400,
        .fault_bits = 0u,
        .read_count = 0u,
    };
    s_bus = (ws_bus_t){ 0 };
    s_obs_queue = (ws_queue_t){ 0 };

    TEST_ASSERT_TRUE(WS_OK(ws_bus_init(&s_bus, &k_bus_cfg)));
    const ws_queue_cfg_t obs_cfg = {
        .depth = 16u,
        .payload_size = 32u,
        .overflow = WS_OVERFLOW_DROP_OLDEST,
        .filters = NULL,
        .filter_count = 0u,
        .storage = &s_obs_storage,
    };
    TEST_ASSERT_TRUE(WS_OK(ws_bus_subscribe(&s_bus, &obs_cfg, &s_obs_queue)));

    const ws_temp_sampling_cfg_t cfg = {
        .bus = &s_bus,
        .now_us = s_now_us,
        .reader = s_fake_read,
        .reader_ctx = &s_reader,
        .sample_period_ms = 100u,
        .filter_window = 4u,
        .cal_offset_centi_c = 0,
        .max_step_centi_c = 5000,
    };
    s_sys = (ws_temp_sampling_t){ 0 };
    TEST_ASSERT_TRUE(WS_OK(ws_temp_sampling_setup(&s_sys, &cfg)));
}

void tearDown(void)
{
}

static void test_lifecycle_and_100ms_cadence(void)
{
    const ws_isystem_t *vt = s_sys.vtable;
    TEST_ASSERT_EQUAL_STRING("temp_sampling", vt->name(&s_sys));
    TEST_ASSERT_EQUAL_INT(WS_HEALTH_STOPPED, vt->health(&s_sys).state);

    /* Cannot step before init/start. */
    bool sampled = false;
    TEST_ASSERT_EQUAL_INT(WS_TEMP_SAMPLING_NOT_RUNNING,
                          ws_temp_sampling_step(&s_sys, &sampled).code);

    TEST_ASSERT_TRUE(WS_OK(vt->initialize(&s_sys, NULL, NULL, 0u)));
    TEST_ASSERT_TRUE(WS_OK(vt->start(&s_sys)));
    TEST_ASSERT_EQUAL_INT(WS_HEALTH_HEALTHY, vt->health(&s_sys).state);

    /* t = 0 ms: first sample fires immediately. */
    TEST_ASSERT_TRUE(WS_OK(ws_temp_sampling_step(&s_sys, &sampled)));
    TEST_ASSERT_TRUE(sampled);
    TEST_ASSERT_EQUAL_UINT32(1u, s_reader.read_count);

    /* t = 50 ms and t = 99 ms: cadence not met, no sensor read. */
    s_sim_us = UINT64_C(50000);
    TEST_ASSERT_TRUE(WS_OK(ws_temp_sampling_step(&s_sys, &sampled)));
    TEST_ASSERT_FALSE(sampled);
    s_sim_us = UINT64_C(99000);
    TEST_ASSERT_TRUE(WS_OK(ws_temp_sampling_step(&s_sys, &sampled)));
    TEST_ASSERT_FALSE(sampled);
    TEST_ASSERT_EQUAL_UINT32(1u, s_reader.read_count);

    /* t = 100 ms: second sample fires. */
    s_sim_us = UINT64_C(100000);
    TEST_ASSERT_TRUE(WS_OK(ws_temp_sampling_step(&s_sys, &sampled)));
    TEST_ASSERT_TRUE(sampled);
    TEST_ASSERT_EQUAL_UINT32(2u, s_reader.read_count);

    TEST_ASSERT_TRUE(WS_OK(vt->stop(&s_sys)));
    TEST_ASSERT_EQUAL_INT(WS_HEALTH_STOPPED, vt->health(&s_sys).state);
}

static void test_moving_average_filter_and_cal_offset(void)
{
    const ws_isystem_t *vt = s_sys.vtable;
    TEST_ASSERT_TRUE(WS_OK(vt->initialize(&s_sys, NULL, NULL, 0u)));
    TEST_ASSERT_TRUE(WS_OK(vt->start(&s_sys)));

    /* Feed 4 valid readings: 20.00, 22.00, 24.00, 26.00 -> averages 20, 21, 22, 23 C. */
    const ws_temp_centi_c_t seq[5] = { 2000, 2200, 2400, 2600, 2800 };
    const ws_temp_centi_c_t exp[5] = { 2000, 2100, 2200, 2300, 2500 };

    for (uint32_t i = 0u; i < 5u; ++i) {
        s_sim_us = (uint64_t)i * UINT64_C(100000);
        s_reader.tc_centi_c = seq[i];
        bool sampled = false;
        TEST_ASSERT_TRUE(WS_OK(ws_temp_sampling_step(&s_sys, &sampled)));
        TEST_ASSERT_TRUE(sampled);

        ws_temp_sample_msg_t msg = { 0 };
        TEST_ASSERT_TRUE(s_pop_sample(&msg));
        TEST_ASSERT_EQUAL_UINT8((uint8_t)WS_TEMP_VALID, msg.validity);
        TEST_ASSERT_EQUAL_INT32(exp[i], msg.temp_centi_c);
        TEST_ASSERT_EQUAL_UINT32(i * 100u, msg.sample_time_ms);
    }
}

static void test_fault_classification_and_spi_path(void)
{
    const ws_isystem_t *vt = s_sys.vtable;
    TEST_ASSERT_TRUE(WS_OK(vt->initialize(&s_sys, NULL, NULL, 0u)));
    TEST_ASSERT_TRUE(WS_OK(vt->start(&s_sys)));

    ws_temp_sample_msg_t msg = { 0 };

    /* Start valid at 100.00 C. */
    s_reader.tc_centi_c = 10000;
    TEST_ASSERT_TRUE(WS_OK(ws_temp_sampling_step(&s_sys, NULL)));
    TEST_ASSERT_TRUE(s_pop_sample(&msg));
    TEST_ASSERT_EQUAL_UINT8((uint8_t)WS_TEMP_VALID, msg.validity);

    /* Noise spike (+80 C in 100 ms > 50 C limit) -> WS_TEMP_FAULT_NOISE, filter unpolluted. */
    s_sim_us += UINT64_C(100000);
    s_reader.tc_centi_c = 18000;
    TEST_ASSERT_TRUE(WS_OK(ws_temp_sampling_step(&s_sys, NULL)));
    TEST_ASSERT_TRUE(s_pop_sample(&msg));
    TEST_ASSERT_EQUAL_UINT8((uint8_t)WS_TEMP_FAULT_NOISE, msg.validity);
    TEST_ASSERT_EQUAL_INT(WS_HEALTH_DEGRADED, vt->health(&s_sys).state);

    /* Open circuit -> WS_TEMP_FAULT_OPEN. */
    s_sim_us += UINT64_C(100000);
    s_reader.next_err = WS_MAX31855_SENSOR_OPEN;
    s_reader.fault_bits = WS_MAX31855_FLAG_OC;
    TEST_ASSERT_TRUE(WS_OK(ws_temp_sampling_step(&s_sys, NULL)));
    TEST_ASSERT_TRUE(s_pop_sample(&msg));
    TEST_ASSERT_EQUAL_UINT8((uint8_t)WS_TEMP_FAULT_OPEN, msg.validity);
    TEST_ASSERT_EQUAL_UINT8(WS_MAX31855_FLAG_OC, msg.fault_flags);

    /* Short circuit -> WS_TEMP_FAULT_SHORT. */
    s_sim_us += UINT64_C(100000);
    s_reader.next_err = WS_MAX31855_SENSOR_SHORT;
    s_reader.fault_bits = WS_MAX31855_FLAG_SCG;
    TEST_ASSERT_TRUE(WS_OK(ws_temp_sampling_step(&s_sys, NULL)));
    TEST_ASSERT_TRUE(s_pop_sample(&msg));
    TEST_ASSERT_EQUAL_UINT8((uint8_t)WS_TEMP_FAULT_SHORT, msg.validity);

    /* SPI comm error -> WS_TEMP_FAULT_SPI_COMM. */
    s_sim_us += UINT64_C(100000);
    s_reader.next_err = WS_MAX31855_SPI_COMM;
    s_reader.fault_bits = 0u;
    TEST_ASSERT_TRUE(WS_OK(ws_temp_sampling_step(&s_sys, NULL)));
    TEST_ASSERT_TRUE(s_pop_sample(&msg));
    TEST_ASSERT_EQUAL_UINT8((uint8_t)WS_TEMP_FAULT_SPI_COMM, msg.validity);

    /* Recovery back to valid 30.00 C: filter was reset on fault, so output is immediately 30.00 C.
     */
    s_sim_us += UINT64_C(100000);
    s_reader.next_err = WS_MAX31855_OK;
    s_reader.tc_centi_c = 3000;
    TEST_ASSERT_TRUE(WS_OK(ws_temp_sampling_step(&s_sys, NULL)));
    TEST_ASSERT_TRUE(s_pop_sample(&msg));
    TEST_ASSERT_EQUAL_UINT8((uint8_t)WS_TEMP_VALID, msg.validity);
    TEST_ASSERT_EQUAL_INT32(3000, msg.temp_centi_c);
    TEST_ASSERT_EQUAL_INT(WS_HEALTH_HEALTHY, vt->health(&s_sys).state);

    /* Hardware SENSOR_NOISE outage followed by +90 C shift resets baseline and recovers cleanly. */
    s_sim_us += UINT64_C(100000);
    s_reader.next_err = WS_MAX31855_SENSOR_NOISE;
    TEST_ASSERT_TRUE(WS_OK(ws_temp_sampling_step(&s_sys, NULL)));
    TEST_ASSERT_TRUE(s_pop_sample(&msg));
    TEST_ASSERT_EQUAL_UINT8((uint8_t)WS_TEMP_FAULT_NOISE, msg.validity);

    s_sim_us += UINT64_C(100000);
    s_reader.next_err = WS_MAX31855_OK;
    s_reader.tc_centi_c = 12000;
    TEST_ASSERT_TRUE(WS_OK(ws_temp_sampling_step(&s_sys, NULL)));
    TEST_ASSERT_TRUE(s_pop_sample(&msg));
    TEST_ASSERT_EQUAL_UINT8((uint8_t)WS_TEMP_VALID, msg.validity);
    TEST_ASSERT_EQUAL_INT32(12000, msg.temp_centi_c);

    /* Sustained +80 C plateau shift with realistic 110 ms loop jitter: spikes #1 and #2 stay
     * rejected even though cumulative elapsed > 200 ms, and spike #3 hits REBASE_COUNT cleanly. */
    s_reader.tc_centi_c = 20000;
    for (uint8_t i = 0u; i < (WS_TEMP_SPIKE_REBASE_COUNT - 1u); ++i) {
        s_sim_us += UINT64_C(110000);
        TEST_ASSERT_TRUE(WS_OK(ws_temp_sampling_step(&s_sys, NULL)));
        TEST_ASSERT_TRUE(s_pop_sample(&msg));
        TEST_ASSERT_EQUAL_UINT8((uint8_t)WS_TEMP_FAULT_NOISE, msg.validity);
    }
    s_sim_us += UINT64_C(110000);
    TEST_ASSERT_TRUE(WS_OK(ws_temp_sampling_step(&s_sys, NULL)));
    TEST_ASSERT_TRUE(s_pop_sample(&msg));
    TEST_ASSERT_EQUAL_UINT8((uint8_t)WS_TEMP_VALID, msg.validity);
    TEST_ASSERT_EQUAL_INT32(20000, msg.temp_centi_c);

    /* Sampling gap > 2*sample_period_ms followed by +80 C shift re-anchors without wedging. */
    s_sim_us += UINT64_C(500000);
    s_reader.tc_centi_c = 28000;
    TEST_ASSERT_TRUE(WS_OK(ws_temp_sampling_step(&s_sys, NULL)));
    TEST_ASSERT_TRUE(s_pop_sample(&msg));
    TEST_ASSERT_EQUAL_UINT8((uint8_t)WS_TEMP_VALID, msg.validity);
    TEST_ASSERT_EQUAL_INT32(28000, msg.temp_centi_c);
}

/* Three unrelated spikes in a row are interference, not a new plateau. */
static void test_scattered_spikes_never_become_valid(void)
{
    static const ws_temp_centi_c_t k_garbage[] = { 40000, -15000, 10000, 60000, 20000, 90000 };
    ws_temp_sample_msg_t msg = { 0 };
    TEST_ASSERT_TRUE(WS_OK(s_sys.vtable->initialize(&s_sys, NULL, NULL, 0u)));
    TEST_ASSERT_TRUE(WS_OK(s_sys.vtable->start(&s_sys)));
    TEST_ASSERT_TRUE(WS_OK(ws_temp_sampling_step(&s_sys, NULL)));
    TEST_ASSERT_TRUE(s_pop_sample(&msg));
    TEST_ASSERT_EQUAL_UINT8((uint8_t)WS_TEMP_VALID, msg.validity);

    for (size_t i = 0u; i < (sizeof(k_garbage) / sizeof(k_garbage[0])); ++i) {
        s_sim_us += UINT64_C(100000);
        s_reader.tc_centi_c = k_garbage[i];
        TEST_ASSERT_TRUE(WS_OK(ws_temp_sampling_step(&s_sys, NULL)));
        TEST_ASSERT_TRUE(s_pop_sample(&msg));
        TEST_ASSERT_EQUAL_UINT8((uint8_t)WS_TEMP_FAULT_NOISE, msg.validity);
    }

    /* The real temperature is still accepted straight away. */
    s_sim_us += UINT64_C(100000);
    s_reader.tc_centi_c = 2600;
    TEST_ASSERT_TRUE(WS_OK(ws_temp_sampling_step(&s_sys, NULL)));
    TEST_ASSERT_TRUE(s_pop_sample(&msg));
    TEST_ASSERT_EQUAL_UINT8((uint8_t)WS_TEMP_VALID, msg.validity);
}

static void test_sample_carries_the_uncalibrated_temperature(void)
{
    ws_temp_sampling_cfg_t cfg = s_sys.cfg;
    cfg.cal_offset_centi_c = -1000;
    ws_temp_sample_msg_t msg = { 0 };
    TEST_ASSERT_TRUE(WS_OK(ws_temp_sampling_setup(&s_sys, &cfg)));
    TEST_ASSERT_TRUE(WS_OK(s_sys.vtable->initialize(&s_sys, NULL, NULL, 0u)));
    TEST_ASSERT_TRUE(WS_OK(s_sys.vtable->start(&s_sys)));
    s_reader.tc_centi_c = 32500;
    TEST_ASSERT_TRUE(WS_OK(ws_temp_sampling_step(&s_sys, NULL)));
    TEST_ASSERT_TRUE(s_pop_sample(&msg));
    TEST_ASSERT_EQUAL_INT32(31500, msg.temp_centi_c);
    TEST_ASSERT_EQUAL_INT32(32500, msg.raw_temp_centi_c);
}

static void test_initialize_takes_a_config_and_refuses_what_it_cannot_apply(void)
{
    const ws_isystem_t *vt = ws_temp_sampling_vtable();
    ws_temp_sampling_cfg_t cfg = s_sys.cfg;
    const uint8_t saved[1] = { 0u };
    s_sys = (ws_temp_sampling_t){ 0 };
    TEST_ASSERT_TRUE(WS_FAILED(vt->initialize(&s_sys, NULL, NULL, 0u))); /* never configured */
    TEST_ASSERT_TRUE(WS_FAILED(vt->initialize(&s_sys, &cfg, saved, sizeof(saved))));
    TEST_ASSERT_TRUE(WS_FAILED(vt->initialize(NULL, &cfg, NULL, 0u)));
    TEST_ASSERT_TRUE(WS_OK(vt->initialize(&s_sys, &cfg, NULL, 0u)));
    TEST_ASSERT_EQUAL_UINT32(100u, s_sys.cfg.sample_period_ms);
    cfg.filter_window = 0u;
    TEST_ASSERT_TRUE(WS_FAILED(vt->initialize(&s_sys, &cfg, NULL, 0u)));
    TEST_ASSERT_TRUE(WS_FAILED(vt->start(&s_sys)));
    TEST_ASSERT_EQUAL_INT(WS_HEALTH_FAILED, vt->health(&s_sys).state);
}

static void test_initialize_again_keeps_the_calibration_command_working(void)
{
    const ws_isystem_t *vt = s_sys.vtable;
    const ws_temp_sampling_cfg_t cfg = s_sys.cfg;
    const ws_msg_header_t hdr = { .type = WS_CMD_SET_TEMP_CAL, .source = "test_settings" };
    for (int32_t i = 1; i <= 4; ++i) {
        if (i == 4) {
            TEST_ASSERT_TRUE(WS_OK(ws_bus_init(&s_bus, &k_bus_cfg)));
        }
        TEST_ASSERT_TRUE(WS_OK(vt->initialize(&s_sys, (i == 2) ? &cfg : NULL, NULL, 0u)));
        TEST_ASSERT_TRUE(WS_OK(vt->start(&s_sys)));
        TEST_ASSERT_EQUAL_INT(WS_SYSTEM_INVALID_STATE, vt->initialize(&s_sys, &cfg, NULL, 0u).code);
        TEST_ASSERT_TRUE(WS_OK(ws_temp_sampling_step(&s_sys, NULL)));
        TEST_ASSERT_NOT_EQUAL_INT32(400, ws_temp_sampling_cal_offset(&s_sys));

        const ws_set_temp_cal_cmd_t cmd = { .cal_offset_centi_c = i * 25 };
        TEST_ASSERT_TRUE(WS_OK(ws_bus_publish(&s_bus, &hdr, &cmd, (uint16_t)sizeof(cmd))));
        TEST_ASSERT_TRUE(WS_OK(ws_temp_sampling_step(&s_sys, NULL)));
        TEST_ASSERT_EQUAL_INT32(i * 25, ws_temp_sampling_cal_offset(&s_sys));

        /* Never read before the stop, so it must not be applied after the restart. */
        const ws_set_temp_cal_cmd_t late = { .cal_offset_centi_c = 400 };
        TEST_ASSERT_TRUE(WS_OK(ws_bus_publish(&s_bus, &hdr, &late, (uint16_t)sizeof(late))));
        TEST_ASSERT_TRUE(WS_OK(vt->stop(&s_sys)));
    }
}

static void test_inbound_queue_8x16_drop_oldest(void)
{
    const ws_isystem_t *vt = s_sys.vtable;
    TEST_ASSERT_TRUE(WS_OK(vt->initialize(&s_sys, NULL, NULL, 0u)));
    TEST_ASSERT_TRUE(WS_OK(vt->start(&s_sys)));

    /* Flood 12 SetTempCalOffset commands into the 8-deep DropOldest inbound queue. */
    for (int32_t i = 1; i <= 12; ++i) {
        const ws_set_temp_cal_cmd_t cmd = {
            .cal_offset_centi_c = i * 25,
            .actor = { .role = (uint8_t)WS_ROLE_ADMIN, .account_id = 1u },
            .reserved = 0u,
        };
        const ws_msg_header_t hdr = {
            .type = WS_CMD_SET_TEMP_CAL,
            .source = "test_settings",
            .timestamp_us = 0u,
            .correlation_id = ws_bus_next_correlation(&s_bus),
            .expects_response = false,
        };
        TEST_ASSERT_TRUE(WS_OK(ws_bus_publish(&s_bus, &hdr, &cmd, (uint16_t)sizeof(cmd))));
    }

    /* Queue depth is capped at 8 (oldest 4 dropped, newest 8 kept). */
    TEST_ASSERT_EQUAL_UINT16(WS_TEMP_SAMPLING_QUEUE_DEPTH, s_sys.inbound_queue.count);

    s_reader.tc_centi_c = 2500;
    TEST_ASSERT_TRUE(WS_OK(ws_temp_sampling_step(&s_sys, NULL)));
    TEST_ASSERT_EQUAL_UINT16(0u, s_sys.inbound_queue.count);
    TEST_ASSERT_EQUAL_INT32(300, ws_temp_sampling_cal_offset(&s_sys));

    ws_temp_sample_msg_t msg = { 0 };
    TEST_ASSERT_TRUE(s_pop_sample(&msg));
    TEST_ASSERT_EQUAL_INT32(2800, msg.temp_centi_c); /* 25.00 + 3.00 C offset */
}

static bool s_locked;

static bool s_is_locked(void *ctx)
{
    TEST_ASSERT_EQUAL_PTR(&s_locked, ctx);
    return s_locked;
}

/** Send a calibration command and return the type of its answer. */
static const char *s_calibrate(const void *cmd, uint16_t len, void *answer, uint16_t size)
{
    const ws_msg_header_t cmd_hdr = {
        .type = WS_CMD_SET_TEMP_CAL,
        .source = "test_settings",
        .correlation_id = 77u,
    };
    ws_msg_header_t hdr = { 0 };
    uint16_t got = 0u;
    while (WS_OK(ws_bus_receive(&s_obs_queue, &hdr, (uint8_t[32]){ 0 }, 32u, &got))) {
    }
    TEST_ASSERT_TRUE(WS_OK(ws_bus_publish(&s_bus, &cmd_hdr, cmd, len)));
    TEST_ASSERT_TRUE(WS_OK(ws_temp_sampling_step(&s_sys, NULL)));
    TEST_ASSERT_TRUE(WS_OK(ws_bus_receive(&s_obs_queue, &hdr, answer, size, &got)));
    TEST_ASSERT_EQUAL_UINT16(size, got);
    TEST_ASSERT_EQUAL_UINT32(77u, hdr.correlation_id);
    TEST_ASSERT_EQUAL_STRING("temp_sampling", hdr.source);
    return hdr.type;
}

static void s_expect_refused(const void *cmd, uint16_t len, ws_temp_sampling_err_t error,
                             uint8_t role)
{
    ws_command_rejected_msg_t msg = { 0 };
    TEST_ASSERT_EQUAL_STRING(WS_EVT_COMMAND_REJECTED, s_calibrate(cmd, len, &msg, sizeof(msg)));
    TEST_ASSERT_EQUAL_STRING(WS_CMD_SET_TEMP_CAL, msg.command);
    TEST_ASSERT_EQUAL(error, msg.error);
    TEST_ASSERT_EQUAL_UINT8(role, msg.actor.role);
}

static void test_every_calibration_command_is_answered(void)
{
    ws_temp_sampling_cfg_t cfg = s_sys.cfg;
    cfg.settings_locked = s_is_locked;
    cfg.settings_locked_ctx = &s_locked;
    s_locked = false;
    TEST_ASSERT_TRUE(WS_OK(s_sys.vtable->initialize(&s_sys, &cfg, NULL, 0u)));
    TEST_ASSERT_TRUE(WS_OK(s_sys.vtable->start(&s_sys)));

    ws_set_temp_cal_cmd_t cmd = { .cal_offset_centi_c = 1000,
                                  .actor = { .role = WS_ROLE_ADMIN, .account_id = 3u } };
    ws_temp_cal_changed_msg_t done = { 0 };
    for (int32_t sign = 1; sign >= -1; sign -= 2) { /* both limits are allowed */
        cmd.cal_offset_centi_c = sign * 1000;
        TEST_ASSERT_EQUAL_STRING(WS_EVT_TEMP_CAL_CHANGED,
                                 s_calibrate(&cmd, sizeof(cmd), &done, sizeof(done)));
        TEST_ASSERT_EQUAL_INT32(sign * 1000, done.cal_offset_centi_c);
        TEST_ASSERT_EQUAL_UINT8(3u, done.actor.account_id);
    }

    cmd.cal_offset_centi_c = 1001;
    s_expect_refused(&cmd, sizeof(cmd), WS_TEMP_SAMPLING_CAL_OUT_OF_RANGE, WS_ROLE_ADMIN);
    cmd.cal_offset_centi_c = -1001;
    s_expect_refused(&cmd, sizeof(cmd), WS_TEMP_SAMPLING_CAL_OUT_OF_RANGE, WS_ROLE_ADMIN);
    s_expect_refused(&cmd, 1u, WS_TEMP_SAMPLING_BAD_COMMAND, WS_ROLE_SYSTEM);
    s_locked = true; /* a run is active */
    cmd.cal_offset_centi_c = 0;
    s_expect_refused(&cmd, sizeof(cmd), WS_TEMP_SAMPLING_SETTINGS_LOCKED, WS_ROLE_ADMIN);
    TEST_ASSERT_EQUAL_INT32(-1000, ws_temp_sampling_cal_offset(&s_sys));
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_lifecycle_and_100ms_cadence);
    RUN_TEST(test_moving_average_filter_and_cal_offset);
    RUN_TEST(test_fault_classification_and_spi_path);
    RUN_TEST(test_scattered_spikes_never_become_valid);
    RUN_TEST(test_sample_carries_the_uncalibrated_temperature);
    RUN_TEST(test_inbound_queue_8x16_drop_oldest);
    RUN_TEST(test_every_calibration_command_is_answered);
    RUN_TEST(test_initialize_takes_a_config_and_refuses_what_it_cannot_apply);
    RUN_TEST(test_initialize_again_keeps_the_calibration_command_working);
    return UNITY_END();
}
