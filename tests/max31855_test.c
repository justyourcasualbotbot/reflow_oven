/**
 * @file max31855_test.c
 * @brief Unity host tests for the MAX31855 thermocouple driver (P2.S2.T1).
 *
 * Covers datasheet Table 2 conversion (positive, 0, fractional, negative TC and
 * internal CJC), fault-bit mapping (OC -> SENSOR_OPEN, SCG/SCV -> SENSOR_SHORT,
 * reserved/mismatch/stuck-bus/range -> SENSOR_NOISE), and SPI2 + PA8 CS wiring.
 */
#include <stdint.h>

#include <unity.h>

#include <board_pins.h>
#include <max31855.h>
#include <ws/hal/stm32f7/gpio.h>
#include <ws/hal/stm32f7/rcc.h>
#include <ws/hal/stm32f7/spi.h>
#include <ws/hal/stm32f7/timebase.h>

static uint32_t s_pack_frame(int32_t tc_quarters, int32_t int_sixteenths, uint8_t fault_bits)
{
    const uint32_t u14 = ((uint32_t)tc_quarters) & 0x3FFFu;
    const uint32_t u12 = ((uint32_t)int_sixteenths) & 0x0FFFu;
    const uint32_t fault_summary = ((fault_bits & 0x07u) != 0u) ? (1u << 16) : 0u;
    return (u14 << 18) | fault_summary | (u12 << 4) | (uint32_t)(fault_bits & 0x07u);
}

static void s_queue_frame(uint32_t frame)
{
    const uint8_t bytes[4] = {
        (uint8_t)(frame >> 24),
        (uint8_t)(frame >> 16),
        (uint8_t)(frame >> 8),
        (uint8_t)frame,
    };
    ws_spi_fake_queue_rx(WS_BOARD_MAX31855_SPI, bytes, sizeof(bytes));
}

void setUp(void)
{
    ws_rcc_fake_reset();
    ws_gpio_fake_reset();
    ws_timebase_fake_reset();
    ws_spi_fake_reset();

    const ws_rcc_cfg_t rcc_cfg = {
        .hse_hz = WS_BOARD_HSE_HZ,
        .hse_bypass = WS_BOARD_HSE_BYPASS,
        .sysclk_hz = 216000000u,
        .apb1_hz = 54000000u,
        .apb2_hz = 108000000u,
    };
    TEST_ASSERT_TRUE(WS_OK(ws_rcc_init(&rcc_cfg)));
}

void tearDown(void)
{
}

static void test_decode_positive_room_and_reflow_temps(void)
{
    ws_max31855_reading_t r = { 0 };

    /* 25.00 C TC (+100 * 0.25) and 24.50 C internal (+392 * 0.0625). */
    const uint32_t room = s_pack_frame(100, 392, 0u);
    TEST_ASSERT_TRUE(WS_OK(ws_max31855_decode_frame(room, &r)));
    TEST_ASSERT_EQUAL_INT32(2500, r.thermocouple_centi_c);
    TEST_ASSERT_EQUAL_INT32(2450, r.internal_centi_c);
    TEST_ASSERT_EQUAL_UINT8(0u, r.fault_bits);

    /* 245.75 C SAC305 peak (+983 * 0.25) and 30.0625 C CJC (+481 * 0.0625 -> 3006 centi-C). */
    const uint32_t peak = s_pack_frame(983, 481, 0u);
    TEST_ASSERT_TRUE(WS_OK(ws_max31855_decode_frame(peak, &r)));
    TEST_ASSERT_EQUAL_INT32(24575, r.thermocouple_centi_c);
    TEST_ASSERT_EQUAL_INT32(3006, r.internal_centi_c);
}

