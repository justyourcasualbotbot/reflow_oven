/**
 * @file board_safety.h
 * @brief Board-private hook that ties the shared safety support into ws_board_init().
 */
#ifndef WS_BOARD_SAFETY_H
#define WS_BOARD_SAFETY_H

#include <board.h>

/** @brief Record the reset cause and configure the SSR pin as a LOW output. */
ws_board_error_t ws_board_safety_init(void);

#endif /* WS_BOARD_SAFETY_H */
