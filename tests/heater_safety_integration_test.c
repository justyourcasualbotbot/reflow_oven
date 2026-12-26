/**
 * @file heater_safety_integration_test.c
 * @brief Real board layer + heater driver + safety_monitor, wired as app_api.c wires them.
 *
 * Each driver passed its own tests while the combination could re-energize the SSR 20 ms after a
 * trip, so these tests always judge the physical pin.
 */
#include <stdbool.h>
#include <stdint.h>

#include <unity.h>

#include <app_cfg.h>
#include <board.h>
#include <board_pins.h>
#include <heater_output.h>
#include <reflow_events.h>
#include <safety_monitor.h>
#include <ws/bus/bus.h>
#include <ws/hal/stm32f7/gpio.h>
#include <ws/hal/stm32f7/iwdg.h>
#include <ws/hal/stm32f7/rcc.h>
#include <ws/hal/stm32f7/system.h>
#include <ws/hal/stm32f7/timebase.h>
#include <ws/hal/stm32f7/timer.h>
#include <ws/hal/stm32f7/uart.h>

static ws_bus_t s_bus;
static ws_safety_monitor_t s_safety;
static ws_heater_output_t s_heater;

static const ws_bus_cfg_t k_bus_cfg = {
    .max_subscribers = 4u,
    .now_us = ws_board_time_us,
    .lock = ws_board_irq_save,
    .unlock = ws_board_irq_restore,
};

static bool s_pin_is_high(void)
{
    ws_gpio_fake_pin_state_t pin = { 0 };
    TEST_ASSERT_TRUE(ws_gpio_fake_get_pin_state(WS_BOARD_SSR_PORT, WS_BOARD_SSR_PIN, &pin));
    TEST_ASSERT_TRUE(pin.configured);
    return pin.level;
}

static void s_write_ssr(void *ctx, bool on)
{
    (void)ctx;
    ws_board_ssr_set(on);
}

static void s_tick(void *ctx)
{
    ws_heater_output_tick((ws_heater_output_t *)ctx);
}

static void s_kill_heater(void *ctx)
{
    (void)ctx;
    ws_heater_output_force_off(&s_heater);
    ws_board_ssr_set(false);
}

static void s_release_heater(void *ctx)
{
    (void)ctx;
    ws_heater_output_release(&s_heater);
}

static void s_publish(const char *type, const void *payload, uint16_t len)
{
    const ws_msg_header_t hdr = { .type = type, .source = "test" };
    TEST_ASSERT_TRUE(WS_OK(ws_bus_publish(&s_bus, &hdr, payload, len)));
}

static void s_sample(ws_temp_centi_c_t temp, ws_temp_sample_validity_t validity)
{
    const ws_temp_sample_msg_t msg = {
        .temp_centi_c = temp,
        .raw_temp_centi_c = temp,
        .sample_time_ms = (ws_time_ms_t)(ws_board_time_us() / UINT64_C(1000)),
        .validity = (uint8_t)validity,
    };
    s_publish(WS_EVT_TEMPERATURE_SAMPLED, &msg, (uint16_t)sizeof(msg));
}

static void s_advance_ms(uint32_t ms)
{
    ws_timebase_fake_advance_us((uint64_t)ms * UINT64_C(1000));
    ws_timer_fake_advance_us((uint64_t)ms * UINT64_C(1000));
}

static void s_start_heating(void)
{
    s_sample(2500, WS_TEMP_VALID);
    TEST_ASSERT_TRUE(WS_OK(ws_safety_monitor_step(&s_safety)));
    TEST_ASSERT_TRUE(WS_OK(ws_heater_output_enable(&s_heater, true)));
    TEST_ASSERT_TRUE(WS_OK(ws_heater_output_set_duty(&s_heater, 1000u)));
    /* After an earlier ON period the minimum off time must run out first. */
    s_advance_ms(WS_CFG_HEATER_MIN_OFF_MS + WS_CFG_HEATER_TICK_MS);
    TEST_ASSERT_TRUE(s_pin_is_high());
    TEST_ASSERT_TRUE(ws_board_ssr_is_on());
}