static void test_decode_zero_and_negative_temps(void)
{
    ws_max31855_reading_t r = { 0 };

    /* 0.00 C TC and 25.00 C CJC (frame is non-zero because CJC != 0). */
    const uint32_t zero_tc = s_pack_frame(0, 400, 0u);
    TEST_ASSERT_TRUE(WS_OK(ws_max31855_decode_frame(zero_tc, &r)));
    TEST_ASSERT_EQUAL_INT32(0, r.thermocouple_centi_c);
    TEST_ASSERT_EQUAL_INT32(2500, r.internal_centi_c);

    /* MAX31855 Datasheet Table 4 examples: -0.25 C (-1) and -250.00 C (-1000). */
    const uint32_t neg_quarter = s_pack_frame(-1, -16, 0u);
    TEST_ASSERT_TRUE(WS_OK(ws_max31855_decode_frame(neg_quarter, &r)));
    TEST_ASSERT_EQUAL_INT32(-25, r.thermocouple_centi_c);
    TEST_ASSERT_EQUAL_INT32(-100, r.internal_centi_c);

    const uint32_t neg_250 = s_pack_frame(-1000, -321, 0u); /* -20.0625 C -> -2006 centi-C */
    TEST_ASSERT_TRUE(WS_OK(ws_max31855_decode_frame(neg_250, &r)));
    TEST_ASSERT_EQUAL_INT32(-25000, r.thermocouple_centi_c);
    TEST_ASSERT_EQUAL_INT32(-2006, r.internal_centi_c);
}

static void test_decode_open_and_short_faults(void)
{
    ws_max31855_reading_t r = { 0 };

    /* OC (D0) -> WS_MAX31855_SENSOR_OPEN */
    const uint32_t open_f = s_pack_frame(0, 400, WS_MAX31855_FLAG_OC);
    ws_max31855_error_t err = ws_max31855_decode_frame(open_f, &r);
    TEST_ASSERT_TRUE(WS_FAILED(err));
    TEST_ASSERT_EQUAL_INT(WS_MAX31855_SENSOR_OPEN, err.code);
    TEST_ASSERT_EQUAL_UINT8(WS_MAX31855_FLAG_OC, r.fault_bits);
    TEST_ASSERT_EQUAL_INT32(2500, r.internal_centi_c);

    /* SCG (D1) -> WS_MAX31855_SENSOR_SHORT */
    const uint32_t scg_f = s_pack_frame(0, 400, WS_MAX31855_FLAG_SCG);
    err = ws_max31855_decode_frame(scg_f, &r);
    TEST_ASSERT_EQUAL_INT(WS_MAX31855_SENSOR_SHORT, err.code);

    /* SCV (D2) -> WS_MAX31855_SENSOR_SHORT */
    const uint32_t scv_f = s_pack_frame(0, 400, WS_MAX31855_FLAG_SCV);
    err = ws_max31855_decode_frame(scv_f, &r);
    TEST_ASSERT_EQUAL_INT(WS_MAX31855_SENSOR_SHORT, err.code);
}

static void test_decode_noise_and_corrupt_frames(void)
{
    ws_max31855_reading_t r = { 0 };

    /* Stuck low / stuck high SPI bus. */
    TEST_ASSERT_EQUAL_INT(WS_MAX31855_SENSOR_NOISE, ws_max31855_decode_frame(0x00000000u, &r).code);
    TEST_ASSERT_EQUAL_INT(WS_MAX31855_SENSOR_NOISE, ws_max31855_decode_frame(0xFFFFFFFFu, &r).code);

    /* Reserved bit D17 or D3 set. */
    const uint32_t valid = s_pack_frame(100, 400, 0u);
    TEST_ASSERT_EQUAL_INT(WS_MAX31855_SENSOR_NOISE,
                          ws_max31855_decode_frame(valid | (1u << 17), &r).code);
    TEST_ASSERT_EQUAL_INT(WS_MAX31855_SENSOR_NOISE,
                          ws_max31855_decode_frame(valid | (1u << 3), &r).code);

    /* D16 fault summary set with no D[2:0] bit set (and vice versa). */
    TEST_ASSERT_EQUAL_INT(WS_MAX31855_SENSOR_NOISE,
                          ws_max31855_decode_frame(valid | (1u << 16), &r).code);
    TEST_ASSERT_EQUAL_INT(WS_MAX31855_SENSOR_NOISE,
                          ws_max31855_decode_frame(valid | WS_MAX31855_FLAG_OC, &r).code);

    /* Physically impossible K-type value (> 1600.00 C). */
    const uint32_t impossible = s_pack_frame(7000, 400, 0u); /* 1750.00 C */
    TEST_ASSERT_EQUAL_INT(WS_MAX31855_SENSOR_NOISE, ws_max31855_decode_frame(impossible, &r).code);

    /* NULL output pointer rejected. */
    TEST_ASSERT_EQUAL_INT(WS_MAX31855_BAD_CONFIG, ws_max31855_decode_frame(valid, NULL).code);
}

