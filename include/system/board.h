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
} ws_board_err_t;
WS_ERROR_TYPE(ws_board_err_t, ws_board_error_t);

/** @brief Initialize board clocks, monotonic timebase, diagnostic console, and default-OFF SSR. */
ws_board_error_t ws_board_init(void);

/** @brief Write a NUL-terminated diagnostic string to the board console. */
ws_board_error_t ws_board_console_write(const char *msg);

/** @brief Monotonic microseconds since boot (delegates to HAL timebase). */
uint64_t ws_board_time_us(void);

/** @brief Blocking millisecond delay (delegates to HAL timebase). */
void ws_board_delay_ms(uint32_t ms);

/**
 * @brief Drive the SSR control pin (PI2 -> BC547B -> D2410PG).
 *
 * Defaults to false (OFF) during ws_board_init(). Calling with false is always
 * safe even before ws_board_init() completes.
 */
void ws_board_ssr_set(bool on);

/** @brief Return the last commanded SSR output state (false = OFF). */
bool ws_board_ssr_is_on(void);

#ifdef __cplusplus
}
#endif

#endif /* WS_BOARD_H */
