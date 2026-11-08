/**
 * @file timebase_fake.c
 * @brief ws-hal-stm32f7 TIMEBASE — HOST FAKE (same public API + test seams).
 *
 * Implements the exact public API of <ws/hal/stm32f7/timebase.h> on the host —
 * no registers, no hardware — plus the TEST SEAMS declared under
 * WS_HAL_STM32F7_HOST_FAKE: a STEERABLE clock (`ws_timebase_fake_set_us` /
 * `ws_timebase_fake_advance_us`) so time-dependent behavior is tested
 * deterministically.
 *
 * Delays CONSUME fake time: `ws_time_delay_us()` / `ws_time_delay_ms()`
 * advance the fake clock by exactly the requested amount — the same contract
 * the target satisfies by busy-waiting.
 *
 * Validation is mirrored from src/timebase.c (kept in sync) so the fake
 * accepts exactly what the target accepts; a successful `ws_timebase_init()`
 * restarts the clock at 0 µs, exactly like the target.
 */

#include <stddef.h>

#include <ws/hal/stm32f7/timebase.h>

/* Provisional frequency limit — VERIFY against DS10912/RM0385 (mirrors src/timebase.c). */
#define WS_TIMEBASE_SYSCLK_MAX_HZ (216000000UL)

/* Fake backing state — the steerable clock. */
static uint64_t s_now_us;

/** Mirrors src/timebase.c check_cfg() — keep in sync. */
static ws_timebase_error_t check_cfg(const ws_timebase_cfg_t *cfg)
{
    if (cfg == NULL) {
        return WS_TIMEBASE_BAD_CONFIG;
    }
    if (cfg->sysclk_hz == 0u || cfg->sysclk_hz > WS_TIMEBASE_SYSCLK_MAX_HZ) {
        return WS_TIMEBASE_BAD_CONFIG;
    }
    if ((cfg->sysclk_hz % 1000000u) != 0u) {
        return WS_TIMEBASE_BAD_CONFIG;
    }
    return WS_TIMEBASE_OK;
}

ws_timebase_error_t ws_timebase_init(const ws_timebase_cfg_t *cfg)
{
    /* Validate first — refuse loudly, never half-configure. */
    ws_timebase_error_t err = check_cfg(cfg);
    if (err != WS_TIMEBASE_OK) {
        return err;
    }

    /* A successful init restarts the clock at 0 µs (mirrors the target). */
    s_now_us = 0u;
    return WS_TIMEBASE_OK;
}

uint64_t ws_time_us(void)
{
    return s_now_us;
}

void ws_time_delay_us(uint32_t us)
{
    s_now_us += (uint64_t)us;
}

void ws_time_delay_ms(uint32_t ms)
{
    /* 64-bit scaling: ms = 0..2^32-1 never overflows the total. */
    s_now_us += (uint64_t)ms * 1000u;
}

const char *ws_timebase_error_message(ws_timebase_error_t err)
{
    switch (err) {
    case WS_TIMEBASE_OK:
        return "timebase: ok";
    case WS_TIMEBASE_BAD_CONFIG:
        return "timebase: bad config (NULL, zero/over-limit sysclk_hz, or not a multiple of 1 MHz)";
    default:
        return "timebase: unknown error";
    }
}

/* ------------------------------ TEST SEAMS ------------------------------ */

void ws_timebase_fake_reset(void)
{
    s_now_us = 0u;
}

void ws_timebase_fake_set_us(uint64_t us)
{
    s_now_us = us;
}

void ws_timebase_fake_advance_us(uint64_t us)
{
    s_now_us += us;
}
