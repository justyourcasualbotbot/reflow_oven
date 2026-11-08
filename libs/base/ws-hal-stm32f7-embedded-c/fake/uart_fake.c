/**
 * @file uart_fake.c
 * @brief ws-hal-stm32f7 UART console — HOST FAKE (same public API + test seams).
 *
 * Implements the exact public API of <ws/hal/stm32f7/uart.h> on the host — no
 * registers, no hardware — plus the TEST SEAMS declared under
 * WS_HAL_STM32F7_HOST_FAKE: an output-capture buffer (`ws_uart_fake_take_output`)
 * and an injectable RX queue (`ws_uart_fake_inject_rx`) so console traffic is
 * observable and RX behavior is steerable without hardware.
 *
 * Validation and pin derivation are mirrored from src/uart.c (kept in sync) so
 * the fake accepts exactly what the target accepts, and `ws_uart_init()`
 * configures the pins through gpio.h exactly like the target does (on the host
 * that lands in gpio_fake.c, so tests can observe the configuration).
 *
 * Capture buffers are fixed-size (no heap): TX bytes beyond the output cap and
 * injected RX bytes beyond the queue cap are dropped — tests use small
 * payloads (see README "Quirks").
 */

#include <string.h>

#include <ws/hal/stm32f7/uart.h>

/* Fixed capture capacities — documented, no heap. */
#define WS_UART_FAKE_OUTPUT_CAP 512u
#define WS_UART_FAKE_RX_CAP 256u

/* Pin config derived here from the config table (mirrors src/uart.c). */
static const ws_gpio_cfg_t k_uart_tx_pin_cfg = {
    .mode = WS_GPIO_MODE_ALTERNATE,
    .pull = WS_GPIO_PULL_NONE,
    .speed = WS_GPIO_SPEED_HIGH,
    .af = 0, /* filled from ws_uart_cfg_t::af */
};
static const ws_gpio_cfg_t k_uart_rx_pin_cfg = {
    .mode = WS_GPIO_MODE_ALTERNATE,
    .pull = WS_GPIO_PULL_UP,
    .speed = WS_GPIO_SPEED_HIGH,
    .af = 0, /* filled from ws_uart_cfg_t::af */
};

/* Fake backing state — the seams read/write this. */
static struct {
    uint8_t output[WS_UART_FAKE_OUTPUT_CAP];
    size_t output_len;
    uint8_t rx[WS_UART_FAKE_RX_CAP];
    size_t rx_head;
    size_t rx_len;
} s_uart;

/** Mirrors src/uart.c check_cfg() — keep in sync. */
static ws_uart_error_t check_cfg(const ws_uart_cfg_t *cfg)
{
    if (cfg == NULL) {
        return WS_UART_BAD_CONFIG;
    }
    if (cfg->baud == 0u) {
        return WS_UART_BAD_CONFIG;
    }
    if (cfg->af > 15u) {
        return WS_UART_BAD_CONFIG;
    }
    if ((uint32_t)cfg->tx_pin.port > (uint32_t)WS_GPIO_PORT_K ||
        cfg->tx_pin.pin >= WS_GPIO_PIN_COUNT ||
        (uint32_t)cfg->rx_pin.port > (uint32_t)WS_GPIO_PORT_K ||
        cfg->rx_pin.pin >= WS_GPIO_PIN_COUNT) {
        return WS_UART_BAD_CONFIG;
    }
    return WS_UART_OK;
}

ws_uart_error_t ws_uart_init(const ws_uart_cfg_t *cfg)
{
    /* Validate everything first — refuse loudly, never half-configure. */
    ws_uart_error_t err = check_cfg(cfg);
    if (err != WS_UART_OK) {
        return err;
    }

    /* Pins through gpio.h exactly like the target (lands in gpio_fake.c). */
    ws_gpio_cfg_t tx_cfg = k_uart_tx_pin_cfg;
    ws_gpio_cfg_t rx_cfg = k_uart_rx_pin_cfg;
    tx_cfg.af = cfg->af;
    rx_cfg.af = cfg->af;
    ws_gpio_t tx = cfg->tx_pin;
    ws_gpio_t rx = cfg->rx_pin;
    if (ws_gpio_init(&tx, &tx_cfg) != WS_GPIO_OK ||
        ws_gpio_init(&rx, &rx_cfg) != WS_GPIO_OK) {
        return WS_UART_BAD_CONFIG;
    }

    return WS_UART_OK;
}

size_t ws_uart_write(const uint8_t *buf, size_t len)
{
    if (buf == NULL) {
        return 0u;
    }

    /* Capture in write order; the target blocking write accepts every byte. */
    for (size_t i = 0u; i < len; ++i) {
        if (s_uart.output_len < WS_UART_FAKE_OUTPUT_CAP) {
            s_uart.output[s_uart.output_len] = buf[i];
            s_uart.output_len += 1u;
        }
    }
    return len;
}

size_t ws_uart_write_str(const char *s)
{
    if (s == NULL) {
        return 0u;
    }
    return ws_uart_write((const uint8_t *)s, strlen(s));
}

bool ws_uart_read_byte(uint8_t *out)
{
    if (out == NULL) {
        return false;
    }
    if (s_uart.rx_len == 0u) {
        return false; /* WS_UART_NO_DATA — non-blocking */
    }
    *out = s_uart.rx[s_uart.rx_head];
    s_uart.rx_head += 1u;
    s_uart.rx_len -= 1u;
    if (s_uart.rx_len == 0u) {
        s_uart.rx_head = 0u; /* compact once drained */
    }
    return true;
}

const char *ws_uart_error_message(ws_uart_error_t err)
{
    switch (err) {
    case WS_UART_OK:
        return "uart: ok";
    case WS_UART_BAD_CONFIG:
        return "uart: bad config (NULL, baud 0, invalid pin handle, af > 15, or underivable baud)";
    case WS_UART_BUSY:
        return "uart: busy (TX path not ready)";
    case WS_UART_NO_DATA:
        return "uart: no data (RX path empty)";
    default:
        return "uart: unknown error";
    }
}

/* ------------------------------ TEST SEAMS ------------------------------ */

void ws_uart_fake_reset(void)
{
    (void)memset(&s_uart, 0, sizeof(s_uart));
}

size_t ws_uart_fake_take_output(uint8_t *buf, size_t len)
{
    if (buf == NULL || len == 0u) {
        return 0u;
    }
    const size_t n = (len < s_uart.output_len) ? len : s_uart.output_len;
    (void)memcpy(buf, s_uart.output, n);
    (void)memmove(s_uart.output, s_uart.output + n, s_uart.output_len - n);
    s_uart.output_len -= n;
    return n;
}

void ws_uart_fake_inject_rx(const uint8_t *buf, size_t len)
{
    if (buf == NULL) {
        return;
    }
    for (size_t i = 0u; i < len; ++i) {
        const size_t used = s_uart.rx_head + s_uart.rx_len;
        if (used < WS_UART_FAKE_RX_CAP) {
            s_uart.rx[used] = buf[i];
            s_uart.rx_len += 1u;
        }
    }
}
