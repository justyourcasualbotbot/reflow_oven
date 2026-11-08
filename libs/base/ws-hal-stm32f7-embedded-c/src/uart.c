/**
 * @file uart.c
 * @brief ws-hal-stm32f7 UART console — TARGET implementation (USART1 over CMSIS registers).
 *
 * REGISTER ACCESS LIVES ONLY HERE (and in rcc.c/gpio.c/timebase.c). The TX/RX
 * pins are configured through gpio.h (`ws_gpio_init`) — no ad-hoc register
 * pokes — and the USART1 clock enable + peripheral programming happen in this
 * file only.
 *
 * Baud derivation: BRR = f_CK / baud with 16x oversampling (OVER8 = 0), where
 * f_CK = PCLK2 = HCLK / APB2 prescaler. HCLK comes from the CMSIS
 * `SystemCoreClock` variable (board bring-up keeps it accurate); the APB2
 * prescaler is READ BACK from RCC_CFGR (the same encoding ws_rcc_init
 * programs) — never stated twice. The USART1 kernel clock is assumed to be
 * PCLK2 (USART1SEL reset default; VERIFY — README "Quirks").
 *
 * Validation happens completely before anything is written: an invalid config
 * is refused loudly and never half-configures.
 *
 * @note VERIFY: the register values are written against STM32F746 CMSIS
 *       headers; the pin map and USART clock specifics get checked against
 *       the datasheet (in the shared docs store) during the pin-map
 *       verification task.
 */

#if !defined(STM32F746xx)
#error "ws-hal-stm32f7 target build requires the device macro STM32F746xx"
#endif

#include "stm32f746xx.h"

#include <stddef.h>
#include <string.h>

#include <ws/hal/stm32f7/uart.h>

/* Pin config derived here from the config table (kept in sync with the fake). */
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

/**
 * Derive the USART1 kernel clock: PCLK2 = HCLK / APB2 prescaler. The
 * prescaler is read back from RCC_CFGR PPRE2 (0xx = /1, 1xx = /2,/4,/8,/16 —
 * the encoding ws_rcc_init programs). Mirrored in the README "Quirks".
 */
static uint32_t uart_pclk2_hz(void)
{
    static const uint32_t k_ppre_divs[8] = {
        1u, 1u, 1u, 1u, 2u, 4u, 8u, 16u,
    };
    const uint32_t ppre2 = (RCC->CFGR & RCC_CFGR_PPRE2) >> RCC_CFGR_PPRE2_Pos;
    return SystemCoreClock / k_ppre_divs[ppre2 & 7u];
}

/**
 * Validate the config completely (NULL, baud, pin handles, af).
 * Mirrored in fake/uart_fake.c (keep in sync).
 */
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

    /* Derive the baud divider before touching anything (16x oversampling:
     * BRR = f_CK / baud, valid for 16 <= divider <= 65535). */
    const uint32_t div = uart_pclk2_hz() / cfg->baud;
    if (div < 16u || div > 65535u) {
        return WS_UART_BAD_CONFIG;
    }

    /* Pins through gpio.h — the only sanctioned path (like gpio → rcc). */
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

    /* USART1 clock enable (this file's own registers — no duplicate of the
     * GPIO clock enable, which stays with rcc.h). Read-back lets the clock
     * take effect before the USART registers are touched. */
    RCC->APB2ENR |= RCC_APB2ENR_USART1EN;
    {
        volatile uint32_t unused = RCC->APB2ENR;
        (void)unused;
    }

    /* Program the peripheral: 8N1, TX+RX on, no flow control. */
    USART1->CR1 = 0u;
    USART1->CR2 = 0u;
    USART1->CR3 = 0u;
    USART1->BRR = div;
    USART1->CR1 = USART_CR1_UE | USART_CR1_TE | USART_CR1_RE;

    return WS_UART_OK;
}

size_t ws_uart_write(const uint8_t *buf, size_t len)
{
    if (buf == NULL) {
        return 0u;
    }

    size_t written = 0u;
    while (written < len) {
        /* Block until the transmit data register is empty (the only wait). */
        while ((USART1->ISR & USART_ISR_TXE) == 0u) {
            /* busy-wait */
        }
        USART1->TDR = (uint32_t)buf[written];
        ++written;
    }
    return written;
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
    if ((USART1->ISR & USART_ISR_RXNE) == 0u) {
        return false; /* WS_UART_NO_DATA — non-blocking */
    }
    *out = (uint8_t)(USART1->RDR & USART_RDR_RDR_Msk);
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
