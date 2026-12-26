/**
 * @file app_wiring_test.c
 * @brief Drives the real application (app_api.c) and checks its safety wiring from outside.
 *
 * The other suites build their own instances, so only this one notices when the application
 * itself forgets the watchdog, the bus lock, or the heater hold.
 */
#include <stdbool.h>
#include <stdint.h>

#include <unity.h>

#include <app_cfg.h>
#include <board.h>
#include <board_pins.h>
#include <user_api.h>
#include <ws/hal/stm32f7/gpio.h>
#include <ws/hal/stm32f7/iwdg.h>
#include <ws/hal/stm32f7/rcc.h>
#include <ws/hal/stm32f7/spi.h>
#include <ws/hal/stm32f7/system.h>
#include <ws/hal/stm32f7/timebase.h>
#include <ws/hal/stm32f7/timer.h>
#include <ws/hal/stm32f7/uart.h>

static bool s_saw_read;
static uint64_t s_first_read_us;

static void s_on_spi_transfer(void *ctx, uint32_t timeout_ms)
{
    (void)ctx;
    (void)timeout_ms;
    if (!s_saw_read) {
        s_saw_read = true;
        s_first_read_us = ws_board_time_us();
    }
}

void setUp(void)
{
    s_saw_read = false;
    s_first_read_us = 0u;
    ws_rcc_fake_reset();
    ws_gpio_fake_reset();
    ws_timebase_fake_reset();
    ws_timer_fake_reset();
    ws_uart_fake_reset();
    ws_spi_fake_reset();
    ws_spi_fake_set_on_transfer(WS_BOARD_MAX31855_SPI, s_on_spi_transfer, NULL);
    ws_iwdg_fake_reset();
    ws_system_fake_reset();
    TEST_ASSERT_TRUE(WS_OK(ws_app_start("config/firmware/app_cfg.h")));
}

void tearDown(void)
{
    if (ws_app_status().running) {
        (void)ws_app_stop();
    }
    TEST_ASSERT_FALSE(ws_board_ssr_is_on());
    TEST_ASSERT_FALSE(ws_system_fake_irq_masked());
}

static void test_app_starts_and_feeds_the_watchdog(void)
{
    ws_iwdg_fake_state_t wd = { 0 };
    ws_iwdg_fake_get_state(&wd);
    TEST_ASSERT_TRUE(wd.running);
    TEST_ASSERT_EQUAL_UINT32(WS_CFG_WATCHDOG_TIMEOUT_MS, wd.timeout_ms);
    TEST_ASSERT_EQUAL_UINT32(0u, wd.feed_count);

    ws_app_step();
    ws_iwdg_fake_get_state(&wd);
    TEST_ASSERT_EQUAL_UINT32(1u, wd.feed_count);
}

static void test_stopped_app_no_longer_feeds_the_watchdog(void)
{
    TEST_ASSERT_TRUE(WS_OK(ws_app_stop()));
    ws_app_step();
    ws_iwdg_fake_state_t wd = { 0 };
    ws_iwdg_fake_get_state(&wd);
    TEST_ASSERT_EQUAL_UINT32(0u, wd.feed_count);
}

static void test_heater_tick_is_ready_but_stopped(void)
{
    ws_timer_fake_state_t tick = { 0 };
    TEST_ASSERT_TRUE(ws_timer_fake_get_state(WS_TIMER_6, &tick));
    TEST_ASSERT_TRUE(tick.configured);
    TEST_ASSERT_FALSE(tick.running);
    TEST_ASSERT_EQUAL_UINT32(WS_CFG_HEATER_TICK_MS * 1000u, tick.period_us);
}

static void test_bus_runs_under_the_interrupt_lock(void)
{
    const uint32_t before = ws_system_fake_irq_save_count();
    ws_app_step();
    const uint32_t saves = ws_system_fake_irq_save_count() - before;
    /* The heater driver alone takes the lock 4 times in this step; publishing and draining the
     * bus brings it to 10. Six or fewer means the bus is running without its lock. */
    TEST_ASSERT_GREATER_THAN_UINT32(6u, saves);
}

static void test_first_reading_waits_for_the_sensor_to_power_up(void)
{
    ws_app_step();
    TEST_ASSERT_TRUE(s_saw_read);
    TEST_ASSERT_GREATER_OR_EQUAL_UINT64(WS_CFG_MAX31855_POWER_UP_MS * UINT64_C(1000),
                                        s_first_read_us);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_app_starts_and_feeds_the_watchdog);
    RUN_TEST(test_stopped_app_no_longer_feeds_the_watchdog);
    RUN_TEST(test_heater_tick_is_ready_but_stopped);
    RUN_TEST(test_bus_runs_under_the_interrupt_lock);
    RUN_TEST(test_first_reading_waits_for_the_sensor_to_power_up);
    return UNITY_END();
}
