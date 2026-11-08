/*
 * src/app/app_main.c — hidden implementation of the application entry.
 *
 * Hello path:
 *   - host:   prints one line on stdout (APP_CFG_CONSOLE_ENABLE).
 *   - target: boots the ws-hal timebase + UART console (USART1 on the
 *     ST-Link virtual COM port) and prints one line through the console seam.
 *
 * The console formatting seam (tiny printf/str) lands in a later lib; this
 * path prints through the byte/string write surface it will sit on
 * (`ws_uart_write_str`).
 */

#include "app_cfg.h"

#if defined(REFLOW_PLATFORM_HOST)
#include <stdio.h>
#else
#include <ws/hal/stm32f7/timebase.h>
#include <ws/hal/stm32f7/uart.h>

/* CONFIG — const tables, designated initializers (ws-hal pattern). */
static const ws_timebase_cfg_t k_timebase_cfg = {
    .sysclk_hz = 216000000u,
};

static const ws_uart_cfg_t k_uart_cfg = {
    .baud = 115200u,
    .tx_pin = { .port = WS_GPIO_PORT_A, .pin = 9 },
    .rx_pin = { .port = WS_GPIO_PORT_B, .pin = 7 },
    .af = 7,
};
#endif

void app_main(void)
{
#if defined(REFLOW_PLATFORM_HOST) && APP_CFG_CONSOLE_ENABLE
    printf("reflow_oven: hello world\n");
#elif !defined(REFLOW_PLATFORM_HOST) && APP_CFG_CONSOLE_ENABLE
    /* INIT — timebase first (everything trusts it), then the console. */
    if (ws_timebase_init(&k_timebase_cfg) != WS_TIMEBASE_OK) {
        return;
    }
    if (ws_uart_init(&k_uart_cfg) != WS_UART_OK) {
        return;
    }

    /* INTERFACE — one line through the console seam. */
    (void)ws_uart_write_str("reflow_oven: hello world\n");
#else
    /* Console disabled (APP_CFG_CONSOLE_ENABLE == 0) — nothing to print. */
#endif
}
