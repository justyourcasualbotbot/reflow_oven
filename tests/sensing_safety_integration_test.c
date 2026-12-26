/**
 * @file sensing_safety_integration_test.c
 * @brief End-to-end host integration test for Phase 2 sensing -> bus -> safety -> PI2 SSR.
 *
 * Exercises the complete wired pipeline:
 *   fake SPI2 -> max31855 -> temp_sampling -> ws-bus -> safety_monitor -> ws_board_ssr_set(PI2)
 */
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include <unity.h>

#include <app_cfg.h>
#include <board.h>
#include <board_pins.h>
#include <reflow_events.h>
#include <safety_monitor.h>
#include <temp_sampling.h>
#include <ws/bus/bus.h>
#include <ws/drivers/max31855/max31855.h>
#include <ws/hal/stm32f7/gpio.h>
#include <ws/hal/stm32f7/rcc.h>
#include <ws/hal/stm32f7/spi.h>
#include <ws/hal/stm32f7/timebase.h>
#include <ws/hal/stm32f7/uart.h>

static uint32_t s_pack_frame(int32_t tc_quarters, int32_t int_sixteenths, uint8_t fault_bits)
{
    const uint32_t u14 = ((uint32_t)tc_quarters) & 0x3FFFu;
    const uint32_t u12 = ((uint32_t)int_sixteenths) & 0x0FFFu;
    const uint32_t fault_summary = ((fault_bits & 0x07u) != 0u) ? (1u << 16) : 0u;
    return (u14 << 18) | fault_summary | (u12 << 4) | (uint32_t)(fault_bits & 0x07u);
}

static void s_queue_spi_frame(uint32_t frame)
{
    const uint8_t bytes[4] = {
        (uint8_t)(frame >> 24),
        (uint8_t)(frame >> 16),
        (uint8_t)(frame >> 8),
        (uint8_t)frame,
    };
    ws_spi_fake_queue_rx(WS_BOARD_MAX31855_SPI, bytes, sizeof(bytes));
}

static void s_force_ssr_off(void *ctx)
{
    (void)ctx;
    ws_board_ssr_set(false);
}

static ws_bus_t s_bus;
static ws_queue_t s_obs_queue;
WS_BUS_QUEUE_STORAGE(s_obs_storage, 16u, 32u);

static ws_max31855_t s_thermocouple;
static ws_temp_sampling_t s_temp;
static ws_safety_monitor_t s_safety;

static const ws_bus_cfg_t k_bus_cfg = {
    .max_subscribers = 4u,
    .now_us = ws_board_time_us,
};

