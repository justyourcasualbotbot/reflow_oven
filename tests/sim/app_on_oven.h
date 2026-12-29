/**
 * @file app_on_oven.h
 * @brief Put the real application on a simulated oven: SPI frames in, the SSR pin out. Host only.
 */
#ifndef WS_APP_ON_OVEN_H
#define WS_APP_ON_OVEN_H

#include <stdbool.h>
#include <stdint.h>

#include <app_cfg.h>
#include <board.h>
#include <board_pins.h>
#include <user_api.h>
#include <ws/hal/stm32f7/gpio.h>
#include <ws/hal/stm32f7/iwdg.h>
#include <ws/hal/stm32f7/rcc.h>
#include <ws/hal/stm32f7/spi.h>
#include <ws/hal/stm32f7/system.h>
#include <ws/hal/stm32f7/timebase.h>
#include <ws/hal/stm32f7/timer.h>
#include <ws/hal/stm32f7/uart.h>

#include "oven_plant.h"

typedef struct {
    oven_plant_t oven;
    bool probe_open; /**< Broken wire. */
    bool probe_fell_out; /**< Reads the room instead of the oven. */
    uint32_t ssr_on_ms; /**< How long the SSR pin has been ON. */
} app_on_oven_t;

static inline void app_on_oven_reset(app_on_oven_t *sim)
{
    ws_rcc_fake_reset();
    ws_gpio_fake_reset();
    ws_timebase_fake_reset();
    ws_timer_fake_reset();
    ws_uart_fake_reset();
    ws_spi_fake_reset();
    ws_iwdg_fake_reset();
    ws_system_fake_reset();
    *sim = (app_on_oven_t){ .oven = oven_plant_typical() };
}

/** Let time pass in 20 ms slots: the heater interrupt runs and the oven follows the SSR pin. */
static inline void app_on_oven_pass_time(app_on_oven_t *sim, uint32_t ms)
{
    const uint32_t tick_ms = WS_CFG_HEATER_TICK_MS;
    for (uint32_t t = 0u; t < ms; t += tick_ms) {
        ws_timebase_fake_advance_us((uint64_t)tick_ms * UINT64_C(1000));
        ws_timer_fake_advance_us((uint64_t)tick_ms * UINT64_C(1000));
        const bool on = ws_board_ssr_is_on();
        sim->ssr_on_ms += on ? tick_ms : 0u;
        oven_plant_step(&sim->oven, on ? 1.0f : 0.0f, (float)tick_ms / 1000.0f);
    }
}

/** One turn of the main loop, as on the target. */
static inline void app_on_oven_turn(app_on_oven_t *sim)
{
    const int32_t temp = sim->probe_fell_out ? 2500 : oven_plant_reading_centi_c(&sim->oven);
    uint32_t frame = (((uint32_t)(temp / 25) & 0x3FFFu) << 18) | (400u << 4); /* cold end 25 C */
    if (sim->probe_open) {
        frame |= (1u << 16) | 1u;
    }
    const uint8_t b[4] = { (uint8_t)(frame >> 24), (uint8_t)(frame >> 16), (uint8_t)(frame >> 8),
                           (uint8_t)frame };
    ws_spi_fake_queue_rx(WS_BOARD_MAX31855_SPI, b, sizeof(b));
    ws_app_step();
    app_on_oven_pass_time(sim, WS_CFG_TEMP_SAMPLE_PERIOD_MS);
}

static inline void app_on_oven_press_button(bool down)
{
    ws_gpio_fake_inject_read(WS_BOARD_ABORT_PORT, WS_BOARD_ABORT_PIN, down);
}

#endif /* WS_APP_ON_OVEN_H */
