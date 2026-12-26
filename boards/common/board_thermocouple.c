/**
 * @file board_thermocouple.c
 * @brief SPI connection to the MAX31855, taken from the active board's board_pins.h.
 *
 * Only the wiring lives here. The sensor itself is handled by the shared driver in
 * ws-drivers-embedded-c, which knows nothing about this board or MCU.
 */
#include <app_cfg.h>
#include <board.h>
#include <board_pins.h>

#include <ws/hal/stm32f7/io_spi.h>
#include <ws/hal/stm32f7/spi.h>

static ws_spi_t s_bus;
static ws_spi_io_t s_chip;

ws_board_error_t ws_board_thermocouple_spi_init(ws_io_spi_device_t *out)
{
    const ws_spi_cfg_t cfg = {
        .instance = WS_BOARD_MAX31855_SPI,
        .max_hz = WS_CFG_MAX31855_MAX_HZ,
        .mode = WS_SPI_MODE_0,
        .sck_pin = { .port = WS_BOARD_MAX31855_SCK_PORT, .pin = WS_BOARD_MAX31855_SCK_PIN },
        .miso_pin = { .port = WS_BOARD_MAX31855_MISO_PORT, .pin = WS_BOARD_MAX31855_MISO_PIN },
        .mosi_pin = { .port = WS_BOARD_MAX31855_MOSI_PORT, .pin = WS_BOARD_MAX31855_MOSI_PIN },
        .use_miso = true,
        .use_mosi = false, /* the chip is read-only */
        .af = WS_BOARD_MAX31855_SPI_AF,
    };
    const ws_gpio_t cs = { .port = WS_BOARD_MAX31855_CS_PORT, .pin = WS_BOARD_MAX31855_CS_PIN };
    if (out == NULL || WS_FAILED(ws_spi_init(&s_bus, &cfg)) ||
        WS_FAILED(ws_spi_io_init(&s_chip, &s_bus, cs, out))) {
        return WS_ERR(ws_board_error_t, WS_BOARD_THERMOCOUPLE_SPI_FAILED, WS_SEVERITY_FATAL,
                      "MAX31855 " WS_BOARD_MAX31855_SPI_NAME " / " WS_BOARD_MAX31855_CS_NAME
                      " init failed",
                      "ws_board.thermocouple_spi_init");
    }
    return WS_ERR_OK(ws_board_error_t);
}
