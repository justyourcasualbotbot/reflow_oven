/**
 * @file gpio.c
 * @brief ws-hal-stm32f7 GPIO — TARGET implementation over CMSIS registers.
 *
 * REGISTER ACCESS LIVES ONLY HERE (and in rcc.c). Pin muxing (MODER/OTYPER/
 * OSPEEDR/PUPDR/AFR) is DERIVED here from the config table; users never state
 * registers. The port clock is enabled through rcc.h (`ws_rcc_enable_gpio_port`)
 * — no ad-hoc register pokes outside src/, no duplicated clock enable.
 *
 * Validation happens completely before anything is written: an invalid
 * pin/config is refused loudly and never half-configures.
 */

#if !defined(STM32F746xx)
#error "ws-hal-stm32f7 target build requires the device macro STM32F746xx"
#endif

#include "stm32f746xx.h"

#include <stddef.h>

#include <ws/hal/stm32f7/gpio.h>

/* GPIOA..GPIOK — index matches ws_gpio_port_t. */
static GPIO_TypeDef *const k_gpio_ports[WS_GPIO_PORT_COUNT] = {
    GPIOA, GPIOB, GPIOC, GPIOD, GPIOE, GPIOF,
    GPIOG, GPIOH, GPIOI, GPIOJ, GPIOK,
};

/** Validate the pin handle (port 0..K, pin 0..15). Mirrored in the fake. */
static ws_gpio_error_t check_handle(const ws_gpio_t *pin)
{
    if (pin == NULL ||
        (uint32_t)pin->port > (uint32_t)WS_GPIO_PORT_K ||
        pin->pin >= WS_GPIO_PIN_COUNT) {
        return WS_GPIO_BAD_PIN;
    }
    return WS_GPIO_OK;
}

/**
 * Validate the config completely (NULL, enum ranges, af 0..15).
 * Mirrored in fake/gpio_fake.c (keep in sync).
 */
static ws_gpio_error_t check_cfg(const ws_gpio_cfg_t *cfg)
{
    if (cfg == NULL) {
        return WS_GPIO_BAD_CONFIG;
    }
    if ((unsigned)cfg->mode > (unsigned)WS_GPIO_MODE_ANALOG) {
        return WS_GPIO_BAD_CONFIG;
    }
    if ((unsigned)cfg->pull > (unsigned)WS_GPIO_PULL_DOWN) {
        return WS_GPIO_BAD_CONFIG;
    }
    if ((unsigned)cfg->speed > (unsigned)WS_GPIO_SPEED_VERY_HIGH) {
        return WS_GPIO_BAD_CONFIG;
    }
    if (cfg->af > 15u) {
        return WS_GPIO_BAD_CONFIG;
    }
    return WS_GPIO_OK;
}

ws_gpio_error_t ws_gpio_init(ws_gpio_t *pin, const ws_gpio_cfg_t *cfg)
{
    /* Validate everything first — refuse loudly, never half-configure. */
    ws_gpio_error_t err = check_handle(pin);
    if (err != WS_GPIO_OK) {
        return err;
    }
    err = check_cfg(cfg);
    if (err != WS_GPIO_OK) {
        return err;
    }

    /* The port clock goes through rcc.h — the only sanctioned path. */
    if (ws_rcc_enable_gpio_port(pin->port) != WS_RCC_OK) {
        return WS_GPIO_BAD_PIN;
    }

    GPIO_TypeDef *gpio = k_gpio_ports[(unsigned)pin->port];
    const uint32_t pin2 = (uint32_t)pin->pin * 2u; /* 2-bit fields */
    const uint32_t mask2 = 3u << pin2;
    const uint32_t mask1 = 1u << pin->pin;

    /* MODER: 00 input, 01 output, 10 alternate, 11 analog. */
    uint32_t moder = 0u;
    switch (cfg->mode) {
    case WS_GPIO_MODE_INPUT:
        moder = 0u;
        break;
    case WS_GPIO_MODE_OUTPUT_PP:
    case WS_GPIO_MODE_OUTPUT_OD:
        moder = 1u;
        break;
    case WS_GPIO_MODE_ALTERNATE:
        moder = 2u;
        break;
    case WS_GPIO_MODE_ANALOG:
    default:
        moder = 3u;
        break;
    }
    gpio->MODER = (gpio->MODER & ~mask2) | (moder << pin2);

    /* OTYPER: 0 push-pull, 1 open-drain. */
    if (cfg->mode == WS_GPIO_MODE_OUTPUT_OD) {
        gpio->OTYPER |= mask1;
    } else {
        gpio->OTYPER &= ~mask1;
    }

    /* OSPEEDR: 00 low, 01 medium, 10 high, 11 very high. */
    gpio->OSPEEDR = (gpio->OSPEEDR & ~mask2) | ((uint32_t)cfg->speed << pin2);

    /* PUPDR: 00 none, 01 pull-up, 10 pull-down. */
    gpio->PUPDR = (gpio->PUPDR & ~mask2) | ((uint32_t)cfg->pull << pin2);

    /* AFR: 4 bits per pin; applied only in alternate mode (see header). */
    if (cfg->mode == WS_GPIO_MODE_ALTERNATE) {
        const uint32_t shift = ((uint32_t)pin->pin & 7u) * 4u;
        __IO uint32_t *afr = &gpio->AFR[(uint32_t)pin->pin >> 3u];
        *afr = (*afr & ~(15u << shift)) | ((uint32_t)cfg->af << shift);
    }

    return WS_GPIO_OK;
}

ws_gpio_error_t ws_gpio_write(ws_gpio_t *pin, bool level)
{
    if (check_handle(pin) != WS_GPIO_OK) {
        return WS_GPIO_BAD_PIN;
    }

    /* Atomic set/reset through BSRR — no read-modify-write. */
    const uint32_t mask1 = 1u << pin->pin;
    k_gpio_ports[(unsigned)pin->port]->BSRR = level ? mask1 : (mask1 << 16u);

    return WS_GPIO_OK;
}

ws_gpio_error_t ws_gpio_read(const ws_gpio_t *pin, bool *out)
{
    if (check_handle(pin) != WS_GPIO_OK) {
        return WS_GPIO_BAD_PIN;
    }
    if (out == NULL) {
        return WS_GPIO_BAD_CONFIG;
    }

    *out = (k_gpio_ports[(unsigned)pin->port]->IDR & (1u << pin->pin)) != 0u;

    return WS_GPIO_OK;
}

ws_gpio_error_t ws_gpio_toggle(ws_gpio_t *pin)
{
    if (check_handle(pin) != WS_GPIO_OK) {
        return WS_GPIO_BAD_PIN;
    }

    const uint32_t mask1 = 1u << pin->pin;
    GPIO_TypeDef *gpio = k_gpio_ports[(unsigned)pin->port];
    if ((gpio->ODR & mask1) != 0u) {
        gpio->BSRR = mask1 << 16u;
    } else {
        gpio->BSRR = mask1;
    }

    return WS_GPIO_OK;
}

const char *ws_gpio_error_message(ws_gpio_error_t err)
{
    switch (err) {
    case WS_GPIO_OK:
        return "gpio: ok";
    case WS_GPIO_BAD_PIN:
        return "gpio: bad pin handle (port out of range or pin > 15)";
    case WS_GPIO_BAD_CONFIG:
        return "gpio: bad config (NULL, enum out of range, or af > 15)";
    default:
        return "gpio: unknown error";
    }
}