void setUp(void)
{
    ws_rcc_fake_reset();
    ws_gpio_fake_reset();
    ws_timebase_fake_reset();
    ws_uart_fake_reset();
    ws_spi_fake_reset();

    TEST_ASSERT_TRUE(WS_OK(ws_board_init()));
    ws_max31855_cfg_t sensor_cfg = { .timeout_ms = WS_CFG_SPI_TIMEOUT_MS };
    TEST_ASSERT_TRUE(WS_OK(ws_board_thermocouple_spi_init(&sensor_cfg.spi)));
    TEST_ASSERT_TRUE(WS_OK(ws_max31855_init(&s_thermocouple, &sensor_cfg)));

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

    const ws_temp_sampling_cfg_t tcfg = {
        .bus = &s_bus,
        .now_us = ws_board_time_us,
        .reader = ws_temp_read_max31855,
        .reader_ctx = &s_thermocouple,
        .sample_period_ms = WS_CFG_TEMP_SAMPLE_PERIOD_MS,
        .filter_window = 1u,
        .cal_offset_centi_c = 0,
        .max_step_centi_c = 0,
    };
    const ws_safety_cfg_t scfg = {
        .bus = &s_bus,
        .now_us = ws_board_time_us,
        .force_output_off = s_force_ssr_off,
        .force_output_off_ctx = NULL,
        .max_temp_centi_c = WS_CFG_SAFETY_MAX_TEMP_CENTI_C,
        .max_runaway_slope_centi_c_per_min = WS_CFG_SAFETY_RUNAWAY_CENTI_C_PER_MIN,
        .runaway_window_ms = WS_CFG_SAFETY_RUNAWAY_WINDOW_MS,
        .sensor_stale_timeout_ms = WS_CFG_SAFETY_STALE_TIMEOUT_MS,
        .output_timeout_ms = WS_CFG_SAFETY_OUTPUT_TIMEOUT_MS,
    };
    s_temp = (ws_temp_sampling_t){ 0 };
    TEST_ASSERT_TRUE(WS_OK(ws_temp_sampling_setup(&s_temp, &tcfg)));
    s_safety = (ws_safety_monitor_t){ 0 };
    TEST_ASSERT_TRUE(WS_OK(ws_safety_monitor_setup(&s_safety, &scfg)));
    TEST_ASSERT_TRUE(WS_OK(s_temp.vtable->initialize(&s_temp, NULL, NULL, 0u)));
    TEST_ASSERT_TRUE(WS_OK(s_safety.vtable->initialize(&s_safety, NULL, NULL, 0u)));
    TEST_ASSERT_TRUE(WS_OK(s_temp.vtable->start(&s_temp)));
    TEST_ASSERT_TRUE(WS_OK(s_safety.vtable->start(&s_safety)));
}

void tearDown(void)
{
}

static void test_open_thermocouple_slams_ssr_off_and_recovers_after_valid_frame(void)
{
    /* Verify board SSR pin starts OFF after board + safety init. */
    ws_gpio_fake_pin_state_t ssr = { 0 };
    TEST_ASSERT_TRUE(ws_gpio_fake_get_pin_state(WS_BOARD_SSR_PORT, WS_BOARD_SSR_PIN, &ssr));
    TEST_ASSERT_TRUE(ssr.configured);
    TEST_ASSERT_FALSE(ssr.level);
    TEST_ASSERT_FALSE(ws_board_ssr_is_on());

    /* Feed valid 25.00 C SPI frame -> system healthy, SSR permitted ON. */
    s_queue_spi_frame(s_pack_frame(100, 400, 0u));
    TEST_ASSERT_TRUE(WS_OK(ws_temp_sampling_step(&s_temp, NULL)));
    TEST_ASSERT_TRUE(WS_OK(ws_safety_monitor_step(&s_safety)));
    TEST_ASSERT_TRUE(ws_safety_monitor_is_output_allowed(&s_safety));

    ws_board_ssr_set(true);
    TEST_ASSERT_TRUE(ws_board_ssr_is_on());
    TEST_ASSERT_TRUE(ws_gpio_fake_get_pin_state(WS_BOARD_SSR_PORT, WS_BOARD_SSR_PIN, &ssr));
    TEST_ASSERT_TRUE(ssr.level);

    /* Open the thermocouple (OC bit set in SPI frame) -> SSR pin slammed LOW immediately! */
    ws_timebase_fake_advance_us(UINT64_C(100000));
    s_queue_spi_frame(s_pack_frame(0, 400, WS_MAX31855_FLAG_OC));
    TEST_ASSERT_TRUE(WS_OK(ws_temp_sampling_step(&s_temp, NULL)));
    TEST_ASSERT_TRUE(WS_OK(ws_safety_monitor_step(&s_safety)));

    TEST_ASSERT_FALSE(ws_board_ssr_is_on());
    TEST_ASSERT_TRUE(ws_gpio_fake_get_pin_state(WS_BOARD_SSR_PORT, WS_BOARD_SSR_PIN, &ssr));
    TEST_ASSERT_FALSE(ssr.level);
    TEST_ASSERT_TRUE(ws_safety_monitor_is_fault_active(&s_safety, WS_FAULT_SENSOR_OPEN));

    /* Reconnect thermocouple (26.00 C SPI frame) + send ClearFault -> recovers cleanly. */
    ws_timebase_fake_advance_us(UINT64_C(100000));
    s_queue_spi_frame(s_pack_frame(104, 400, 0u));
    TEST_ASSERT_TRUE(WS_OK(ws_temp_sampling_step(&s_temp, NULL)));

    const ws_fault_cmd_t cmd = {
        .fault_code = (uint16_t)WS_FAULT_SENSOR_OPEN,
        .actor = { .role = (uint8_t)WS_ROLE_OPERATOR, .account_id = 1u },
    };
    const ws_msg_header_t chdr = {
        .type = WS_CMD_CLEAR_FAULT,
        .source = "integration_test",
        .timestamp_us = 0u,
        .correlation_id = ws_bus_next_correlation(&s_bus),
        .expects_response = true,
    };
    TEST_ASSERT_TRUE(WS_OK(ws_bus_publish(&s_bus, &chdr, &cmd, (uint16_t)sizeof(cmd))));
    TEST_ASSERT_TRUE(WS_OK(ws_safety_monitor_step(&s_safety)));

    TEST_ASSERT_FALSE(ws_safety_monitor_is_fault_active(&s_safety, WS_FAULT_SENSOR_OPEN));
    TEST_ASSERT_TRUE(ws_safety_monitor_is_output_allowed(&s_safety));
}

