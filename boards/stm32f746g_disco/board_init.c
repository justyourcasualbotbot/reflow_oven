/**
 * @file board_init.c
 * @brief STM32F746G-DISCO board startup (isolated CMake target `ws_board`).
 *
 * Owns all boot-time HAL calls (RCC 25 MHz HSE bypass -> 216 MHz, TIM2 1 MHz
 * monotonic timebase, USART1 ST-Link VCP PA9/PB7 AF7 @ 115200). Compiled with
 * PRIVATE HAL include paths so app_api.c stays physically HAL-free.
 */
#include <app_cfg.h>
#include <board.h>

#include <ws/hal/stm32f7/rcc.h>
#include <ws/hal/stm32f7/timebase.h>
#include <ws/hal/stm32f7/uart.h>

#if defined(REFLOW_PLATFORM_HOST)
#include <stdio.h>
#endif

static const ws_rcc_cfg_t k_rcc_cfg = {
    .hse_hz = 25000000u, /* UM1907 X2 active 25 MHz oscillator on PH0/OSC_IN */
    .hse_bypass = true,
    .sysclk_hz = 216000000u,
    .apb1_hz = 54000000u,
    .apb2_hz = 108000000u,
};

static const ws_timebase_cfg_t k_timebase_cfg = {
    .tim_clk_hz = 0u, /* auto-query ws_rcc_apb1_tim_hz() -> 108 MHz */
};

static const ws_uart_cfg_t k_console_cfg = {
    .instance = WS_UART_1,
    .baud = 115200u,
    .tx_pin = { .port = WS_GPIO_PORT_A, .pin = 9u },
    .rx_pin = { .port = WS_GPIO_PORT_B, .pin = 7u },
    .af = 7u,
};

static ws_uart_t s_console;

ws_board_error_t ws_board_init(void)
{
    if (WS_FAILED(ws_rcc_init(&k_rcc_cfg))) {
        return WS_ERR(ws_board_error_t, WS_BOARD_CLOCK_INIT_FAILED, WS_SEVERITY_FATAL,
                      "RCC 216 MHz init failed", "ws_board.init");
    }
    if (WS_FAILED(ws_timebase_init(&k_timebase_cfg))) {
        return WS_ERR(ws_board_error_t, WS_BOARD_TIMEBASE_INIT_FAILED, WS_SEVERITY_FATAL,
                      "TIM2 timebase init failed", "ws_board.init");
    }
    if (WS_FAILED(ws_uart_init(&s_console, &k_console_cfg))) {
        return WS_ERR(ws_board_error_t, WS_BOARD_CONSOLE_INIT_FAILED, WS_SEVERITY_FATAL,
                      "USART1 VCP init failed", "ws_board.init");
    }
    return WS_ERR_OK(ws_board_error_t);
}

ws_board_error_t ws_board_console_write(const char *msg)
{
    if (msg == NULL) {
        return WS_ERR(ws_board_error_t, WS_BOARD_CONSOLE_WRITE_FAILED, WS_SEVERITY_RECOVERABLE,
                      "NULL console message", "ws_board.console_write");
    }

    size_t written = 0u;
    if (WS_FAILED(ws_uart_write_str(&s_console, msg, WS_CFG_CONSOLE_TIMEOUT_MS, &written))) {
        return WS_ERR(ws_board_error_t, WS_BOARD_CONSOLE_WRITE_FAILED, WS_SEVERITY_DEGRADED,
                      "USART1 console write failed/timed out", "ws_board.console_write");
    }
#if defined(REFLOW_PLATFORM_HOST)
    (void)fputs(msg, stdout);
#endif
    return WS_ERR_OK(ws_board_error_t);
}

uint64_t ws_board_time_us(void)
{
    return ws_time_us();
}

void ws_board_delay_ms(uint32_t ms)
{
    ws_time_delay_ms(ms);
}
