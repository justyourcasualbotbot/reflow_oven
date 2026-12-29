/**
 * @file heater_output.c
 * @brief Zero-crossing SSR time-proportional windowed heater output driver (P3.S1.T1 / T2).
 *
 * All state changes, including the SSR write and starting or stopping the tick, happen inside
 * the injected critical section. The safety task can therefore preempt the control task at any
 * instruction and the kill still wins.
 */
#include <stddef.h>

#include <heater_output.h>

static uint32_t s_lock(const ws_heater_output_t *out)
{
    return (out->cfg.lock != NULL) ? out->cfg.lock() : 0u;
}

static void s_unlock(const ws_heater_output_t *out, uint32_t state)
{
    if (out->cfg.unlock != NULL) {
        out->cfg.unlock(state);
    }
}

/* Every helper below runs with the lock held. */

static void s_drive_ssr(ws_heater_output_t *out, bool on)
{
    if (!on && out->st.ssr_on) {
        out->st.min_off_remaining_ms = out->cfg.min_off_ms;
    }
    out->st.ssr_on = on;
    out->cfg.write_ssr(out->cfg.write_ssr_ctx, on);
}

static void s_zero_duty(ws_heater_output_t *out)
{
    out->st.pending_duty_permille = 0u;
    out->st.active_duty_permille = 0u;
    out->st.active_on_ms = 0u;
    s_drive_ssr(out, false);
}

static void s_shut_down(ws_heater_output_t *out)
{
    out->st.enabled = false;
    if (out->tick_running) {
        out->cfg.tick_stop(out->cfg.tick_ctx);
        out->tick_running = false;
    }
    s_zero_duty(out);
    out->window_active = false;
    out->st.window_elapsed_ms = 0u;
    out->command_age_ms = 0u;
}

static void s_decrement_min_off(ws_heater_output_t *out)
{
    const uint32_t rem = out->st.min_off_remaining_ms;
    const uint32_t step = out->cfg.tick_ms;
    out->st.min_off_remaining_ms = (rem > step) ? (rem - step) : 0u;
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
    if (cfg == NULL || cfg->write_ssr == NULL || cfg->command_timeout_ms == 0u) {
        return false;
    }
    if ((cfg->tick_start == NULL) != (cfg->tick_stop == NULL) ||
        (cfg->lock == NULL) != (cfg->unlock == NULL)) {
        return false;
    }
    /* A tick source runs in another context, so it is never safe without a lock. */
    if (cfg->tick_start != NULL && cfg->lock == NULL) {
        return false;
    }
    if (cfg->window_ms == 0u || cfg->tick_ms == 0u || (cfg->window_ms % cfg->tick_ms) != 0u) {
        return false;
    }

    const uint32_t total_ticks = cfg->window_ms / cfg->tick_ms;
    if (total_ticks < 2u) {
        return false;
    }
    if (cfg->min_off_ms >= cfg->window_ms || cfg->min_on_ms >= cfg->window_ms) {
        return false;
    }

    /* Round up without the overflow of (ms + tick - 1). */
    const uint32_t min_off_ticks =
        (cfg->min_off_ms / cfg->tick_ms) + (((cfg->min_off_ms % cfg->tick_ms) != 0u) ? 1u : 0u);
    const uint32_t min_on_ticks =
        (cfg->min_on_ms / cfg->tick_ms) + (((cfg->min_on_ms % cfg->tick_ms) != 0u) ? 1u : 0u);
    if (min_off_ticks >= total_ticks || min_on_ticks >= total_ticks ||
        min_on_ticks > (total_ticks - min_off_ticks)) {
        return false;
    }

    *out_max_nonfull_on_ms = (total_ticks - min_off_ticks) * cfg->tick_ms;
    return true;
}

ws_heater_output_cfg_t ws_heater_output_default_cfg(void)
{
    return (ws_heater_output_cfg_t){
        .window_ms = 2000u,
        .tick_ms = 20u,
        .min_off_ms = 200u,
        .min_on_ms = 100u,
        .command_timeout_ms = 3000u,
    };
}

