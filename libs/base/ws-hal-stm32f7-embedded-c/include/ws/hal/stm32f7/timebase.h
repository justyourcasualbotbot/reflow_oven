/**
 * @file timebase.h
 * @brief ws-hal-stm32f7 TIMEBASE — microseconds since boot + delays (time as CONFIG).
 *
 * Part of `ws-hal-stm32f7-embedded-c`, the family's HAL base library for the
 * STM32F7 family. The timebase is the timing source EVERY system trusts:
 * one microsecond counter since boot and blocking delays. This is the ONLY
 * layer allowed to touch the timer registers, and only from its own `src/`
 * implementation over CMSIS register definitions (SysTick on target).
 *
 * Usage model — config → init → interface:
 *
 *   1. State the CPU clock in a const config table
 *      (`ws_timebase_cfg_t`, e.g. `k_timebase_cfg`) — never registers,
 *      never reload values.
 *   2. Call `ws_timebase_init()` — the library derives and programs SysTick.
 *   3. Read time with `ws_time_us()` and wait with `ws_time_delay_us()` /
 *      `ws_time_delay_ms()` — no other timing source anywhere.
 *
 * On the host the fake clock is STEERABLE (`ws_timebase_fake_set_us()` /
 * `ws_timebase_fake_advance_us()`), so time-dependent behavior is tested
 * deterministically — and delays CONSUME fake time, exactly like they consume
 * real time on target.
 *
 * Errors are typed values (`ws_timebase_error_t`); messages are static string
 * literals — never copied, never heap.
 *
 * @note VERIFY: the register values are written against STM32F746 CMSIS
 *       headers; the SysTick specifics get checked against the datasheet (in
 *       the shared docs store) during the pin-map verification task.
 */

#ifndef WS_WS_HAL_STM32F7_TIMEBASE_H
#define WS_WS_HAL_STM32F7_TIMEBASE_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief TIMEBASE error codes. `WS_TIMEBASE_OK` is always 0; every failure is
 *        a specific, non-zero typed value.
 */
typedef enum {
    WS_TIMEBASE_OK = 0,       /**< Success. */
    WS_TIMEBASE_BAD_CONFIG,   /**< Invalid config: NULL cfg, zero/over-limit
                                   sysclk_hz, or sysclk_hz not an exact
                                   multiple of 1 MHz. */
} ws_timebase_err_t;

/** @brief The error-value type returned by every ws_timebase_* function. */
typedef ws_timebase_err_t ws_timebase_error_t;

/**
 * @brief TIMEBASE configuration — the CPU clock CONFIG FREQUENCY only.
 *
 * The user states the clock SysTick runs at; the library derives the reload
 * value and the cycle→microsecond conversion from it. `sysclk_hz` must be an
 * exact multiple of 1 MHz so the microsecond derivation is exact (see README
 * "Quirks").
 */
typedef struct {
    uint32_t sysclk_hz;  /**< CPU clock (HCLK = SYSCLK) in Hz, exact multiple
                              of 1 MHz (0 < f <= 216 MHz, provisional —
                              VERIFY against DS10912/RM0385). */
} ws_timebase_cfg_t;

/**
 * @brief Initialize the timebase from a CONFIG FREQUENCY and start counting.
 *
 * Validates the config completely first; on error returns without touching
 * anything — never half-configures. On success the timebase restarts at
 * zero (microseconds since this call).
 *
 * @param cfg  const config table (designated initializers, e.g. `k_timebase_cfg`).
 * @return WS_TIMEBASE_OK, or WS_TIMEBASE_BAD_CONFIG (NULL cfg, zero/over-limit
 *         sysclk_hz, or not a multiple of 1 MHz).
 */
ws_timebase_error_t ws_timebase_init(const ws_timebase_cfg_t *cfg);

/**
 * @brief Microseconds since boot (monotonic, 64-bit — no practical wrap).
 *
 * The one clock every system reads. Stable within ±1 µs across a tick
 * boundary (the read is a consistent snapshot of the counter and the tick).
 */
uint64_t ws_time_us(void);

/**
 * @brief Busy-wait for @p us microseconds.
 * @param us  duration in microseconds (0 returns immediately).
 */
void ws_time_delay_us(uint32_t us);

/**
 * @brief Busy-wait for @p ms milliseconds (no 32-bit overflow: ms is scaled
 *        in 64-bit).
 * @param ms  duration in milliseconds (0 returns immediately).
 */
void ws_time_delay_ms(uint32_t ms);

/**
 * @brief Human-readable message for a TIMEBASE error value.
 * @return a static string literal — never copied, never heap.
 */
const char *ws_timebase_error_message(ws_timebase_error_t err);

/*
 * TEST SEAMS — host fake build only (compiled when WS_HAL_STM32F7_HOST_FAKE is
 * defined by the fake library target). Declared here so the seam surface has a
 * single source of truth inside the fixed file surface; target builds never
 * see these declarations.
 */
#if defined(WS_HAL_STM32F7_HOST_FAKE)

/** @brief Reset the fake clock to 0 µs. */
void ws_timebase_fake_reset(void);

/** @brief Set the fake clock to exactly @p us microseconds since boot. */
void ws_timebase_fake_set_us(uint64_t us);

/** @brief Advance the fake clock by @p us microseconds. */
void ws_timebase_fake_advance_us(uint64_t us);

#endif /* WS_HAL_STM32F7_HOST_FAKE */

#ifdef __cplusplus
}
#endif

#endif /* WS_WS_HAL_STM32F7_TIMEBASE_H */
