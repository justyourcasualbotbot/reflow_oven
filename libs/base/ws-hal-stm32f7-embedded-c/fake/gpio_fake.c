/**
 * @file gpio_fake.c
 * @brief ws-hal-stm32f7 GPIO — HOST FAKE (same public API + test seams).
 *
 * Implements the exact public API of <ws/hal/stm32f7/gpio.h> on the host — no
 * registers, no hardware — plus the TEST SEAMS declared under
 * WS_HAL_STM32F7_HOST_FAKE: a per-pin state table (mode/pull/speed/af/level),
 * injected read values, and an inspection surface (ws_gpio_fake_get_pin_state).
 *
 * Validation is mirrored from src/gpio.c (kept in sync) so the fake accepts
 * exactly what the target accepts, and `ws_gpio_init()` enables the port clock
 * through rcc.h exactly like the target does (on the host that lands in
 * rcc_fake.c, so tests can observe the enable).
 */

#include <string.h>

#include <ws/hal/stm32f7/gpio.h>

/* Fake backing state — the inspection surface reads this. */
static struct {
    ws_gpio_fake_pin_state_t pins[WS_GPIO_PORT_COUNT][WS_GPIO_PIN_COUNT];
    bool injected[WS_GPIO_PORT_COUNT][WS_GPIO_PIN_COUNT];
    bool injected_level[WS_GPIO_PORT_COUNT][WS_GPIO_PIN_COUNT];
} s_gpio;

/** Mirrors src/gpio.c check_handle() — keep in sync. */
static ws_gpio_error_t check_handle(const ws_gpio_t *pin)
{
    if (pin == NULL ||
        (uint32_t)pin->port > (uint32_t)WS_GPIO_PORT_K ||
        pin->pin >= WS_GPIO_PIN_COUNT) {
        return WS_GPIO_BAD_PIN;
    }
    return WS_GPIO_OK;
}

/** Mirrors src/gpio.c check_cfg() — keep in sync. */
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

    /* Record the validated config verbatim (level is untouched, as on target). */
    ws_gpio_fake_pin_state_t *state = &s_gpio.pins[(unsigned)pin->port][pin->pin];
    state->configured = true;
    state->mode = cfg->mode;
    state->pull = cfg->pull;
    state->speed = cfg->speed;
    state->af = cfg->af;

    return WS_GPIO_OK;
}

ws_gpio_error_t ws_gpio_write(ws_gpio_t *pin, bool level)
{
    if (check_handle(pin) != WS_GPIO_OK) {
        return WS_GPIO_BAD_PIN;
    }

    s_gpio.pins[(unsigned)pin->port][pin->pin].level = level;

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

    /* An injected value wins; otherwise report the driven level. */
    if (s_gpio.injected[(unsigned)pin->port][pin->pin]) {
        *out = s_gpio.injected_level[(unsigned)pin->port][pin->pin];
    } else {
        *out = s_gpio.pins[(unsigned)pin->port][pin->pin].level;
    }

    return WS_GPIO_OK;
}

ws_gpio_error_t ws_gpio_toggle(ws_gpio_t *pin)
{
    if (check_handle(pin) != WS_GPIO_OK) {
        return WS_GPIO_BAD_PIN;
    }

    ws_gpio_fake_pin_state_t *state = &s_gpio.pins[(unsigned)pin->port][pin->pin];
    state->level = !state->level;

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

/* ------------------------------ TEST SEAMS ------------------------------ */

void ws_gpio_fake_reset(void)
{
    (void)memset(&s_gpio, 0, sizeof(s_gpio));
}

void ws_gpio_fake_inject_read(ws_gpio_port_t port, uint8_t pin, bool level)
{
    if ((uint32_t)port > (uint32_t)WS_GPIO_PORT_K || pin >= WS_GPIO_PIN_COUNT) {
        return;
    }
    s_gpio.injected[(unsigned)port][pin] = true;
    s_gpio.injected_level[(unsigned)port][pin] = level;
}

bool ws_gpio_fake_get_pin_state(ws_gpio_port_t port, uint8_t pin,
                               ws_gpio_fake_pin_state_t *out)
{
    if (out == NULL ||
        (uint32_t)port > (uint32_t)WS_GPIO_PORT_K ||
        pin >= WS_GPIO_PIN_COUNT) {
        return false;
    }
    *out = s_gpio.pins[(unsigned)port][pin];
    return true;
}
