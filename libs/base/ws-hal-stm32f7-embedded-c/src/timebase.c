/**
 * @file timebase.c
 * @brief ws-hal-stm32f7 TIMEBASE — TARGET implementation over CMSIS SysTick.
 *
 * REGISTER ACCESS LIVES ONLY HERE (and in rcc.c/gpio.c/uart.c). SysTick runs
 * at 1 kHz (1 ms reload) with its exception enabled; `SysTick_Handler` — owned
 * by this file, do not define another — accumulates the millisecond count,
 * and the microseconds inside the current millisecond are derived from the
 * down-counter. `sysclk_hz` must be an exact multiple of 1 MHz, so both the
 * reload value and the cycle→microsecond derivation are exact (see README
 * "Quirks").
 *
 * Validation happens completely before anything is written: an invalid config
 * is refused loudly and never half-configures.
 *
 * @note VERIFY: the register values are written against STM32F746 CMSIS
 *       headers; the SysTick specifics get checked against the datasheet (in
 *       the shared docs store) during the pin-map verification task.
 */

#if !defined(STM32F746xx)
#error "ws-hal-stm32f7 target build requires the device macro STM32F746xx"
#endif

#include "stm32f746xx.h"

#include <stddef.h>

#include <ws/hal/stm32f7/timebase.h>

/* Provisional frequency limit — VERIFY against DS10912/RM0385 (mirrors rcc.c). */
#define WS_TIMEBASE_SYSCLK_MAX_HZ (216000000UL)

/* SysTick tick rate: 1 kHz (1 ms reload), the interrupt accrues s_tick_ms. */
#define WS_TIMEBASE_TICK_HZ 1000u

static volatile uint32_t s_tick_ms;  /* whole milliseconds since init */
static uint32_t s_load;              /* SysTick reload (cycles per ms - 1) */
/* Safe default (1) so a pre-init read degrades to 0 µs instead of dividing
 * by zero — there is still no use-before-init tracking (README "Quirks"). */
static uint32_t s_cycles_per_us = 1u;

/**
 * Validate the config completely (NULL, non-zero, <= 216 MHz, multiple of
 * 1 MHz). Mirrored in fake/timebase_fake.c (keep in sync).
 */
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
    /* Validate everything first — refuse loudly, never half-configure. */
    ws_timebase_error_t err = check_cfg(cfg);
    if (err != WS_TIMEBASE_OK) {
        return err;
    }

    /* Derive reload and conversion from the config frequency (sysclk is a
     * multiple of 1 MHz, so /1000 and /1000000 are exact). The 24-bit
     * SysTick reload holds up to 16.7 MHz per ms — far above the cap. */
    s_cycles_per_us = cfg->sysclk_hz / 1000000u;
    s_load = (cfg->sysclk_hz / WS_TIMEBASE_TICK_HZ) - 1u;
    s_tick_ms = 0u;

    /* Program SysTick: processor clock, exception on, restart from zero. */
    SysTick->LOAD = s_load & SysTick_LOAD_RELOAD_Msk;
    SysTick->VAL = 0u;
    SysTick->CTRL = SysTick_CTRL_CLKSOURCE_Msk | SysTick_CTRL_TICKINT_Msk |
                    SysTick_CTRL_ENABLE_Msk;

    return WS_TIMEBASE_OK;
}

/* Owned by this file (overrides the startup's weak Default_Handler alias). */
void SysTick_Handler(void)
{
    ++s_tick_ms;
}

uint64_t ws_time_us(void)
{
    /* Consistent snapshot: if the tick advanced mid-read, read again. */
    uint32_t ms;
    uint32_t cycles;
    do {
        ms = s_tick_ms;
        const uint32_t val = SysTick->VAL; /* down-counter */
        cycles = s_load - val;             /* cycles elapsed since reload */
    } while (ms != s_tick_ms);

    return ((uint64_t)ms * 1000u) + (cycles / s_cycles_per_us);
}

void ws_time_delay_us(uint32_t us)
{
    const uint64_t start = ws_time_us();
    while ((ws_time_us() - start) < (uint64_t)us) {
        /* busy-wait on the timebase */
    }
}

void ws_time_delay_ms(uint32_t ms)
{
    /* 64-bit scaling: ms = 0..2^32-1 never overflows the total. */
    const uint64_t start = ws_time_us();
    const uint64_t total = (uint64_t)ms * 1000u;
    while ((ws_time_us() - start) < total) {
        /* busy-wait on the timebase */
    }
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