ws_heater_output_error_t ws_heater_output_init(ws_heater_output_t *out,
                                               const ws_heater_output_cfg_t *cfg)
{
    uint32_t max_nonfull_on_ms = 0u;
    if (out == NULL || !s_validate_cfg(cfg, &max_nonfull_on_ms)) {
        return WS_ERR(ws_heater_output_error_t, WS_HEATER_OUT_BAD_CONFIG, WS_SEVERITY_RECOVERABLE,
                      "invalid heater_output handle or config", "heater_output.init");
    }

    /* Shut a live instance down through its old hooks before replacing them. */
    uint32_t min_off_remaining_ms = 0u;
    if (out->st.initialized) {
        const uint32_t old_key = s_lock(out);
        const bool was_on = out->st.ssr_on;
        out->st.inhibited = true;
        s_shut_down(out);
        min_off_remaining_ms = out->st.min_off_remaining_ms;
        if (was_on && min_off_remaining_ms < cfg->min_off_ms) {
            min_off_remaining_ms = cfg->min_off_ms; /* the new config may ask for longer */
        }
        s_unlock(out, old_key);
    }

    const uint32_t key = (cfg->lock != NULL) ? cfg->lock() : 0u;
    *out = (ws_heater_output_t){
        .cfg = *cfg,
        .max_nonfull_on_ms = max_nonfull_on_ms,
        .st = { .initialized = true,
                .inhibited = true,
                .min_off_remaining_ms = min_off_remaining_ms },
    };
    s_drive_ssr(out, false);
    s_unlock(out, key);
    return WS_ERR_OK(ws_heater_output_error_t);
}

ws_heater_output_error_t ws_heater_output_enable(ws_heater_output_t *out, bool enable)
{
    if (out == NULL || !out->st.initialized) {
        return WS_ERR(ws_heater_output_error_t, WS_HEATER_OUT_NOT_INIT, WS_SEVERITY_RECOVERABLE,
                      "heater_output not initialized", "heater_output.enable");
    }

    ws_heater_output_error_t err = WS_ERR_OK(ws_heater_output_error_t);
    const uint32_t key = s_lock(out);
    if (!enable) {
        s_shut_down(out);
    } else if (out->st.inhibited) {
        err = WS_ERR(ws_heater_output_error_t, WS_HEATER_OUT_INHIBITED, WS_SEVERITY_DEGRADED,
                     "heater_output safety kill is latched", "heater_output.enable");
    } else if (!out->st.enabled) {
        out->window_active = false;
        out->st.window_elapsed_ms = 0u;
        out->st.enabled = true;
        if (out->cfg.tick_start != NULL) {
            out->tick_running = out->cfg.tick_start(out->cfg.tick_ctx);
            if (!out->tick_running) {
                s_shut_down(out);
                err = WS_ERR(ws_heater_output_error_t, WS_HEATER_OUT_HW_FAULT, WS_SEVERITY_FATAL,
                             "heater_output tick start failed", "heater_output.enable");
            }
        }
    }
    s_unlock(out, key);
    return err;
}

ws_heater_output_error_t ws_heater_output_set_window(ws_heater_output_t *out, uint32_t window_ms)
{
    if (out == NULL || !out->st.initialized) {
        return WS_ERR(ws_heater_output_error_t, WS_HEATER_OUT_NOT_INIT, WS_SEVERITY_RECOVERABLE,
                      "heater_output not initialized", "heater_output.set_window");
    }
    ws_heater_output_error_t err = WS_ERR_OK(ws_heater_output_error_t);
    const uint32_t key = s_lock(out);
    ws_heater_output_cfg_t cfg = out->cfg;
    cfg.window_ms = window_ms;
    uint32_t max_nonfull_on_ms = 0u;
    if (out->st.enabled) {
        err = WS_ERR(ws_heater_output_error_t, WS_HEATER_OUT_BUSY, WS_SEVERITY_RECOVERABLE,
                     "heater_output is enabled", "heater_output.set_window");
    } else if (!s_validate_cfg(&cfg, &max_nonfull_on_ms)) {
        err = WS_ERR(ws_heater_output_error_t, WS_HEATER_OUT_BAD_CONFIG, WS_SEVERITY_RECOVERABLE,
                     "window does not suit the tick or pulse times", "heater_output.set_window");
    } else {
        out->cfg.window_ms = window_ms;
        out->max_nonfull_on_ms = max_nonfull_on_ms;
    }
    s_unlock(out, key);
    return err;
}

