/**
 * @file heater_output.c
 * @brief Zero-crossing SSR time-proportional windowed heater output driver (P3.S1.T1).
 *
 * Compiled inside `reflow_drivers` with PRIVATE access to ws-hal-stm32f7 and
 * the active board's `board_pins.h`:
 *   - Hardware timer: WS_TIMER_6 (TIM6 on APB1 = 108 MHz -> exact 20.000 ms tick, zero drift)
 *   - SSR control pin: WS_BOARD_SSR_PORT / WS_BOARD_SSR_PIN
 *     (PF12 on NUCLEO-F767ZI, PI2 on STM32F746G-DISCO)
 */
#include <stdatomic.h>
#include <stddef.h>

#include <app_cfg.h>
#include <board_pins.h>
#include <heater_output.h>
#include <ws/hal/stm32f7/gpio.h>
#include <ws/hal/stm32f7/timer.h>

static ws_gpio_t s_ssr_pin = {
    .port = WS_BOARD_SSR_PORT,
    .pin = WS_BOARD_SSR_PIN,
};
static bool s_ssr_hw_ready = false;

static ws_timer_t s_hw_timer;
static ws_heater_output_t *s_hw_timer_owner = NULL;

static void s_write_ssr(const ws_heater_output_t *out, bool on)
{
    if (out != NULL && out->cfg.write_ssr != NULL) {
        out->cfg.write_ssr(out->cfg.write_ssr_ctx, on);
        return;
    }
    if (s_ssr_hw_ready) {
        (void)ws_gpio_write(&s_ssr_pin, on);
    }
}

static void s_decrement_min_off(ws_heater_output_t *out)
{
    const uint32_t rem = out->min_off_remaining_ms;
    const uint32_t step = out->cfg.tick_ms;
    out->min_off_remaining_ms = (rem > step) ? (rem - step) : 0u;
}

static uint32_t s_compute_window_on_ms(const ws_heater_output_t *out, uint16_t duty_permille)
{
    if (duty_permille == 0u) {
        return 0u;
    }
    if (duty_permille >= WS_HEATER_DUTY_MAX_PERMILLE) {
        return out->cfg.window_ms;
    }

    const uint32_t total_ticks = out->cfg.window_ms / out->cfg.tick_ms;
    const uint64_t rounded_ticks =
        (((uint64_t)total_ticks * (uint64_t)duty_permille) + 500ULL) / 1000ULL;
    uint32_t on_ms = (uint32_t)rounded_ticks * out->cfg.tick_ms;

    if (on_ms < out->cfg.min_on_ms) {
        return 0u;
    }
    if (on_ms > out->max_nonfull_on_ms) {
        on_ms = out->max_nonfull_on_ms;
    }
    return on_ms;
}

static bool s_validate_cfg(const ws_heater_output_cfg_t *cfg, uint32_t *out_max_nonfull_on_ms)
{
    if (cfg == NULL || out_max_nonfull_on_ms == NULL) {
        return false;
    }
    if (cfg->window_ms == 0u || cfg->tick_ms == 0u) {
        return false;
    }
    if (cfg->tick_ms > (UINT32_MAX / 1000u)) {
        return false;
    }
    if ((cfg->window_ms % cfg->tick_ms) != 0u) {
        return false;
    }

    const uint32_t total_ticks = cfg->window_ms / cfg->tick_ms;
    if (total_ticks < 2u) {
        return false;
    }

    if (cfg->min_off_ms >= cfg->window_ms || cfg->min_on_ms >= cfg->window_ms) {
        return false;
    }

    const uint32_t min_off_ticks =
        (cfg->min_off_ms == 0u) ? 0u : ((cfg->min_off_ms + cfg->tick_ms - 1u) / cfg->tick_ms);
    const uint32_t min_on_ticks =
        (cfg->min_on_ms == 0u) ? 0u : ((cfg->min_on_ms + cfg->tick_ms - 1u) / cfg->tick_ms);

    if (min_off_ticks >= total_ticks || min_on_ticks >= total_ticks) {
        return false;
    }
    if (((uint64_t)min_on_ticks + (uint64_t)min_off_ticks) > (uint64_t)total_ticks) {
        return false;
    }

    *out_max_nonfull_on_ms = (total_ticks - min_off_ticks) * cfg->tick_ms;
    return true;
}