static void test_hw_read_over_board_spi_and_cs_recovery(void)
{
    TEST_ASSERT_TRUE(WS_OK(ws_max31855_hw_init()));
    TEST_ASSERT_TRUE(ws_max31855_hw_is_ready());
    /* Both SPI1 (APB2 108 MHz / 32) and SPI2 (APB1 54 MHz / 16) derive 3.375 MHz <= 5 MHz. */
    TEST_ASSERT_EQUAL_UINT32(3375000u, ws_spi_fake_actual_hz(WS_BOARD_MAX31855_SPI));

    /* Board CS pin must idle HIGH after init. */
    ws_gpio_fake_pin_state_t cs = { 0 };
    TEST_ASSERT_TRUE(
        ws_gpio_fake_get_pin_state(WS_BOARD_MAX31855_CS_PORT, WS_BOARD_MAX31855_CS_PIN, &cs));
    TEST_ASSERT_TRUE(cs.configured);
    TEST_ASSERT_TRUE(cs.level);

    /* Script a 180.50 C frame over the board SPI peripheral. */
    s_queue_frame(s_pack_frame(722, 432, 0u));
    ws_max31855_reading_t r = { 0 };
    TEST_ASSERT_TRUE(WS_OK(ws_max31855_hw_read(NULL, &r)));
    TEST_ASSERT_EQUAL_INT32(18050, r.thermocouple_centi_c);
    TEST_ASSERT_EQUAL_INT32(2700, r.internal_centi_c);
    TEST_ASSERT_TRUE(
        ws_gpio_fake_get_pin_state(WS_BOARD_MAX31855_CS_PORT, WS_BOARD_MAX31855_CS_PIN, &cs));
    TEST_ASSERT_TRUE(cs.level);

    /* SPI timeout / bus error maps to WS_MAX31855_SPI_COMM and still deasserts CS HIGH. */
    ws_spi_fake_set_timeout(WS_BOARD_MAX31855_SPI, true);
    TEST_ASSERT_EQUAL_INT(WS_MAX31855_SPI_COMM, ws_max31855_hw_read(NULL, &r).code);
    TEST_ASSERT_TRUE(
        ws_gpio_fake_get_pin_state(WS_BOARD_MAX31855_CS_PORT, WS_BOARD_MAX31855_CS_PIN, &cs));
    TEST_ASSERT_TRUE(cs.level);
    ws_spi_fake_set_timeout(WS_BOARD_MAX31855_SPI, false);

    ws_spi_fake_set_bus_error(WS_BOARD_MAX31855_SPI, true);
    TEST_ASSERT_EQUAL_INT(WS_MAX31855_SPI_COMM, ws_max31855_hw_read(NULL, &r).code);
    ws_spi_fake_set_bus_error(WS_BOARD_MAX31855_SPI, false);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_decode_positive_room_and_reflow_temps);
    RUN_TEST(test_decode_zero_and_negative_temps);
    RUN_TEST(test_decode_open_and_short_faults);
    RUN_TEST(test_decode_noise_and_corrupt_frames);
    RUN_TEST(test_hw_read_over_board_spi_and_cs_recovery);
    return UNITY_END();
}