static void test_board_abort_button_and_status_leds(void)
{
    TEST_ASSERT_NOT_NULL(ws_board_name());
    TEST_ASSERT_FALSE(ws_board_abort_button_pressed());

    /* Inject active-high B1 press on board abort pin (PC13 on Nucleo, PI11 on DISCO). */
    ws_gpio_fake_inject_read(WS_BOARD_ABORT_PORT, WS_BOARD_ABORT_PIN, WS_BOARD_ABORT_ACTIVE_HIGH);
    TEST_ASSERT_TRUE(ws_board_abort_button_pressed());
    ws_gpio_fake_inject_read(WS_BOARD_ABORT_PORT, WS_BOARD_ABORT_PIN, !WS_BOARD_ABORT_ACTIVE_HIGH);
    TEST_ASSERT_FALSE(ws_board_abort_button_pressed());

    ws_board_led_set(WS_BOARD_LED_STATUS, true);
    ws_board_led_set(WS_BOARD_LED_LINK, true);
    ws_board_led_set(WS_BOARD_LED_FAULT, true);
#if WS_BOARD_HAS_LED1 && WS_BOARD_HAS_LED2 && WS_BOARD_HAS_LED3
    ws_gpio_fake_pin_state_t led = { 0 };
    TEST_ASSERT_TRUE(ws_gpio_fake_get_pin_state(WS_BOARD_LED1_PORT, WS_BOARD_LED1_PIN, &led));
    TEST_ASSERT_TRUE(led.level);
    TEST_ASSERT_TRUE(ws_gpio_fake_get_pin_state(WS_BOARD_LED2_PORT, WS_BOARD_LED2_PIN, &led));
    TEST_ASSERT_TRUE(led.level);
    TEST_ASSERT_TRUE(ws_gpio_fake_get_pin_state(WS_BOARD_LED3_PORT, WS_BOARD_LED3_PIN, &led));
    TEST_ASSERT_TRUE(led.level);
    ws_board_led_set(WS_BOARD_LED_FAULT, false);
    TEST_ASSERT_TRUE(ws_gpio_fake_get_pin_state(WS_BOARD_LED3_PORT, WS_BOARD_LED3_PIN, &led));
    TEST_ASSERT_FALSE(led.level);
#endif
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_open_thermocouple_slams_ssr_off_and_recovers_after_valid_frame);
    RUN_TEST(test_board_abort_button_and_status_leds);
    return UNITY_END();
}