static void s_timer_isr_cb(void *ctx)
{
    ws_heater_output_t *out = (ws_heater_output_t *)ctx;
    ws_heater_output_tick(out);
}

ws_heater_output_cfg_t ws_heater_output_default_cfg(void)
{
    return (ws_heater_output_cfg_t){
        .window_ms = WS_CFG_HEATER_WINDOW_MS,
        .tick_ms = WS_CFG_HEATER_TICK_MS,
        .min_off_ms = WS_CFG_HEATER_MIN_OFF_MS,
        .min_on_ms = WS_CFG_HEATER_MIN_ON_MS,
        .use_hw_timer = true,
        .write_ssr = NULL,
        .write_ssr_ctx = NULL,
        .on_window = NULL,
        .on_window_ctx = NULL,
    };
}

ws_heater_output_error_t ws_heater_output_init(ws_heater_output_t *out,
                                               const ws_heater_output_cfg_t *cfg)
{
    uint32_t max_nonfull_on_ms = 0u;
    if (out == NULL || !s_validate_cfg(cfg, &max_nonfull_on_ms)) {
        return WS_ERR(ws_heater_output_error_t, WS_HEATER_OUT_BAD_CONFIG, WS_SEVERITY_RECOVERABLE,
                      "invalid heater_output handle or timing geometry", "heater_output.init");
    }

    /* Stop any active TIM6 binding before touching state so no ISR fires mid-init. */
    if (cfg->use_hw_timer && s_hw_timer.initialized) {
        (void)ws_timer_stop(&s_hw_timer);
        if (s_hw_timer_owner != NULL) {
            s_hw_timer_owner->hw_timer_running = false;
        }
    }

    if (cfg->write_ssr == NULL) {
        const ws_gpio_cfg_t ssr_cfg = {
            .mode = WS_GPIO_MODE_OUTPUT_PP,
            .pull = WS_GPIO_PULL_DOWN,
            .speed = WS_GPIO_SPEED_LOW,
            .af = 0u,
        };
        if (WS_FAILED(ws_gpio_init(&s_ssr_pin, &ssr_cfg)) ||
            WS_FAILED(ws_gpio_write(&s_ssr_pin, false))) {
            return WS_ERR(ws_heater_output_error_t, WS_HEATER_OUT_HW_FAULT, WS_SEVERITY_FATAL,
                          "heater_output " WS_BOARD_SSR_NAME " SSR GPIO init failed",
                          "heater_output.init");
        }
        s_ssr_hw_ready = true;
    }

    out->cfg = *cfg;
    out->max_nonfull_on_ms = max_nonfull_on_ms;
    out->initialized = false;
    out->enabled = false;
    out->ssr_on = false;
    out->window_active = false;
    out->immediate_off_req = false;
    out->hw_timer_running = false;
    out->active_duty_permille = 0u;
    out->pending_duty_permille = 0u;
    out->active_on_ms = 0u;
    out->window_elapsed_ms = 0u;
    out->min_off_remaining_ms = 0u;
    out->window_count = 0u;

    /* Default-OFF invariant: physical SSR is forced LOW before init returns. */
    s_write_ssr(out, false);

    if (cfg->use_hw_timer) {
        const ws_timer_cfg_t tcfg = {
            .instance = WS_TIMER_6,
            .period_us = cfg->tick_ms * 1000u,
            .tim_clk_hz = 0u, /* auto-query ws_rcc_apb1_tim_hz() */
            .callback = s_timer_isr_cb,
            .cb_ctx = out,
        };
        if (WS_FAILED(ws_timer_init(&s_hw_timer, &tcfg))) {
            return WS_ERR(ws_heater_output_error_t, WS_HEATER_OUT_HW_FAULT, WS_SEVERITY_FATAL,
                          "heater_output TIM6 init failed", "heater_output.init");
        }
        s_hw_timer_owner = out;
    }

    out->initialized = true;
    return WS_ERR_OK(ws_heater_output_error_t);
}

