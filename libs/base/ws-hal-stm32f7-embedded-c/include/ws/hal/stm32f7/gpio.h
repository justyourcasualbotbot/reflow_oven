/**
 * @file gpio.h
 * @brief ws-hal-stm32f7 GPIO — pin configuration and I/O for STM32F7 (pins as CONFIG).
 *
 * Part of `ws-hal-stm32f7-embedded-c`. GPIO owns pin configuration (mode,
 * pull, speed, alternate function) — users state pins and modes in const
 * config tables (`ws_gpio_cfg_t`, e.g. `k_gpio_led_cfg`), NEVER registers;
 * pin muxing is derived inside the library.
 *
 * Usage model — config → init → interface:
 *
 *   static const ws_gpio_cfg_t k_gpio_led_cfg = {
 *       .mode = WS_GPIO_MODE_OUTPUT_PP, .pull = WS_GPIO_PULL_NONE,
 *       .speed = WS_GPIO_SPEED_LOW, .af = 0,
 *   };
 *   ws_gpio_t led = { .port = WS_GPIO_PORT_A, .pin = 5 };
 *   ws_gpio_init(&led, &k_gpio_led_cfg);
 *   ws_gpio_write(&led, true);
 *
 * This header includes its own dependency (`rcc.h`) and `ws_gpio_init()`
 * enables the port clock itself — users never do setup before use.
 *
 * Invalid pins/configs are rejected loudly: `ws_gpio_init()` refuses them and
 * never half-configures (on error nothing is written).
 *
 * Errors are typed values (`ws_gpio_error_t`); messages are static string
 * literals — never copied, never heap.
 */

#ifndef WS_WS_HAL_STM32F7_GPIO_H
#define WS_WS_HAL_STM32F7_GPIO_H

#include <stdbool.h>
#include <stdint.h>

/* Dependency header — the user never sets up prerequisites before use. */
#include <ws/hal/stm32f7/rcc.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief GPIO error codes. `WS_GPIO_OK` is always 0; every failure is a
 *        specific, non-zero typed value.
 */
typedef enum {
    WS_GPIO_OK = 0,      /**< Success. */
    WS_GPIO_BAD_PIN,     /**< Invalid pin handle: port out of range or
                              pin > 15 (e.g. pin 16+). */
    WS_GPIO_BAD_CONFIG,  /**< Invalid config: NULL cfg/out, enum value out of
                              range, or af > 15. */
} ws_gpio_err_t;

/** @brief The error-value type returned by every ws_gpio_* function. */
typedef ws_gpio_err_t ws_gpio_error_t;

/** @brief Number of pins per GPIO port (0..15). */
#define WS_GPIO_PIN_COUNT 16u

/** @brief Pin direction/drive mode (MODER + OTYPER, derived by the lib). */
typedef enum {
    WS_GPIO_MODE_INPUT = 0,     /**< Digital input. */
    WS_GPIO_MODE_OUTPUT_PP,     /**< Push-pull output. */
    WS_GPIO_MODE_OUTPUT_OD,     /**< Open-drain output. */
    WS_GPIO_MODE_ALTERNATE,     /**< Alternate function (see ws_gpio_cfg_t::af). */
    WS_GPIO_MODE_ANALOG,        /**< Analog mode. */
} ws_gpio_mode_t;

/** @brief Pin pull resistor configuration (PUPDR, derived by the lib). */
typedef enum {
    WS_GPIO_PULL_NONE = 0,      /**< No pull. */
    WS_GPIO_PULL_UP,            /**< Pull-up. */
    WS_GPIO_PULL_DOWN,          /**< Pull-down. */
} ws_gpio_pull_t;

/** @brief Pin output speed (OSPEEDR, derived by the lib). */
typedef enum {
    WS_GPIO_SPEED_LOW = 0,      /**< Low speed. */
    WS_GPIO_SPEED_MEDIUM,       /**< Medium speed. */
    WS_GPIO_SPEED_HIGH,         /**< High speed. */
    WS_GPIO_SPEED_VERY_HIGH,    /**< Very high speed. */
} ws_gpio_speed_t;

/**
 * @brief Pin handle — port + pin. Provided by the user before `ws_gpio_init()`.
 */
typedef struct {
    ws_gpio_port_t port;  /**< GPIO port (WS_GPIO_PORT_A..WS_GPIO_PORT_K). */
    uint8_t pin;          /**< Pin number 0..15 (16+ is WS_GPIO_BAD_PIN). */
} ws_gpio_t;