ws_heater_output_error_t ws_heater_output_set_duty(ws_heater_output_t *out, uint16_t duty_permille)
{
    if (out == NULL || !out->st.initialized) {
        return WS_ERR(ws_heater_output_error_t, WS_HEATER_OUT_NOT_INIT, WS_SEVERITY_RECOVERABLE,
                      "heater_output not initialized", "heater_output.set_duty");
    }
    if (duty_permille > WS_HEATER_DUTY_MAX_PERMILLE) {
        return WS_ERR(ws_heater_output_error_t, WS_HEATER_OUT_BAD_CONFIG, WS_SEVERITY_RECOVERABLE,
                      "duty_permille exceeds 1000", "heater_output.set_duty");
    }

    ws_heater_output_error_t err = WS_ERR_OK(ws_heater_output_error_t);
    const uint32_t key = s_lock(out);
    if (duty_permille == 0u) {
        /* Never waits up to 2 s for the window to end. */
        s_zero_duty(out);
        out->command_age_ms = 0u;
        out->st.command_expired = false;
    } else if (out->st.inhibited) {
        err = WS_ERR(ws_heater_output_error_t, WS_HEATER_OUT_INHIBITED, WS_SEVERITY_DEGRADED,
                     "heater_output safety kill is latched", "heater_output.set_duty");
    } else {
        out->st.pending_duty_permille = duty_permille;
        out->command_age_ms = 0u;
        out->st.command_expired = false;
    }
    s_unlock(out, key);
    return err;
}

void ws_heater_output_force_off(ws_heater_output_t *out)
{
    if (out == NULL || !out->st.initialized) {
        return;
    }
    const uint32_t key = s_lock(out);
    out->st.inhibited = true;
    s_shut_down(out);
    s_unlock(out, key);
}

void ws_heater_output_release(ws_heater_output_t *out)
{
    if (out == NULL || !out->st.initialized) {
        return;
    }
    const uint32_t key = s_lock(out);
    out->st.inhibited = false;
    s_unlock(out, key);
}

void ws_heater_output_tick(ws_heater_output_t *out)
{
    if (out == NULL || !out->st.initialized) {
        return;
    }

    bool window_started = false;
    uint16_t window_duty = 0u;
    uint32_t window_count = 0u;

    const uint32_t key = s_lock(out);
    if (!out->st.enabled) {
        s_drive_ssr(out, false);
        s_decrement_min_off(out);
        s_unlock(out, key);
        return;
    }

    /* Dead-man check: a duty nobody refreshes is dropped before it can drive this slot. */
    if (out->st.pending_duty_permille != 0u) {
        if (out->command_age_ms >= out->cfg.command_timeout_ms) {
            s_zero_duty(out);
            out->st.command_expired = true;
        } else {
            const uint32_t room = UINT32_MAX - out->command_age_ms;
            out->command_age_ms += (out->cfg.tick_ms < room) ? out->cfg.tick_ms : room;
        }
    }

    if (!out->window_active || out->st.window_elapsed_ms >= out->cfg.window_ms) {
        out->window_active = true;
        out->st.window_elapsed_ms = 0u;
        out->st.active_duty_permille = out->st.pending_duty_permille;
        out->st.active_on_ms = s_compute_window_on_ms(out, out->st.active_duty_permille);
        out->st.window_count += 1u;
        window_started = true;
        window_duty = out->st.active_duty_permille;
        window_count = out->st.window_count;
    }

    bool drive_on = out->st.window_elapsed_ms < out->st.active_on_ms;
    if (drive_on && !out->st.ssr_on) {
        /* Turning on: honour the minimum off time, and skip a remainder too short to be useful. */
        const uint32_t remaining_on_ms = out->st.active_on_ms - out->st.window_elapsed_ms;
        const bool pulse_wide_enough =
            (out->st.active_duty_permille >= WS_HEATER_DUTY_MAX_PERMILLE) ||
            (remaining_on_ms >= out->cfg.min_on_ms);
        drive_on = (out->st.min_off_remaining_ms == 0u) && pulse_wide_enough;
    }
    s_drive_ssr(out, drive_on);
    if (!drive_on) {
        s_decrement_min_off(out);
    }
    out->st.window_elapsed_ms += out->cfg.tick_ms;
    s_unlock(out, key);

    if (window_started && out->cfg.on_window != NULL) {
        out->cfg.on_window(out->cfg.on_window_ctx, window_duty, out->cfg.window_ms, window_count);
    }
}

bool ws_heater_output_is_on(const ws_heater_output_t *out)
{
    ws_heater_output_state_t state;
    return WS_OK(ws_heater_output_get_state(out, &state)) && state.ssr_on;
}

ws_heater_output_error_t ws_heater_output_get_state(const ws_heater_output_t *out,
                                                    ws_heater_output_state_t *state)
{
    if (out == NULL || state == NULL) {
        return WS_ERR(ws_heater_output_error_t, WS_HEATER_OUT_BAD_CONFIG, WS_SEVERITY_RECOVERABLE,
                      "NULL handle or state pointer", "heater_output.get_state");
    }
    const uint32_t key = s_lock(out);
    *state = out->st;
    s_unlock(out, key);
    return WS_ERR_OK(ws_heater_output_error_t);
}
