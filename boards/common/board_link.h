/**
 * @file board_link.h
 * @brief The console UART as a two-way link (shared by both boards, private to ws_board).
 */
#ifndef WS_BOARD_LINK_H
#define WS_BOARD_LINK_H

#include <board.h>
#include <ws/hal/stm32f7/uart.h>

/** @brief Switch @p uart, already initialized, to interrupt-driven reception and sending. */
ws_board_error_t ws_board_link_init(ws_uart_t *uart);

#endif /* WS_BOARD_LINK_H */
