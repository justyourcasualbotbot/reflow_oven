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
    bool probe_short; /**< Wire touches ground. */
    bool sensor_dead; /**< Every SPI transfer fails. */
    bool noise_once; /**< The next reading is 65 C too high. */
    bool spi_error_once; /**< The next SPI transfer fails. */
    bool heater_stuck_on; /**< Welded SSR: heats whatever the pin says. */
    float push_c_per_s; /**< Extra heat from nowhere, until the oven reaches push_until_c. */
    float push_until_c;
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
        const float dt_s = (float)tick_ms / 1000.0f;
        oven_plant_step(&sim->oven, (on || sim->heater_stuck_on) ? 1.0f : 0.0f, dt_s);
        if (sim->push_c_per_s > 0.0f && sim->oven.chamber_c < sim->push_until_c) {
            sim->oven.chamber_c += sim->push_c_per_s * dt_s;
            sim->oven.element_c += sim->push_c_per_s * dt_s;
        }
    }
}

/** One turn of the main loop, as on the target. */
static inline void app_on_oven_turn(app_on_oven_t *sim)
{
    int32_t temp = sim->probe_fell_out ? 2500 : oven_plant_reading_centi_c(&sim->oven);
    temp += sim->noise_once ? 6500 : 0;
    uint32_t frame = (((uint32_t)(temp / 25) & 0x3FFFu) << 18) | (400u << 4); /* cold end 25 C */
    if (sim->probe_open) {
        frame |= (1u << 16) | 1u;
    }
    if (sim->probe_short) {
        frame |= (1u << 16) | 2u;
    }
    const uint8_t b[4] = { (uint8_t)(frame >> 24), (uint8_t)(frame >> 16), (uint8_t)(frame >> 8),
                           (uint8_t)frame };
    const bool spi_fails = sim->sensor_dead || sim->spi_error_once;
    ws_spi_fake_set_bus_error(WS_BOARD_MAX31855_SPI, spi_fails);
    if (!spi_fails) {
        ws_spi_fake_queue_rx(WS_BOARD_MAX31855_SPI, b, sizeof(b));
    }
    sim->noise_once = false;
    sim->spi_error_once = false;
    ws_app_step();
    app_on_oven_pass_time(sim, WS_CFG_TEMP_SAMPLE_PERIOD_MS);
}

static inline void app_on_oven_press_button(bool down)
{
    ws_gpio_fake_inject_read(WS_BOARD_ABORT_PORT, WS_BOARD_ABORT_PIN, down);
}

#endif /* WS_APP_ON_OVEN_H */
