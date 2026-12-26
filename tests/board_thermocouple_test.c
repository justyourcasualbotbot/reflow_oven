/**
 * @file board_thermocouple_test.c
 * @brief The shared MAX31855 driver on this board's real pins and SPI settings.
 *
 * The driver's own behavior is tested in ws-drivers-embedded-c. This covers what is ours:
 * the wiring, and that a bus failure reaches the application and releases chip select.
 */
#include <stdbool.h>
#include <stdint.h>

#include <unity.h>

#include <board.h>
#include <board_pins.h>
#include <ws/drivers/max31855/max31855.h>
#include <ws/hal/stm32f7/gpio.h>
#include <ws/hal/stm32f7/rcc.h>
#include <ws/hal/stm32f7/spi.h>
#include <ws/hal/stm32f7/timebase.h>

static ws_max31855_t s_sensor;
static uint32_t s_reads_with_cs_low;

static bool s_cs_is_high(void)
{
    ws_gpio_fake_pin_state_t cs = { 0 };
    TEST_ASSERT_TRUE(
        ws_gpio_fake_get_pin_state(WS_BOARD_MAX31855_CS_PORT, WS_BOARD_MAX31855_CS_PIN, &cs));
    TEST_ASSERT_TRUE(cs.configured);
    return cs.level;
}

static void s_check_spi_pin(ws_gpio_port_t port, uint8_t pin)
{
    ws_gpio_fake_pin_state_t st = { 0 };
    TEST_ASSERT_TRUE(ws_gpio_fake_get_pin_state(port, pin, &st));
    TEST_ASSERT_TRUE(st.configured);
    TEST_ASSERT_EQUAL_INT(WS_GPIO_MODE_ALTERNATE, st.mode);
    TEST_ASSERT_EQUAL_UINT8(WS_BOARD_MAX31855_SPI_AF, st.af);
}

static void s_on_transfer(void *ctx, uint32_t timeout_ms)
{
    (void)ctx;
    (void)timeout_ms;
    s_reads_with_cs_low += s_cs_is_high() ? 0u : 1u;
}

void setUp(void)
{
    ws_rcc_fake_reset();
    ws_gpio_fake_reset();
    ws_timebase_fake_reset();
    ws_spi_fake_reset();
    s_reads_with_cs_low = 0u;
    TEST_ASSERT_TRUE(WS_OK(ws_board_init()));

    ws_max31855_cfg_t cfg = { .timeout_ms = 10u };
    TEST_ASSERT_TRUE(WS_OK(ws_board_thermocouple_spi_init(&cfg.spi)));
    TEST_ASSERT_TRUE(WS_OK(ws_max31855_init(&s_sensor, &cfg)));
    ws_spi_fake_set_on_transfer(WS_BOARD_MAX31855_SPI, s_on_transfer, NULL);
}

void tearDown(void)
{
}

static void test_only_the_wired_pins_are_claimed(void)
{
    s_check_spi_pin(WS_BOARD_MAX31855_SCK_PORT, WS_BOARD_MAX31855_SCK_PIN);
    s_check_spi_pin(WS_BOARD_MAX31855_MISO_PORT, WS_BOARD_MAX31855_MISO_PIN);
    TEST_ASSERT_EQUAL_INT(WS_SPI_MODE_0, ws_spi_fake_mode(WS_BOARD_MAX31855_SPI));

    /* The chip has no data input. On the NUCLEO this pin also belongs to Ethernet. */
    ws_gpio_fake_pin_state_t mosi = { 0 };
    TEST_ASSERT_TRUE(
        ws_gpio_fake_get_pin_state(WS_BOARD_MAX31855_MOSI_PORT, WS_BOARD_MAX31855_MOSI_PIN, &mosi));
    TEST_ASSERT_FALSE(mosi.configured);
}

static void test_reads_over_the_board_pins(void)
{
    /* Both boards derive 3.375 MHz: SPI1 from 108 MHz / 32, SPI2 from 54 MHz / 16. */
    TEST_ASSERT_EQUAL_UINT32(3375000u, ws_spi_fake_actual_hz(WS_BOARD_MAX31855_SPI));
    TEST_ASSERT_TRUE(s_cs_is_high());

    const uint8_t frame[4] = { 0x0Bu, 0x48u, 0x1Bu, 0x00u }; /* 180.50 C, cold junction 27.00 C */
    ws_spi_fake_queue_rx(WS_BOARD_MAX31855_SPI, frame, sizeof(frame));
    ws_max31855_reading_t r;
    TEST_ASSERT_TRUE(WS_OK(ws_max31855_read(&s_sensor, &r)));
    TEST_ASSERT_EQUAL_INT32(18050, r.thermocouple_centi_c);
    TEST_ASSERT_EQUAL_INT32(2700, r.internal_centi_c);
    TEST_ASSERT_EQUAL_UINT32(1u, s_reads_with_cs_low);
    TEST_ASSERT_TRUE(s_cs_is_high());
}

static void test_bus_failures_release_chip_select(void)
{
    ws_max31855_reading_t r;
    ws_spi_fake_set_timeout(WS_BOARD_MAX31855_SPI, true);
    TEST_ASSERT_EQUAL_INT(WS_MAX31855_SPI_COMM, ws_max31855_read(&s_sensor, &r).code);
    TEST_ASSERT_TRUE(s_cs_is_high());
    ws_spi_fake_set_timeout(WS_BOARD_MAX31855_SPI, false);

    ws_spi_fake_set_bus_error(WS_BOARD_MAX31855_SPI, true);
    TEST_ASSERT_EQUAL_INT(WS_MAX31855_SPI_COMM, ws_max31855_read(&s_sensor, &r).code);
    TEST_ASSERT_TRUE(s_cs_is_high());
}

static void test_missing_output_is_rejected(void)
{
    TEST_ASSERT_EQUAL_INT(WS_BOARD_THERMOCOUPLE_SPI_FAILED,
                          ws_board_thermocouple_spi_init(NULL).code);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_only_the_wired_pins_are_claimed);
    RUN_TEST(test_reads_over_the_board_pins);
    RUN_TEST(test_bus_failures_release_chip_select);
    RUN_TEST(test_missing_output_is_rejected);
    return UNITY_END();
}
