/**
 * @file max31855.c
 * @brief MAX31855 K-type thermocouple driver implementation (P2.S2.T1 / P2.S4.T2).
 *
 * Compiled inside `reflow_drivers` with PRIVATE access to ws-hal-stm32f7 and
 * the active board's `board_pins.h`:
 *   - NUCLEO-F767ZI:   SPI1 (PA5 SCK, PA6 MISO, AF5, 108 MHz/32 = 3.375 MHz) + PD14 CS
 *   - STM32F746G-DISCO: SPI2 (PI1 SCK, PB14 MISO, AF5, 54 MHz/16 = 3.375 MHz) + PA8 CS
 *   - Clock: <= 5 MHz, Mode 0, read-only (MOSI unused).
 */
#include <stddef.h>

#include <app_cfg.h>
#include <board_pins.h>
#include <max31855.h>
#include <ws/hal/stm32f7/gpio.h>
#include <ws/hal/stm32f7/spi.h>

/* MAX31855 K-type valid thermocouple range: -270.00 C .. +1600.00 C. */
#define WS_MAX31855_TC_MIN_CENTI_C (-27000)
#define WS_MAX31855_TC_MAX_CENTI_C (160000)
#define WS_MAX31855_BIT_RESERVED_17 (1u << 17)
#define WS_MAX31855_BIT_FAULT (1u << 16)
#define WS_MAX31855_BIT_RESERVED_3 (1u << 3)

static ws_spi_t s_spi;
static ws_gpio_t s_cs_pin = {
    .port = WS_BOARD_MAX31855_CS_PORT,
    .pin = WS_BOARD_MAX31855_CS_PIN,
};
static bool s_hw_ready = false;

static int32_t s_sign_extend_14(uint32_t u14)
{
    if ((u14 & 0x2000u) != 0u) {
        return (int32_t)(u14 | 0xFFFFC000u);
    }
    return (int32_t)u14;
}

static int32_t s_sign_extend_12(uint32_t u12)
{
    if ((u12 & 0x0800u) != 0u) {
        return (int32_t)(u12 | 0xFFFFF000u);
    }
    return (int32_t)u12;
}

ws_max31855_error_t ws_max31855_decode_frame(uint32_t raw_frame, ws_max31855_reading_t *out)
{
    if (out == NULL) {
        return WS_ERR(ws_max31855_error_t, WS_MAX31855_BAD_CONFIG, WS_SEVERITY_RECOVERABLE,
                      "NULL reading output pointer", "max31855.decode");
    }

    *out = (ws_max31855_reading_t){
        .thermocouple_centi_c = 0,
        .internal_centi_c = 0,
        .raw_frame = raw_frame,
        .fault_bits = (uint8_t)(raw_frame & 0x07u),
    };

    /* Detect stuck-low / stuck-high SPI bus or floating MISO line. */
    if (raw_frame == 0x00000000u || raw_frame == 0xFFFFFFFFu) {
        return WS_ERR(ws_max31855_error_t, WS_MAX31855_SENSOR_NOISE, WS_SEVERITY_DEGRADED,
                      "MAX31855 bus stuck (all-0 or all-1 frame)", "max31855.decode");
    }

    /* Reserved bits D17 and D3 must always read 0 per MAX31855 Table 2. */
    if ((raw_frame & (WS_MAX31855_BIT_RESERVED_17 | WS_MAX31855_BIT_RESERVED_3)) != 0u) {
        return WS_ERR(ws_max31855_error_t, WS_MAX31855_SENSOR_NOISE, WS_SEVERITY_DEGRADED,
                      "MAX31855 reserved bit non-zero (EMI or framing noise)", "max31855.decode");
    }

    /* Decode internal cold-junction temperature D[15:4] (0.0625 C/LSB -> centi-C rounded). */
    const int32_t raw_int12 = s_sign_extend_12((raw_frame >> 4) & 0x0FFFu);
    const int32_t int_num = raw_int12 * 25;
    out->internal_centi_c = (int_num >= 0) ? ((int_num + 2) / 4) : ((int_num - 2) / 4);

    /* Decode thermocouple temperature D[31:18] (0.25 C/LSB -> exact centi-C). */
    const int32_t raw_tc14 = s_sign_extend_14((raw_frame >> 18) & 0x3FFFu);
    out->thermocouple_centi_c = raw_tc14 * 25;

    const bool fault_bit = (raw_frame & WS_MAX31855_BIT_FAULT) != 0u;
    const bool scv = (out->fault_bits & WS_MAX31855_FLAG_SCV) != 0u;
    const bool scg = (out->fault_bits & WS_MAX31855_FLAG_SCG) != 0u;
    const bool oc = (out->fault_bits & WS_MAX31855_FLAG_OC) != 0u;
    const bool any_flag = scv || scg || oc;

    /* D16 must equal (SCV | SCG | OC); any mismatch indicates corrupted bits. */
    if (fault_bit != any_flag) {
        return WS_ERR(ws_max31855_error_t, WS_MAX31855_SENSOR_NOISE, WS_SEVERITY_DEGRADED,
                      "MAX31855 fault-summary bit inconsistent with D[2:0]", "max31855.decode");
    }

    if (scv || scg) {
        return WS_ERR(ws_max31855_error_t, WS_MAX31855_SENSOR_SHORT, WS_SEVERITY_DEGRADED,
                      scv ? "thermocouple shorted to VCC (SCV)"
                          : "thermocouple shorted to GND (SCG)",
                      "max31855.decode");
    }

    if (oc) {
        return WS_ERR(ws_max31855_error_t, WS_MAX31855_SENSOR_OPEN, WS_SEVERITY_DEGRADED,
                      "thermocouple open circuit (OC)", "max31855.decode");
    }

    if (out->thermocouple_centi_c < WS_MAX31855_TC_MIN_CENTI_C ||
        out->thermocouple_centi_c > WS_MAX31855_TC_MAX_CENTI_C) {
        return WS_ERR(ws_max31855_error_t, WS_MAX31855_SENSOR_NOISE, WS_SEVERITY_DEGRADED,
                      "MAX31855 reading outside physical K-type range", "max31855.decode");
    }

    return WS_ERR_OK(ws_max31855_error_t);
}

