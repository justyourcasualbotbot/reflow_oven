/**
 * @file rcc.h
 * @brief ws-hal-stm32f7 RCC — reset & clock control for STM32F7 (clocks as CONFIG).
 *
 * Part of `ws-hal-stm32f7-embedded-c`, the family's HAL base library for the
 * STM32F7 family. This is the ONLY layer allowed to touch clock registers, and
 * only from its own `src/` implementation over CMSIS register definitions.
 *
 * Usage model — config → init → interface:
 *
 *   1. State the target frequencies in a const config table
 *      (`ws_rcc_cfg_t`, e.g. `k_rcc_cfg`) — never registers, never dividers.
 *   2. Call `ws_rcc_init()` — the library derives and programs the bus
 *      prescalers from those frequencies.
 *   3. Peripheral drivers (`gpio.h`, ...) enable their own port clocks through
 *      `ws_rcc_enable_gpio_port()`; users never do setup before use.
 *
 * Errors are typed values (`ws_rcc_error_t`); messages are static string
 * literals — never copied, never heap.
 *
 * @note VERIFY: the register/clock values are written against STM32F746 CMSIS
 *       headers; the memory map and clock-tree specifics get checked against
 *       the datasheet (in the shared docs store) during the pin-map
 *       verification task.
 */

#ifndef WS_WS_HAL_STM32F7_RCC_H
#define WS_WS_HAL_STM32F7_RCC_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief RCC error codes. `WS_RCC_OK` is always 0; every failure is a
 *        specific, non-zero typed value.
 */
typedef enum {
    WS_RCC_OK = 0,       /**< Success. */
    WS_RCC_BAD_FREQ,     /**< NULL/zero/over-limit frequency, or no exact
                              prescaler derives apb1/apb2 from sysclk. */
    WS_RCC_BAD_PORT,     /**< GPIO port enum value out of range. */
} ws_rcc_err_t;

/** @brief The error-value type returned by every ws_rcc_* function. */
typedef ws_rcc_err_t ws_rcc_error_t;

/**
 * @brief GPIO ports A..K (STM32F746 exposes GPIOA..GPIOK).
 *
 * Declared here because `rcc` owns the port clock enable that `gpio` depends
 * on; `gpio.h` includes this header, so users see one consistent type.
 */
typedef enum {
    WS_GPIO_PORT_A = 0,  /**< GPIO port A. */
    WS_GPIO_PORT_B,      /**< GPIO port B. */
    WS_GPIO_PORT_C,      /**< GPIO port C. */
    WS_GPIO_PORT_D,      /**< GPIO port D. */
    WS_GPIO_PORT_E,      /**< GPIO port E. */
    WS_GPIO_PORT_F,      /**< GPIO port F. */
    WS_GPIO_PORT_G,      /**< GPIO port G. */
    WS_GPIO_PORT_H,      /**< GPIO port H. */
    WS_GPIO_PORT_I,      /**< GPIO port I. */
    WS_GPIO_PORT_J,      /**< GPIO port J. */
    WS_GPIO_PORT_K,      /**< GPIO port K. */
} ws_gpio_port_t;

/** @brief Number of GPIO ports on STM32F746 (A..K). */
#define WS_GPIO_PORT_COUNT (WS_GPIO_PORT_K + 1)

/**
 * @brief RCC configuration — target CONFIG FREQUENCIES only.
 *
 * The user states what the clocks must be; the library derives the divider
 * values from them. Clock derivation assumptions (see README "Quirks"):
 * AHB (HCLK) runs at sysclk_hz (AHB prescaler /1), and each APB frequency
 * must be an exact quotient of sysclk_hz by one of the hardware prescalers
 * {1, 2, 4, 8, 16}.
 */
typedef struct {
    uint32_t sysclk_hz;  /**< Target system clock in Hz (0 < f <= 216 MHz,
                              provisional — VERIFY against DS10912/RM0385). */
    uint32_t apb1_hz;    /**< Target APB1 (PCLK1) in Hz (0 < f <= 54 MHz,
                              exact prescaler quotient of sysclk_hz). */
    uint32_t apb2_hz;    /**< Target APB2 (PCLK2) in Hz (0 < f <= 108 MHz,
                              exact prescaler quotient of sysclk_hz). */
} ws_rcc_cfg_t;

/**
 * @brief Initialize the clock system from CONFIG FREQUENCIES.
 *
 * Validates every frequency and derives the APB1/APB2 prescaler values; on
 * target this programs the bus prescalers. Rejects invalid configurations
 * loudly and never half-configures: on error nothing is derived or written.
 *
 * @param cfg  const config table (designated initializers, e.g. `k_rcc_cfg`).
 * @return WS_RCC_OK, or WS_RCC_BAD_FREQ (NULL cfg, zero/over-limit
 *         frequency, or underivable prescaler ratio).
 */
ws_rcc_error_t ws_rcc_init(const ws_rcc_cfg_t *cfg);

/**
 * @brief Enable a GPIO port's peripheral clock (AHB1).
 *
 * Used internally by `ws_gpio_init()`; idempotent — enabling an already
 * enabled port is a success with no side effect. No other layer touches
 * clock-enable registers.
 *
 * @param port  GPIO port enum value (WS_GPIO_PORT_A..WS_GPIO_PORT_K).
 * @return WS_RCC_OK, or WS_RCC_BAD_PORT for an out-of-range port.
 */
ws_rcc_error_t ws_rcc_enable_gpio_port(ws_gpio_port_t port);

/**
 * @brief Human-readable message for an RCC error value.
 * @return a static string literal — never copied, never heap.
 */
const char *ws_rcc_error_message(ws_rcc_error_t err);

/*
 * TEST SEAMS — host fake build only (compiled when WS_HAL_STM32F7_HOST_FAKE is
 * defined by the fake library target). Declared here so the seam surface has a
 * single source of truth inside the fixed 10-file deliverable; target builds
 * never see these declarations.
 */
#if defined(WS_HAL_STM32F7_HOST_FAKE)

/** @brief Fake RCC derived state (inspection surface for tests). */
typedef struct {
    uint32_t sysclk_hz;        /**< Recorded sysclk frequency. */
    uint32_t apb1_hz;          /**< Recorded APB1 frequency. */
    uint32_t apb2_hz;          /**< Recorded APB2 frequency. */
    uint32_t apb1_prescaler;   /**< Derived APB1 divider (1,2,4,8,16). */
    uint32_t apb2_prescaler;   /**< Derived APB2 divider (1,2,4,8,16). */
} ws_rcc_fake_state_t;

/** @brief Reset all fake state (init flag, derived state, port enables). */
void ws_rcc_fake_reset(void);

/** @brief Whether @p port's clock enable is currently set on the fake. */
bool ws_rcc_fake_port_enabled(ws_gpio_port_t port);

/** @brief How many times @p port was actually enabled (idempotence probe). */
uint32_t ws_rcc_fake_port_enable_count(ws_gpio_port_t port);

/** @brief Copy the fake's derived clock state (zeroed if never inited). */
void ws_rcc_fake_get_state(ws_rcc_fake_state_t *out);

#endif /* WS_HAL_STM32F7_HOST_FAKE */

#ifdef __cplusplus
}
#endif

#endif /* WS_WS_HAL_STM32F7_RCC_H */
