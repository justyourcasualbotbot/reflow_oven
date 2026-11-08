/**
 * @file uart.h
 * @brief ws-hal-stm32f7 UART console — write-oriented byte/string output (the logging seam).
 *
 * Part of `ws-hal-stm32f7-embedded-c`, the family's HAL base library for the
 * STM32F7 family. This is the ONLY layer allowed to touch the UART registers,
 * and only from its own `src/` implementation over CMSIS register definitions
 * (USART1 on target). Pins are configured through `gpio.h` — never registers.
 *
 * The console is WRITE-ORIENTED: a blocking byte/string write surface plus a
 * non-blocking byte read. The tiny printf/str formatting seam for logging
 * lives in a later lib and sits on `ws_uart_write()` / `ws_uart_write_str()`.
 *
 * Usage model — config → init → interface:
 *
 *   static const ws_uart_cfg_t k_uart_cfg = {
 *       .baud = 115200u,
 *       .tx_pin = { .port = WS_GPIO_PORT_A, .pin = 9 },
 *       .rx_pin = { .port = WS_GPIO_PORT_B, .pin = 7 },
 *       .af = 7,
 *   };
 *   ws_uart_init(&k_uart_cfg);
 *   ws_uart_write_str("hello over the console\n");
 *   uint8_t b;
 *   if (ws_uart_read_byte(&b)) { ... }
 *
 * This header includes its own dependency (`gpio.h`) and `ws_uart_init()`
 * configures the TX/RX pins itself (through `ws_gpio_init()` — the only
 * sanctioned path) — users never do setup before use. On the STM32F746G-DISCO
 * the console is USART1 on the ST-Link virtual COM port (TX PA9, RX PB7,
 * alternate function 7).
 *
 * Invalid configs are rejected loudly: `ws_uart_init()` refuses them and
 * never half-configures (on error nothing is written).
 *
 * Errors are typed values (`ws_uart_error_t`); messages are static string
 * literals — never copied, never heap.
 *
 * @note VERIFY: the register values are written against STM32F746 CMSIS
 *       headers; the pin map and USART clock specifics get checked against
 *       the datasheet (in the shared docs store) during the pin-map
 *       verification task.
 */

#ifndef WS_WS_HAL_STM32F7_UART_H
#define WS_WS_HAL_STM32F7_UART_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Dependency header — the user never sets up prerequisites before use. */
#include <ws/hal/stm32f7/gpio.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief UART error codes. `WS_UART_OK` is always 0; every failure is a
 *        specific, non-zero typed value.
 */
typedef enum {
    WS_UART_OK = 0,       /**< Success. */
    WS_UART_BAD_CONFIG,   /**< Invalid config: NULL cfg, baud 0, pin handle out
                               of range, af > 15, or underivable baud divider. */
    WS_UART_BUSY,         /**< TX path busy (typed status; the size_t write
                               interfaces report partial progress instead). */
    WS_UART_NO_DATA,      /**< RX path empty (typed status; `ws_uart_read_byte`
                               encodes it as false). */
} ws_uart_err_t;

/** @brief The error-value type returned by every ws_uart_* function. */
typedef ws_uart_err_t ws_uart_error_t;

/**
 * @brief UART configuration — WHAT the console is, not how.
 *
 * A const config table with designated initializers (e.g. `k_uart_cfg`).
 * The alternate function is one value for both pins (on STM32F7 the USART
 * alternate function is shared: e.g. AF7 = USART1).
 */
typedef struct {
    uint32_t baud;     /**< Line speed in baud (e.g. 115200); 0 is rejected. */
    ws_gpio_t tx_pin;  /**< TX pin handle (e.g. PA9 for the ST-Link VCP). */
    ws_gpio_t rx_pin;  /**< RX pin handle (e.g. PB7 for the ST-Link VCP). */
    uint8_t af;        /**< Alternate function for BOTH pins, 0..15 (e.g. 7). */
} ws_uart_cfg_t;

/**
 * @brief Configure the UART console from a config table.
 *
 * Validates the config completely first (baud, pin handles, af); on error
 * returns without touching anything — never half-configures. Configures the
 * TX/RX pins through `ws_gpio_init()` (alternate function from the table) and
 * programs the peripheral for 8N1.
 *
 * @param cfg  const config table (designated initializers).
 * @return WS_UART_OK; WS_UART_BAD_CONFIG (NULL cfg, baud 0, invalid pin
 *         handle, af > 15, or baud divider out of range for the derived
 *         peripheral clock).
 */
ws_uart_error_t ws_uart_init(const ws_uart_cfg_t *cfg);

/**
 * @brief Blocking byte write: transmit @p len bytes, one at a time.
 *
 * The logging seam for the later printf/str lib. Blocks only while the
 * transmit path is busy.
 *
 * @param buf  bytes to transmit (NULL writes nothing).
 * @param len  number of bytes (0 writes nothing).
 * @return number of bytes written (0 for NULL buf; `len` once all sent).
 */
size_t ws_uart_write(const uint8_t *buf, size_t len);

/**
 * @brief Blocking NUL-terminated string write (no trailing newline added).
 * @param s  NUL-terminated string (NULL writes nothing).
 * @return number of bytes written (0 for NULL).
 */
size_t ws_uart_write_str(const char *s);

/**
 * @brief Non-blocking byte read.
 * @param out  receives the next RX byte; must not be NULL.
 * @return true when a byte was read; false when no data is pending (or
 *         @p out is NULL) — the `WS_UART_NO_DATA` status.
 */
bool ws_uart_read_byte(uint8_t *out);

/**
 * @brief Human-readable message for a UART error value.
 * @return a static string literal — never copied, never heap.
 */
const char *ws_uart_error_message(ws_uart_error_t err);

/*
 * TEST SEAMS — host fake build only (compiled when WS_HAL_STM32F7_HOST_FAKE is
 * defined by the fake library target). Declared here so the seam surface has a
 * single source of truth inside the fixed file surface; target builds never
 * see these declarations.
 */
#if defined(WS_HAL_STM32F7_HOST_FAKE)

/**
 * @brief Reset all fake state (captured output, injected RX bytes).
 */
void ws_uart_fake_reset(void);

/**
 * @brief Take captured TX bytes out of the fake (drains what it copies).
 *
 * Copies at most @p len captured bytes (in write order) into @p buf and
 * removes them from the capture buffer.
 *
 * @param buf  destination (NULL takes nothing).
 * @param len  capacity of @p buf.
 * @return number of bytes copied (0 when the capture buffer is empty).
 */
size_t ws_uart_fake_take_output(uint8_t *buf, size_t len);

/**
 * @brief Inject RX bytes that `ws_uart_read_byte()` will return in order.
 *
 * @param buf  bytes to append to the fake RX queue (NULL injects nothing).
 * @param len  number of bytes.
 */
void ws_uart_fake_inject_rx(const uint8_t *buf, size_t len);

#endif /* WS_HAL_STM32F7_HOST_FAKE */

#ifdef __cplusplus
}
#endif

#endif /* WS_WS_HAL_STM32F7_UART_H */