/**
 * @brief GPIO pin configuration — what the pin should be, not how.
 *
 * A const config table with designated initializers (e.g. `k_gpio_led_cfg`).
 */
typedef struct {
    ws_gpio_mode_t mode;   /**< Direction/drive mode. */
    ws_gpio_pull_t pull;   /**< Pull resistor. */
    ws_gpio_speed_t speed; /**< Output speed. */
    uint8_t af;            /**< Alternate function 0..15; meaningful only with
                                WS_GPIO_MODE_ALTERNATE (kept for other modes,
                                validated but not applied). */
} ws_gpio_cfg_t;

/**
 * @brief Configure one pin from a config table and enable its port clock.
 *
 * Validates handle and config completely first; on error returns without
 * touching anything — never half-configures.
 *
 * @param pin  pin handle (port + pin number), supplied by the user.
 * @param cfg  const config table (designated initializers).
 * @return WS_GPIO_OK; WS_GPIO_BAD_PIN (bad port/pin); WS_GPIO_BAD_CONFIG
 *         (NULL cfg, enum out of range, af > 15).
 */
ws_gpio_error_t ws_gpio_init(ws_gpio_t *pin, const ws_gpio_cfg_t *cfg);

/**
 * @brief Drive a pin to @p level (atomic set/reset on target).
 *
 * @param pin    pin handle, previously configured with an output mode.
 * @param level  true = high, false = low.
 * @return WS_GPIO_OK, or WS_GPIO_BAD_PIN for an invalid handle.
 */
ws_gpio_error_t ws_gpio_write(ws_gpio_t *pin, bool level);

/**
 * @brief Read the current input level of a pin.
 *
 * @param pin  pin handle to sample.
 * @param out  receives true (high) / false (low); must not be NULL.
 * @return WS_GPIO_OK; WS_GPIO_BAD_PIN (invalid handle); WS_GPIO_BAD_CONFIG
 *         (NULL out).
 */
ws_gpio_error_t ws_gpio_read(const ws_gpio_t *pin, bool *out);

/**
 * @brief Flip the driven level of a pin.
 *
 * @param pin  pin handle, previously configured with an output mode.
 * @return WS_GPIO_OK, or WS_GPIO_BAD_PIN for an invalid handle.
 */
ws_gpio_error_t ws_gpio_toggle(ws_gpio_t *pin);

/**
 * @brief Human-readable message for a GPIO error value.
 * @return a static string literal — never copied, never heap.
 */
const char *ws_gpio_error_message(ws_gpio_error_t err);

/*
 * TEST SEAMS — host fake build only (compiled when WS_HAL_STM32F7_HOST_FAKE is
 * defined by the fake library target). Declared here so the seam surface has a
 * single source of truth inside the fixed 10-file deliverable; target builds
 * never see these declarations.
 */
#if defined(WS_HAL_STM32F7_HOST_FAKE)

/** @brief Fake per-pin state (inspection surface for tests). */
typedef struct {
    bool configured;       /**< true after a successful ws_gpio_init(). */
    bool level;            /**< Currently driven level (write/toggle). */
    ws_gpio_mode_t mode;   /**< Configured mode. */
    ws_gpio_pull_t pull;   /**< Configured pull. */
    ws_gpio_speed_t speed; /**< Configured speed. */
    uint8_t af;            /**< Configured af. */
} ws_gpio_fake_pin_state_t;

/** @brief Reset all fake pin state and injected read values. */
void ws_gpio_fake_reset(void);

/**
 * @brief Inject the value @c ws_gpio_read returns for one pin.
 *
 * Sticky until re-injected or `ws_gpio_fake_reset()`; when no injection is
 * set, reads return the currently driven level.
 */
void ws_gpio_fake_inject_read(ws_gpio_port_t port, uint8_t pin, bool level);

/**
 * @brief Inspect one pin's fake state.
 * @return true and fills @p out for a valid port/pin; false on invalid args.
 */
bool ws_gpio_fake_get_pin_state(ws_gpio_port_t port, uint8_t pin,
                               ws_gpio_fake_pin_state_t *out);

#endif /* WS_HAL_STM32F7_HOST_FAKE */

#ifdef __cplusplus
}
#endif

#endif /* WS_WS_HAL_STM32F7_GPIO_H */