void setUp(void)
{
    ws_rcc_fake_reset();
    ws_gpio_fake_reset();
    ws_timebase_fake_reset();
    ws_timer_fake_reset();
    ws_uart_fake_reset();
    ws_iwdg_fake_reset();
    ws_system_fake_reset();
    TEST_ASSERT_TRUE(WS_OK(ws_board_init()));

    ws_heater_output_cfg_t hcfg = ws_heater_output_default_cfg();
    hcfg.write_ssr = s_write_ssr;
    hcfg.tick_start = ws_board_heater_tick_start;
    hcfg.tick_stop = ws_board_heater_tick_stop;
    hcfg.lock = ws_board_irq_save;
    hcfg.unlock = ws_board_irq_restore;
    s_heater = (ws_heater_output_t){ 0 };
    TEST_ASSERT_TRUE(WS_OK(ws_heater_output_init(&s_heater, &hcfg)));
    TEST_ASSERT_TRUE(WS_OK(ws_board_heater_tick_init(WS_CFG_HEATER_TICK_MS, s_tick, &s_heater)));

    const ws_safety_cfg_t scfg = {
        .bus = &s_bus,
        .now_us = ws_board_time_us,
        .force_output_off = s_kill_heater,
        .release_output = s_release_heater,
        .max_temp_centi_c = WS_CFG_SAFETY_MAX_TEMP_CENTI_C,
        .max_runaway_slope_centi_c_per_min = WS_CFG_SAFETY_RUNAWAY_CENTI_C_PER_MIN,
        .runaway_window_ms = WS_CFG_SAFETY_RUNAWAY_WINDOW_MS,
        .sensor_stale_timeout_ms = WS_CFG_SAFETY_STALE_TIMEOUT_MS,
        .output_timeout_ms = WS_CFG_SAFETY_OUTPUT_TIMEOUT_MS,
    };
    TEST_ASSERT_TRUE(WS_OK(ws_bus_init(&s_bus, &k_bus_cfg)));
    s_safety = (ws_safety_monitor_t){ 0 };
    TEST_ASSERT_TRUE(WS_OK(ws_safety_monitor_setup(&s_safety, &scfg)));
    TEST_ASSERT_TRUE(WS_OK(s_safety.vtable->initialize(&s_safety, NULL, NULL, 0u)));
    TEST_ASSERT_TRUE(WS_OK(s_safety.vtable->start(&s_safety)));
}

void tearDown(void)
{
    TEST_ASSERT_FALSE(ws_system_fake_irq_masked()); /* every critical section was closed */
}

static void test_output_refused_until_first_valid_sample(void)
{
    TEST_ASSERT_TRUE(WS_OK(ws_safety_monitor_step(&s_safety)));
    TEST_ASSERT_FALSE(ws_safety_monitor_is_output_allowed(&s_safety));
    TEST_ASSERT_EQUAL_INT(WS_HEATER_OUT_INHIBITED, ws_heater_output_enable(&s_heater, true).code);
    s_start_heating();
}

/* The audit's headline bug: the tick interrupt used to turn the pin back on after a trip. */
static void test_trip_keeps_the_pin_low_until_cleared(void)
{
    s_start_heating();
    s_sample(0, WS_TEMP_FAULT_OPEN);
    TEST_ASSERT_TRUE(WS_OK(ws_safety_monitor_step(&s_safety)));
    TEST_ASSERT_FALSE(s_pin_is_high());

    for (uint32_t t = 0u; t < 300u; ++t) {
        /* A control loop that ignores the fault keeps commanding full power. */
        (void)ws_heater_output_enable(&s_heater, true);
        (void)ws_heater_output_set_duty(&s_heater, 1000u);
        s_advance_ms(WS_CFG_HEATER_TICK_MS);
        TEST_ASSERT_FALSE(s_pin_is_high());
        TEST_ASSERT_FALSE(ws_board_ssr_is_on());
    }

    /* A valid sample and ClearFault release the driver, but nothing heats by itself. */
    s_sample(2500, WS_TEMP_VALID);
    const ws_fault_cmd_t clear = { .fault_code = (uint16_t)WS_FAULT_NONE };
    s_publish(WS_CMD_CLEAR_FAULT, &clear, (uint16_t)sizeof(clear));
    TEST_ASSERT_TRUE(WS_OK(ws_safety_monitor_step(&s_safety)));
    TEST_ASSERT_TRUE(ws_safety_monitor_is_output_allowed(&s_safety));
    s_advance_ms(3000u);
    TEST_ASSERT_FALSE(s_pin_is_high());

    s_start_heating();
}

/* The tick interrupt keeps running while the control task is frozen. */
static void test_frozen_control_task_loses_the_heater(void)
{
    s_start_heating();
    s_advance_ms(WS_CFG_HEATER_COMMAND_TIMEOUT_MS + WS_CFG_HEATER_TICK_MS);
    TEST_ASSERT_FALSE(s_pin_is_high());
}

static void test_watchdog_expires_unless_fed(void)
{
    ws_iwdg_fake_state_t wd = { 0 };
    TEST_ASSERT_TRUE(WS_OK(ws_board_watchdog_start(WS_CFG_WATCHDOG_TIMEOUT_MS)));
    ws_iwdg_fake_advance_ms(WS_CFG_WATCHDOG_TIMEOUT_MS - 1u);
    ws_board_watchdog_feed();
    ws_iwdg_fake_advance_ms(WS_CFG_WATCHDOG_TIMEOUT_MS - 1u);
    ws_iwdg_fake_get_state(&wd);
    TEST_ASSERT_FALSE(wd.expired);
    ws_iwdg_fake_advance_ms(1u);
    ws_iwdg_fake_get_state(&wd);
    TEST_ASSERT_TRUE(wd.expired);
}

static void test_reset_cause_is_reported(void)
{
    ws_rcc_fake_set_reset_cause(WS_RESET_CAUSE_IWDG);
    TEST_ASSERT_TRUE(WS_OK(ws_board_init()));
    TEST_ASSERT_EQUAL_STRING("WATCHDOG (firmware hung)", ws_board_reset_cause());
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_output_refused_until_first_valid_sample);
    RUN_TEST(test_trip_keeps_the_pin_low_until_cleared);
    RUN_TEST(test_frozen_control_task_loses_the_heater);
    RUN_TEST(test_watchdog_expires_unless_fed);
    RUN_TEST(test_reset_cause_is_reported);
    return UNITY_END();
}
