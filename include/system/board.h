/**
 * @file board.h
 * @brief Boot-only board startup contract (embedded_c_tech_spec.md §5.2, §8.2).
 *
 * Implemented in boards/<board>/board_init.c inside the isolated CMake target
 * `ws_board` so src/app/app_api.c stays physically HAL-free.
 */
#ifndef WS_BOARD_H
#define WS_BOARD_H

#include <stdbool.h>
#include <stdint.h>

#include <ws/error/error.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    WS_BOARD_OK = 0,
    WS_BOARD_CLOCK_INIT_FAILED,
    WS_BOARD_TIMEBASE_INIT_FAILED,
    WS_BOARD_CONSOLE_INIT_FAILED,
    WS_BOARD_CONSOLE_WRITE_FAILED,
    WS_BOARD_SSR_INIT_FAILED,
    WS_BOARD_IO_INIT_FAILED,
} ws_board_err_t;
WS_ERROR_TYPE(ws_board_err_t, ws_board_error_t);

typedef enum {
    WS_BOARD_LED_STATUS = 0, /**< LD1 green (heartbeat / run active). */
    WS_BOARD_LED_LINK, /**< LD2 blue (host link / telemetry). */
    WS_BOARD_LED_FAULT, /**< LD3 red (safety fault / LINK_LOST alert). */
} ws_board_led_t;

/** @brief Return the active compile-time board name (e.g. "NUCLEO-F767ZI"). */
const char *ws_board_name(void);

/** @brief Initialize board clocks, default-OFF SSR, LEDs/abort button, timebase, and console. */
ws_board_error_t ws_board_init(void);

/** @brief Write a NUL-terminated diagnostic string to the board console. */
ws_board_error_t ws_board_console_write(const char *msg);

/** @brief Monotonic microseconds since boot (delegates to HAL timebase). */
uint64_t ws_board_time_us(void);

/** @brief Blocking millisecond delay (delegates to HAL timebase). */
void ws_board_delay_ms(uint32_t ms);

/**
 * @brief Drive the SSR control pin (PF12 on NUCLEO-F767ZI, PI2 on STM32F746G-DISCO).
 *
 * Defaults to false (OFF) during ws_board_init(). Calling with false is always
 * safe even before ws_board_init() completes.
 */
void ws_board_ssr_set(bool on);

/** @brief Return the last commanded SSR output state (false = OFF). */
bool ws_board_ssr_is_on(void);

/**
 * @brief Drive an on-board status LED (safe no-op if the active board lacks that LED).
 */
void ws_board_led_set(ws_board_led_t led, bool on);

/**
 * @brief Read the on-board physical abort button B1 (true = pressed).
 *
 * Returns false if ws_board_init() has not succeeded yet.
 */
bool ws_board_abort_button_pressed(void);

#ifdef __cplusplus
}
#endif

#endif /* WS_BOARD_H */
