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
#include <stddef.h>
#include <stdint.h>

#include <ws/error/error.h>
#include <ws/io/spi.h>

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
    WS_BOARD_HEATER_TICK_FAILED,
    WS_BOARD_WATCHDOG_FAILED,
    WS_BOARD_THERMOCOUPLE_SPI_FAILED,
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

/**
 * @brief Take up to @p cap bytes that arrived on the console line. Never waits.
 *
 * An interrupt stores them, so nothing is lost as long as this is called about every 170 ms.
 */
size_t ws_board_link_read(uint8_t *buf, size_t cap);

/** @brief Queue bytes for the console line. Never waits; false (and nothing sent) if it is full. */
bool ws_board_link_send(const uint8_t *buf, size_t len);

/** @brief How often received data was lost since the last call. */
uint32_t ws_board_link_take_lost(void);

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

/** @brief Read the SSR control pin itself (false = OFF, or before ws_board_init()). */
bool ws_board_ssr_is_on(void);

/**
 * @brief Configure the timer that drives the heater window (left stopped).
 *
 * @p tick runs in interrupt context every @p period_ms once ws_board_heater_tick_start() is
 * called. The start/stop signatures match the heater_output tick hooks (ctx is unused).
 */
ws_board_error_t ws_board_heater_tick_init(uint32_t period_ms, void (*tick)(void *ctx), void *ctx);
bool ws_board_heater_tick_start(void *ctx);
void ws_board_heater_tick_stop(void *ctx);

/** @brief Nestable interrupt mask; the critical section for the bus and the heater driver. */
uint32_t ws_board_irq_save(void);
void ws_board_irq_restore(uint32_t state);

/**
 * @brief Start the hardware watchdog. It cannot be stopped again until the next reset.
 *
 * When it expires the MCU resets and the SSR pin returns to Hi-Z, which the external
 * pull-down holds OFF. Feed it only after sensing and safety have both run.
 */
ws_board_error_t ws_board_watchdog_start(uint32_t timeout_ms);
void ws_board_watchdog_feed(void);

/** @brief Set up the SPI bus and chip select wired to the MAX31855 and describe it in @p out. */
ws_board_error_t ws_board_thermocouple_spi_init(ws_io_spi_device_t *out);

/** @brief Why the MCU last reset, as a static string for the boot banner. */
const char *ws_board_reset_cause(void);

#if defined(REFLOW_FAULT_DRILL)
/**
 * @brief Bench-only proof that a hang and a CPU fault both switch the SSR OFF.
 *
 * Call after ws_board_watchdog_start(). Turns the SSR ON and hangs; after the watchdog reset it
 * turns the SSR ON and faults; after that reset it reports completion and returns. Only the
 * `target-drill` preset compiles it. NEVER run it with mains connected.
 */
void ws_board_fault_drill(void);
#endif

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
