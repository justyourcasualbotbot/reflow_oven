/**
 * @file max31855.h
 * @brief MAX31855 K-type thermocouple-to-digital converter driver (P2.S2.T1).
 *
 * Behavioral interface: physically HAL-free so systems (temp_sampling,
 * reflow_core) never pull in <ws/hal/...>. HAL SPI2 + CS GPIO access stays
 * PRIVATE to src/drivers/max31855/max31855.c inside the `reflow_drivers` target.
 *
 * Frame layout verified against MAX31855 datasheet (19-5793 Rev 4, Table 2):
 *   - D[31:18]: 14-bit signed thermocouple temperature, 0.25 C / LSB
 *   - D17:      reserved (always 0)
 *   - D16:      fault summary (1 if any of D2..D0 is 1)
 *   - D[15:4]:  12-bit signed cold-junction temperature, 0.0625 C / LSB
 *   - D3:       reserved (always 0)
 *   - D2 (SCV): 1 = shorted to VCC -> WS_MAX31855_SENSOR_SHORT
 *   - D1 (SCG): 1 = shorted to GND -> WS_MAX31855_SENSOR_SHORT
 *   - D0 (OC):  1 = open circuit   -> WS_MAX31855_SENSOR_OPEN
 */
#ifndef WS_MAX31855_H
#define WS_MAX31855_H

#include <stdbool.h>
#include <stdint.h>

#include <user_types.h>
#include <ws/error/error.h>

#ifdef __cplusplus
extern "C" {
#endif

/** @brief MAX31855 fault flag bitmasks matching D[2:0] in the 32-bit frame. */
#define WS_MAX31855_FLAG_OC (1u << 0)
#define WS_MAX31855_FLAG_SCG (1u << 1)
#define WS_MAX31855_FLAG_SCV (1u << 2)

typedef enum {
    WS_MAX31855_OK = 0,
    WS_MAX31855_BAD_CONFIG,
    WS_MAX31855_SENSOR_OPEN, /**< OC fault bit set (thermocouple disconnected). */
    WS_MAX31855_SENSOR_SHORT, /**< SCG or SCV fault bit set (short to GND or VCC). */
    WS_MAX31855_SENSOR_NOISE, /**< Reserved bit set, D16 mismatch, stuck-0/FF bus, or out-of-range.
                               */
    WS_MAX31855_SPI_COMM, /**< Underlying SPI bus busy, timeout, or hardware error. */
} ws_max31855_err_t;
WS_ERROR_TYPE(ws_max31855_err_t, ws_max31855_error_t);

typedef struct {
    ws_temp_centi_c_t
        thermocouple_centi_c; /**< Hot-junction temperature in C * 100 (0.25 C step). */
    ws_temp_centi_c_t
        internal_centi_c; /**< Cold-junction temperature in C * 100 (0.0625 C step). */
    uint32_t raw_frame; /**< Raw 32-bit MSB-first SPI frame. */
    uint8_t fault_bits; /**< Raw D[2:0] bits (SCV | SCG | OC). */
} ws_max31855_reading_t;

/**
 * @brief Decode a raw 32-bit MSB-first MAX31855 SPI frame into °C x 100 and typed fault codes.
 *
 * Pure function (no hardware access) for deterministic unit testing and frame validation.
 */
ws_max31855_error_t ws_max31855_decode_frame(uint32_t raw_frame, ws_max31855_reading_t *out);

/**
 * @brief Initialize the board-wired MAX31855 SPI peripheral and CS GPIO.
 *
 * Pin assignment comes from the active board's `board_pins.h` (SPI1 PA5/PA6 +
 * PD14 CS on NUCLEO-F767ZI; SPI2 PI1/PB14 + PA8 CS on STM32F746G-DISCO).
 */
ws_max31855_error_t ws_max31855_hw_init(void);

/**
 * @brief Perform a 32-bit SPI read of the board-wired MAX31855 and decode the frame.
 *
 * Signature matches ws_temp_reader_fn_t so temp_sampling stays HAL-free.
 */
ws_max31855_error_t ws_max31855_hw_read(void *ctx, ws_max31855_reading_t *out);

/** @brief Return true after ws_max31855_hw_init() has succeeded. */
bool ws_max31855_hw_is_ready(void);

#ifdef __cplusplus
}
#endif

#endif /* WS_MAX31855_H */