ws_heater_output_error_t ws_heater_output_enable(ws_heater_output_t *out, bool enable)
{
    if (out == NULL || !out->initialized) {
        return WS_ERR(ws_heater_output_error_t, WS_HEATER_OUT_NOT_INIT, WS_SEVERITY_RECOVERABLE,
                      "heater_output not initialized", "heater_output.enable");
    }

    if (!enable) {
        const bool was_enabled = out->enabled;
        out->enabled = false;
        out->immediate_off_req = true;
        atomic_signal_fence(memory_order_seq_cst);

        if (out->cfg.use_hw_timer && s_hw_timer_owner == out && out->hw_timer_running) {
            (void)ws_timer_stop(&s_hw_timer);
            out->hw_timer_running = false;
        }

        s_write_ssr(out, false);
        if (out->ssr_on) {
            out->ssr_on = false;
            out->min_off_remaining_ms = out->cfg.min_off_ms;
        }
        if (was_enabled) {
            out->active_duty_permille = 0u;
            out->active_on_ms = 0u;
            out->window_elapsed_ms = 0u;
            out->window_active = false;
        }
        out->immediate_off_req = false;
        return WS_ERR_OK(ws_heater_output_error_t);
    }

    if (out->enabled) {
        return WS_ERR_OK(ws_heater_output_error_t);
    }

    out->window_active = false;
    out->window_elapsed_ms = 0u;
    out->active_duty_permille = 0u;
    out->active_on_ms = 0u;
    out->immediate_off_req = false;
    out->enabled = true;
    atomic_signal_fence(memory_order_seq_cst);

    if (out->cfg.use_hw_timer) {
        if (s_hw_timer_owner != out) {
            out->enabled = false;
            return WS_ERR(ws_heater_output_error_t, WS_HEATER_OUT_HW_FAULT, WS_SEVERITY_RECOVERABLE,
                          "TIM6 owned by another heater_output instance", "heater_output.enable");
        }
        if (WS_FAILED(ws_timer_start(&s_hw_timer))) {
            out->enabled = false;
            return WS_ERR(ws_heater_output_error_t, WS_HEATER_OUT_HW_FAULT, WS_SEVERITY_FATAL,
                          "heater_output TIM6 start failed", "heater_output.enable");
        }
        out->hw_timer_running = true;
    }

    return WS_ERR_OK(ws_heater_output_error_t);
}

ws_heater_output_error_t ws_heater_output_set_duty(ws_heater_output_t *out, uint16_t duty_permille)
{
    if (out == NULL || !out->initialized) {
        return WS_ERR(ws_heater_output_error_t, WS_HEATER_OUT_NOT_INIT, WS_SEVERITY_RECOVERABLE,
                      "heater_output not initialized", "heater_output.set_duty");
    }
    if (duty_permille > WS_HEATER_DUTY_MAX_PERMILLE) {
        return WS_ERR(ws_heater_output_error_t, WS_HEATER_OUT_BAD_CONFIG, WS_SEVERITY_RECOVERABLE,
                      "duty_permille exceeds 1000", "heater_output.set_duty");
    }

    out->pending_duty_permille = duty_permille;

    /* Duty 0 cuts physical SSR OFF immediately (never waits up to 2 s for window end). */
    if (duty_permille == 0u) {
        if (out->cfg.use_hw_timer && out->hw_timer_running) {
            /* Lock-free handoff to TIM6 ISR: flag first, then force physical SSR LOW. */
            out->immediate_off_req = true;
            atomic_signal_fence(memory_order_seq_cst);
            s_write_ssr(out, false);
        } else {
            s_write_ssr(out, false);
            if (out->ssr_on) {
                out->ssr_on = false;
                out->min_off_remaining_ms = out->cfg.min_off_ms;
            }
            out->active_duty_permille = 0u;
            out->active_on_ms = 0u;
        }
    }

    return WS_ERR_OK(ws_heater_output_error_t);
}

