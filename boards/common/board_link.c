/**
 * @file board_link.c
 * @brief The console UART as a two-way link (shared by both boards).
 */
#include <board_link.h>

/* 115200 baud delivers 11.5 bytes per ms, and a turn of the main loop takes 100 ms or a bit more.
 */
static uint8_t s_rx[2048];
static uint8_t s_tx[1024];
static ws_uart_t *s_uart = NULL;

ws_board_error_t ws_board_link_init(ws_uart_t *uart)
{
    const ws_uart_buffers_t buffers = {
        .rx_buf = s_rx,
        .rx_size = sizeof(s_rx),
        .tx_buf = s_tx,
        .tx_size = sizeof(s_tx),
    };
    s_uart = NULL;
    if (WS_FAILED(ws_uart_start_buffered(uart, &buffers))) {
        return WS_ERR(ws_board_error_t, WS_BOARD_CONSOLE_INIT_FAILED, WS_SEVERITY_FATAL,
                      "console UART buffering failed", "ws_board.link_init");
    }
    s_uart = uart;
    return WS_ERR_OK(ws_board_error_t);
}

size_t ws_board_link_read(uint8_t *buf, size_t cap)
{
    return (s_uart != NULL) ? ws_uart_read(s_uart, buf, cap) : 0u;
}

bool ws_board_link_send(const uint8_t *buf, size_t len)
{
    return s_uart != NULL && WS_OK(ws_uart_send(s_uart, buf, len));
}

uint32_t ws_board_link_take_lost(void)
{
    return (s_uart != NULL) ? ws_uart_take_rx_lost(s_uart) : 0u;
}