ws_max31855_error_t ws_max31855_hw_init(void)
{
    s_hw_ready = false;

    const ws_gpio_cfg_t cs_cfg = {
        .mode = WS_GPIO_MODE_OUTPUT_PP,
        .pull = WS_GPIO_PULL_NONE, /* External 10k pull-up R3 on breadboard */
        .speed = WS_GPIO_SPEED_HIGH,
        .af = 0u,
    };
    if (WS_FAILED(ws_gpio_init(&s_cs_pin, &cs_cfg)) || WS_FAILED(ws_gpio_write(&s_cs_pin, true))) {
        return WS_ERR(ws_max31855_error_t, WS_MAX31855_BAD_CONFIG, WS_SEVERITY_FATAL,
                      "MAX31855 " WS_BOARD_MAX31855_CS_NAME " CS init failed", "max31855.hw_init");
    }

    const ws_spi_cfg_t spi_cfg = {
        .instance = WS_BOARD_MAX31855_SPI,
        .max_hz = WS_CFG_MAX31855_MAX_HZ,
        .mode = WS_SPI_MODE_0,
        .sck_pin = { .port = WS_BOARD_MAX31855_SCK_PORT, .pin = WS_BOARD_MAX31855_SCK_PIN },
        .miso_pin = { .port = WS_BOARD_MAX31855_MISO_PORT, .pin = WS_BOARD_MAX31855_MISO_PIN },
        .mosi_pin = { .port = WS_BOARD_MAX31855_MOSI_PORT, .pin = WS_BOARD_MAX31855_MOSI_PIN },
        .use_miso = true,
        .use_mosi = false,
        .af = WS_BOARD_MAX31855_SPI_AF,
    };
    if (WS_FAILED(ws_spi_init(&s_spi, &spi_cfg))) {
        return WS_ERR(ws_max31855_error_t, WS_MAX31855_BAD_CONFIG, WS_SEVERITY_FATAL,
                      "MAX31855 " WS_BOARD_MAX31855_SPI_NAME " init failed", "max31855.hw_init");
    }

    s_hw_ready = true;
    return WS_ERR_OK(ws_max31855_error_t);
}

ws_max31855_error_t ws_max31855_hw_read(void *ctx, ws_max31855_reading_t *out)
{
    (void)ctx;
    if (!s_hw_ready) {
        return WS_ERR(ws_max31855_error_t, WS_MAX31855_BAD_CONFIG, WS_SEVERITY_RECOVERABLE,
                      "MAX31855 hardware not initialized", "max31855.hw_read");
    }
    if (out == NULL) {
        return WS_ERR(ws_max31855_error_t, WS_MAX31855_BAD_CONFIG, WS_SEVERITY_RECOVERABLE,
                      "NULL reading output pointer", "max31855.hw_read");
    }

    if (WS_FAILED(ws_gpio_write(&s_cs_pin, false))) {
        return WS_ERR(ws_max31855_error_t, WS_MAX31855_SPI_COMM, WS_SEVERITY_DEGRADED,
                      "MAX31855 CS assert failed", "max31855.hw_read");
    }

    uint8_t raw_bytes[4] = { 0u, 0u, 0u, 0u };
    const ws_spi_error_t serr =
        ws_spi_read(&s_spi, raw_bytes, sizeof(raw_bytes), WS_CFG_SPI_TIMEOUT_MS);

    /* Always deassert CS HIGH regardless of SPI outcome. */
    (void)ws_gpio_write(&s_cs_pin, true);

    if (WS_FAILED(serr)) {
        return WS_ERR(ws_max31855_error_t, WS_MAX31855_SPI_COMM, WS_SEVERITY_DEGRADED,
                      "MAX31855 " WS_BOARD_MAX31855_SPI_NAME " read failed", "max31855.hw_read");
    }

    const uint32_t frame = ((uint32_t)raw_bytes[0] << 24) | ((uint32_t)raw_bytes[1] << 16) |
                           ((uint32_t)raw_bytes[2] << 8) | (uint32_t)raw_bytes[3];
    return ws_max31855_decode_frame(frame, out);
}

bool ws_max31855_hw_is_ready(void)
{
    return s_hw_ready;
}