void ws_heater_output_force_off(ws_heater_output_t *out)
{
    if (out == NULL || !out->initialized) {
        if (s_ssr_hw_ready) {
            (void)ws_gpio_write(&s_ssr_pin, false);
        }
        return;
    }

    out->enabled = false;
    out->pending_duty_permille = 0u;
    out->immediate_off_req = true;
    atomic_signal_fence(memory_order_seq_cst);

    if (out->cfg.use_hw_timer && s_hw_timer_owner == out && out->hw_timer_running) {
        (void)ws_timer_stop(&s_hw_timer);
        out->hw_timer_running = false;
    }

    s_write_ssr(out, false);
    if (out->ssr_on) {
        out->ssr_on = false;
        out->min_off_remaining_ms = out->cfg.min_off_ms;
    }
    out->active_duty_permille = 0u;
    out->active_on_ms = 0u;
    out->window_elapsed_ms = 0u;
    out->window_active = false;
    out->immediate_off_req = false;
}

void ws_heater_output_tick(ws_heater_output_t *out)
{
    if (out == NULL || !out->initialized) {
        return;
    }

    /* Consume any thread-context immediate-OFF request before evaluating the slot. */
    if (out->immediate_off_req) {
        out->immediate_off_req = false;
        s_write_ssr(out, false);
        if (out->ssr_on) {
            out->ssr_on = false;
            out->min_off_remaining_ms = out->cfg.min_off_ms;
        }
        out->active_duty_permille = 0u;
        out->active_on_ms = 0u;
    }

    if (!out->enabled) {
        if (out->ssr_on) {
            out->ssr_on = false;
            out->min_off_remaining_ms = out->cfg.min_off_ms;
        }
        s_write_ssr(out, false);
        s_decrement_min_off(out);
        return;
    }

    /* Start a new window at enable or window boundary, latching pending duty atomically. */
    if (!out->window_active || out->window_elapsed_ms >= out->cfg.window_ms) {
        const uint16_t latched_duty = out->pending_duty_permille;
        out->window_active = true;
        out->window_elapsed_ms = 0u;
        out->active_duty_permille = latched_duty;
        out->active_on_ms = s_compute_window_on_ms(out, latched_duty);
        out->window_count += 1u;

        if (out->cfg.on_window != NULL) {
            out->cfg.on_window(out->cfg.on_window_ctx, latched_duty, out->cfg.window_ms,
                               out->window_count);
        }
    }

    const bool want_on = (out->window_elapsed_ms < out->active_on_ms);
    if (want_on) {
        if (out->ssr_on) {
            s_write_ssr(out, true);
        } else {
            const uint32_t remaining_on_ms = out->active_on_ms - out->window_elapsed_ms;
            const bool pulse_wide_enough =
                (out->active_duty_permille >= WS_HEATER_DUTY_MAX_PERMILLE) ||
                (remaining_on_ms >= out->cfg.min_on_ms);
            if (out->min_off_remaining_ms == 0u && pulse_wide_enough) {
                out->ssr_on = true;
                s_write_ssr(out, true);
            } else {
                s_write_ssr(out, false);
                s_decrement_min_off(out);
            }
        }
    } else {
        if (out->ssr_on) {
            out->ssr_on = false;
            out->min_off_remaining_ms = out->cfg.min_off_ms;
        }
        s_write_ssr(out, false);
        s_decrement_min_off(out);
    }

    out->window_elapsed_ms += out->cfg.tick_ms;
}

bool ws_heater_output_is_on(const ws_heater_output_t *out)
{
    return (out != NULL) && out->initialized && out->enabled && out->ssr_on &&
           !out->immediate_off_req;
}

ws_heater_output_error_t ws_heater_output_get_state(const ws_heater_output_t *out,
                                                    ws_heater_output_state_t *state)
{
    if (out == NULL || state == NULL) {
        return WS_ERR(ws_heater_output_error_t, WS_HEATER_OUT_BAD_CONFIG, WS_SEVERITY_RECOVERABLE,
                      "NULL handle or state pointer", "heater_output.get_state");
    }

    *state = (ws_heater_output_state_t){
        .initialized = out->initialized,
        .enabled = out->enabled,
        .ssr_on = out->initialized && out->enabled && out->ssr_on && !out->immediate_off_req,
        .active_duty_permille = out->active_duty_permille,
        .pending_duty_permille = out->pending_duty_permille,
        .active_on_ms = out->active_on_ms,
        .window_elapsed_ms = out->window_elapsed_ms,
        .min_off_remaining_ms = out->min_off_remaining_ms,
        .window_count = out->window_count,
    };
    return WS_ERR_OK(ws_heater_output_error_t);
}
