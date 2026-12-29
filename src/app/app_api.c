/**
 * @file app_api.c
 * @brief Hidden application implementation (embedded_c_tech_spec.md §8.2).
 *
 * Physically HAL-free: includes only <user_api.h>, <board.h>, <app_cfg.h>,
 * behavioral driver/system headers, and non-HAL base libraries. Wires board
 * startup, MAX31855 sensing, temp_sampling, safety_monitor, oven_control, heater_output, and bus
 * once at boot. The heater stays disabled until a StartRun command reaches oven_control, and the
 * abort button (B1) ends a run.
 */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#if defined(REFLOW_PLATFORM_HOST)
#include <stdlib.h>
#endif

#include <app_cfg.h>
#include <board.h>
#if defined(REFLOW_PLATFORM_HOST)
#include <app_test_hooks.h>
#endif
#include <heater_output.h>
#include <oven_control.h>
#include <reflow_events.h>
#include <safety_monitor.h>
#include <temp_sampling.h>
#include <user_api.h>
#include <ws/bus/bus.h>
#include <ws/drivers/max31855/max31855.h>

static const ws_bus_cfg_t k_bus_cfg = {
    .max_subscribers = 8u,
    .now_us = ws_board_time_us,
    .lock = ws_board_irq_save,
    .unlock = ws_board_irq_restore,
};

static ws_bus_t s_bus;
static ws_temp_sampling_t s_temp_sampling;
static ws_safety_monitor_t s_safety_monitor;
static ws_oven_control_t s_oven_control;
static ws_heater_output_t s_heater;
static ws_max31855_t s_thermocouple;
static volatile bool s_abort_seen = false; /**< B1 was pressed; also set by the heater tick. */
static bool s_running = false;
static bool s_hello_emitted = false;
#if !defined(REFLOW_PLATFORM_HOST)
static ws_time_ms_t s_last_telemetry_ms = 0u;
#else
static bool s_keep_running = false;

ws_bus_t *ws_app_test_bus(void)
{
    return &s_bus;
}

ws_oven_control_t *ws_app_test_oven_control(void)
{
    return &s_oven_control;
}

const ws_safety_monitor_t *ws_app_test_safety_monitor(void)
{
    return &s_safety_monitor;
}

void ws_app_test_keep_running(bool keep)
{
    s_keep_running = keep;
}
#endif

/** Latch the heater driver OFF, then drive the pin LOW even if that driver never initialized. */
static void s_kill_heater(void *ctx)
{
    (void)ctx;
    ws_heater_output_force_off(&s_heater);
    ws_board_ssr_set(false);
}

static void s_release_heater(void *ctx)
{
    (void)ctx;
    ws_heater_output_release(&s_heater);
}

static void s_write_ssr(void *ctx, bool on)
{
    (void)ctx;
    ws_board_ssr_set(on);
}

/** Runs every 20 ms while heating, so even a tap between two loop turns is noticed. */
static void s_heater_tick(void *ctx)
{
    if (ws_board_abort_button_pressed()) {
        s_abort_seen = true;
    }
    ws_heater_output_tick((ws_heater_output_t *)ctx);
}

static ws_oven_heater_result_t s_heater_result(ws_heater_output_error_t err)
{
    if (WS_OK(err)) {
        return WS_OVEN_HEATER_OK;
    }
    return (err.code == WS_HEATER_OUT_INHIBITED) ? WS_OVEN_HEATER_INHIBITED : WS_OVEN_HEATER_FAULT;
}

static ws_oven_heater_result_t s_oven_set_duty(void *ctx, uint16_t duty_permille)
{
    ws_heater_output_t *out = (ws_heater_output_t *)ctx;
    const ws_oven_heater_result_t enabled = s_heater_result(ws_heater_output_enable(out, true));
    return (enabled != WS_OVEN_HEATER_OK)
               ? enabled
               : s_heater_result(ws_heater_output_set_duty(out, duty_permille));
}

static void s_oven_heater_off(void *ctx)
{
    (void)ws_heater_output_enable((ws_heater_output_t *)ctx, false);
}

static bool s_oven_set_window(void *ctx, uint32_t window_ms)
{
    return WS_OK(ws_heater_output_set_window((ws_heater_output_t *)ctx, window_ms));
}

static bool s_heat_allowed(void *ctx)
{
    return ws_safety_monitor_is_output_allowed((const ws_safety_monitor_t *)ctx);
}

static ws_safety_limits_t s_safety_limits(void *ctx)
{
    return ws_safety_monitor_limits((const ws_safety_monitor_t *)ctx);
}

static bool s_run_active(void *ctx)
{
    return ws_oven_control_status((const ws_oven_control_t *)ctx).run_active;
}

/**
 * Turn a press of B1 into AbortRun. Repeats every turn until the run is over, so a full command
 * queue only delays it. Holding the button also ends a run that starts meanwhile.
 */
static void s_poll_abort_button(void)
{
    if (ws_board_abort_button_pressed()) {
        s_abort_seen = true;
    }
    if (!s_abort_seen) {
        return;
    }
    if (!s_run_active(&s_oven_control)) {
        s_abort_seen = false;
        return;
    }
    const ws_abort_run_cmd_t cmd = { .actor = { .role = (uint8_t)WS_ROLE_SYSTEM } };
    const ws_msg_header_t hdr = { .type = WS_CMD_ABORT_RUN, .source = "abort_button" };
    (void)ws_bus_publish(&s_bus, &hdr, &cmd, (uint16_t)sizeof(cmd));
}

static bool s_thermocouple_init(void)
{
    ws_max31855_cfg_t cfg = { .timeout_ms = WS_CFG_SPI_TIMEOUT_MS };
    if (WS_FAILED(ws_board_thermocouple_spi_init(&cfg.spi)) ||
        WS_FAILED(ws_max31855_init(&s_thermocouple, &cfg))) {
        return false;
    }
    ws_board_delay_ms(WS_CFG_MAX31855_POWER_UP_MS);
    return true;
}

static bool s_heater_init(void)
{
    const ws_heater_output_cfg_t cfg = {
        .window_ms = WS_CFG_HEATER_WINDOW_MS,
        .tick_ms = WS_CFG_HEATER_TICK_MS,
        .min_off_ms = WS_CFG_HEATER_MIN_OFF_MS,
        .min_on_ms = WS_CFG_HEATER_MIN_ON_MS,
        .command_timeout_ms = WS_CFG_HEATER_COMMAND_TIMEOUT_MS,
        .write_ssr = s_write_ssr,
        .tick_start = ws_board_heater_tick_start,
        .tick_stop = ws_board_heater_tick_stop,
        .lock = ws_board_irq_save,
        .unlock = ws_board_irq_restore,
    };
    return WS_OK(ws_heater_output_init(&s_heater, &cfg)) &&
           WS_OK(ws_board_heater_tick_init(WS_CFG_HEATER_TICK_MS, s_heater_tick, &s_heater));
}

/** Stop whatever is running, then latch the heater OFF. Stopping a stopped system is harmless. */
static void s_stop_systems(void)
{
    (void)ws_oven_control_vtable()->stop(&s_oven_control);
    (void)ws_safety_monitor_vtable()->stop(&s_safety_monitor);
    (void)ws_temp_sampling_vtable()->stop(&s_temp_sampling);
    s_kill_heater(NULL);
}

#if !defined(REFLOW_PLATFORM_HOST) && WS_CFG_CONSOLE_ENABLE
static size_t s_append_str(char *dst, size_t cap, size_t pos, const char *s)
{
    if (s == NULL) {
        return pos;
    }
    while (*s != '\0' && (pos + 1u) < cap) {
        dst[pos] = *s;
        pos += 1u;
        s += 1u;
    }
    dst[pos] = '\0';
    return pos;
}

static size_t s_append_uint(char *dst, size_t cap, size_t pos, uint32_t v, size_t min_digits)
{
    char tmp[12];
    size_t n = 0u;
    do {
        tmp[n] = (char)('0' + (v % 10u));
        v /= 10u;
        n += 1u;
    } while (v > 0u && n < sizeof(tmp));

    while (n < min_digits && n < sizeof(tmp)) {
        tmp[n] = '0';
        n += 1u;
    }
    while (n > 0u && (pos + 1u) < cap) {
        n -= 1u;
        dst[pos] = tmp[n];
        pos += 1u;
    }
    dst[pos] = '\0';
    return pos;
}

static size_t s_append_centi_c(char *dst, size_t cap, size_t pos, ws_temp_centi_c_t val)
{
    uint32_t mag = 0u;
    if (val < 0) {
        pos = s_append_str(dst, cap, pos, "-");
        mag = (uint32_t)(-(int64_t)val);
    } else {
        mag = (uint32_t)val;
    }
    pos = s_append_uint(dst, cap, pos, mag / 100u, 1u);
    pos = s_append_str(dst, cap, pos, ".");
    pos = s_append_uint(dst, cap, pos, mag % 100u, 2u);
    return pos;
}

static const char *s_validity_str(uint8_t v)
{
    switch ((ws_temp_sample_validity_t)v) {
    case WS_TEMP_VALID:
        return "VALID";
    case WS_TEMP_FAULT_OPEN:
        return "OPEN";
    case WS_TEMP_FAULT_SHORT:
        return "SHORT";
    case WS_TEMP_FAULT_NOISE:
        return "NOISE";
    case WS_TEMP_FAULT_SPI_COMM:
        return "SPI_COMM";
    default:
        return "UNKNOWN";
    }
}

static const char *s_phase_str(ws_profile_phase_t phase)
{
    switch (phase) {
    case WS_PHASE_PREHEAT:
        return "preheat";
    case WS_PHASE_SOAK:
        return "soak";
    case WS_PHASE_REFLOW:
        return "reflow";
    case WS_PHASE_COOL:
        return "cool";
    case WS_PHASE_NONE:
    default:
        return "none";
    }
}

static void s_emit_target_telemetry(void)
{
    const ws_time_ms_t now_ms = (ws_time_ms_t)(ws_board_time_us() / UINT64_C(1000));
    if ((uint32_t)(now_ms - s_last_telemetry_ms) < 1000u) {
        return;
    }
    s_last_telemetry_ms = now_ms;

    ws_temp_sample_msg_t sample = { 0 };
    const bool have_sample = ws_temp_sampling_last_sample(&s_temp_sampling, &sample);
    const uint16_t fmask = ws_safety_monitor_active_mask(&s_safety_monitor);

    char line[192];
    line[0] = '\0';
    size_t pos = 0u;
    pos = s_append_str(line, sizeof(line), pos, "sensing: t=");
    pos = s_append_uint(line, sizeof(line), pos, now_ms, 1u);
    pos = s_append_str(line, sizeof(line), pos, "ms tc=");
    if (have_sample) {
        pos = s_append_centi_c(line, sizeof(line), pos, sample.temp_centi_c);
        pos = s_append_str(line, sizeof(line), pos, "C cjc=");
        pos = s_append_centi_c(line, sizeof(line), pos, sample.internal_centi_c);
        pos = s_append_str(line, sizeof(line), pos, "C state=");
        pos = s_append_str(line, sizeof(line), pos, s_validity_str(sample.validity));
    } else {
        pos = s_append_str(line, sizeof(line), pos, "n/a");
    }
    pos = s_append_str(line, sizeof(line), pos, " faults=0x");
    const char hex_digits[] = "0123456789ABCDEF";
    char hex_buf[5] = {
        hex_digits[(fmask >> 12) & 0xFu],
        hex_digits[(fmask >> 8) & 0xFu],
        hex_digits[(fmask >> 4) & 0xFu],
        hex_digits[fmask & 0xFu],
        '\0',
    };
    pos = s_append_str(line, sizeof(line), pos, hex_buf);
    pos = s_append_str(line, sizeof(line), pos, " ssr=");
    pos = s_append_str(line, sizeof(line), pos, ws_board_ssr_is_on() ? "ON" : "OFF");
    const ws_oven_control_status_t oven = ws_oven_control_status(&s_oven_control);
    if (oven.run_active) {
        pos = s_append_str(line, sizeof(line), pos, " phase=");
        pos = s_append_str(line, sizeof(line), pos, s_phase_str(oven.phase));
        pos = s_append_str(line, sizeof(line), pos, " set=");
        pos = s_append_centi_c(line, sizeof(line), pos, oven.setpoint_centi_c);
        pos = s_append_str(line, sizeof(line), pos, "C duty=");
        pos = s_append_uint(line, sizeof(line), pos, (oven.duty_permille + 5u) / 10u, 1u);
        pos = s_append_str(line, sizeof(line), pos, "%");
    }
    pos = s_append_str(line, sizeof(line), pos, "\n");
    (void)pos;
    (void)ws_board_console_write(line);
}
#endif /* !REFLOW_PLATFORM_HOST && WS_CFG_CONSOLE_ENABLE */

ws_app_error_t ws_app_start(void)
{
    if (s_running) {
        return WS_ERR(ws_app_error_t, WS_APP_ALREADY_RUNNING, WS_SEVERITY_RECOVERABLE,
                      "application already running", "ws_app.start");
    }

    if (WS_FAILED(ws_board_init())) {
        return WS_ERR(ws_app_error_t, WS_APP_BOARD_INIT_FAILED, WS_SEVERITY_FATAL,
                      "board startup failed", "ws_app.start");
    }
    if (!s_heater_init()) {
        s_kill_heater(NULL);
        return WS_ERR(ws_app_error_t, WS_APP_BOARD_INIT_FAILED, WS_SEVERITY_FATAL,
                      "heater output init failed", "ws_app.start");
    }
    if (!s_thermocouple_init()) {
        s_kill_heater(NULL);
        return WS_ERR(ws_app_error_t, WS_APP_BOARD_INIT_FAILED, WS_SEVERITY_FATAL,
                      "MAX31855 SPI init failed", "ws_app.start");
    }
    if (WS_FAILED(ws_bus_init(&s_bus, &k_bus_cfg))) {
        s_kill_heater(NULL);
        return WS_ERR(ws_app_error_t, WS_APP_SYSTEM_INIT_FAILED, WS_SEVERITY_FATAL,
                      "bus init failed", "ws_app.start");
    }

    const ws_temp_sampling_cfg_t temp_cfg = {
        .bus = &s_bus,
        .now_us = ws_board_time_us,
        .reader = ws_temp_read_max31855,
        .reader_ctx = &s_thermocouple,
        .sample_period_ms = WS_CFG_TEMP_SAMPLE_PERIOD_MS,
        .filter_window = WS_CFG_TEMP_FILTER_WINDOW,
        .cal_offset_centi_c = 0,
        .max_step_centi_c = WS_CFG_TEMP_MAX_STEP_CENTI_C,
        .settings_locked = s_run_active,
        .settings_locked_ctx = &s_oven_control,
    };
    const ws_safety_cfg_t safety_cfg = {
        .bus = &s_bus,
        .now_us = ws_board_time_us,
        .force_output_off = s_kill_heater,
        .force_output_off_ctx = NULL,
        .release_output = s_release_heater,
        .release_output_ctx = NULL,
        .settings_locked = s_run_active,
        .settings_locked_ctx = &s_oven_control,
        .limit_floor = {
            .max_temp_centi_c = WS_CFG_SAFETY_FLOOR_MAX_TEMP_CENTI_C,
            .max_runaway_slope_centi_c_per_min = WS_CFG_SAFETY_FLOOR_RUNAWAY_CENTI_C_PER_MIN,
            .sensor_stale_timeout_ms = WS_CFG_SAFETY_FLOOR_STALE_TIMEOUT_MS,
        },
        .max_temp_centi_c = WS_CFG_SAFETY_MAX_TEMP_CENTI_C,
        .max_runaway_slope_centi_c_per_min = WS_CFG_SAFETY_RUNAWAY_CENTI_C_PER_MIN,
        .runaway_window_ms = WS_CFG_SAFETY_RUNAWAY_WINDOW_MS,
        .sensor_stale_timeout_ms = WS_CFG_SAFETY_STALE_TIMEOUT_MS,
        .output_timeout_ms = WS_CFG_SAFETY_OUTPUT_TIMEOUT_MS,
        .no_rise_window_ms = WS_CFG_SAFETY_NO_RISE_WINDOW_MS,
        .no_rise_min_centi_c = WS_CFG_SAFETY_NO_RISE_MIN_CENTI_C,
        .no_rise_duty_percent = WS_CFG_SAFETY_NO_RISE_DUTY_PERCENT,
        .idle_rise_grace_ms = WS_CFG_SAFETY_IDLE_RISE_GRACE_MS,
        .idle_rise_window_ms = WS_CFG_SAFETY_IDLE_RISE_WINDOW_MS,
        .idle_rise_max_centi_c = WS_CFG_SAFETY_IDLE_RISE_MAX_CENTI_C,
    };
    const ws_oven_control_cfg_t oven_cfg = {
        .bus = &s_bus,
        .now_us = ws_board_time_us,
        .heat_allowed = s_heat_allowed,
        .heat_allowed_ctx = &s_safety_monitor,
        .safety_limits = s_safety_limits,
        .safety_limits_ctx = &s_safety_monitor,
        .sample_timeout_ms = WS_CFG_SAFETY_STALE_TIMEOUT_MS,
        .limits = {
            .max_target_centi_c = WS_CFG_PROFILE_MAX_TARGET_CENTI_C,
            .min_ramp_centi_c_per_s = WS_CFG_PROFILE_MIN_RAMP_CENTI_C_PER_S,
            .max_ramp_centi_c_per_s = WS_CFG_PROFILE_MAX_RAMP_CENTI_C_PER_S,
            .max_hold_s = WS_CFG_PROFILE_MAX_HOLD_S,
            .arrive_tol_centi_c = WS_CFG_PROFILE_ARRIVE_TOL_CENTI_C,
            .arrive_timeout_ms = WS_CFG_PROFILE_ARRIVE_TIMEOUT_MS,
            .cool_done_centi_c = WS_CFG_PROFILE_COOL_DONE_CENTI_C,
            .cool_timeout_ms = WS_CFG_PROFILE_COOL_TIMEOUT_MS,
        },
        .temp_margin_centi_c = WS_CFG_PROFILE_TEMP_MARGIN_CENTI_C,
        .ramp_margin_centi_c_per_s = WS_CFG_PROFILE_RAMP_MARGIN_CENTI_C_PER_S,
        .heater = {
            .set_duty = s_oven_set_duty,
            .off = s_oven_heater_off,
            .set_window = s_oven_set_window,
            .ctx = &s_heater,
        },
        .control_period_ms = WS_CFG_CONTROL_PERIOD_MS,
        .gains = {
            .kp_milli = WS_CFG_PID_KP_MILLI,
            .ki_milli = WS_CFG_PID_KI_MILLI,
            .kd_milli = WS_CFG_PID_KD_MILLI,
        },
        .window_ms = WS_CFG_HEATER_WINDOW_MS,
        .window_min_ms = WS_CFG_CONTROL_WINDOW_MIN_MS,
        .window_max_ms = WS_CFG_CONTROL_WINDOW_MAX_MS,
    };

    const ws_isystem_t *temp = ws_temp_sampling_vtable();
    const ws_isystem_t *safety = ws_safety_monitor_vtable();
    const ws_isystem_t *oven = ws_oven_control_vtable();
    if (WS_FAILED(temp->initialize(&s_temp_sampling, &temp_cfg, NULL, 0u)) ||
        WS_FAILED(safety->initialize(&s_safety_monitor, &safety_cfg, NULL, 0u)) ||
        WS_FAILED(oven->initialize(&s_oven_control, &oven_cfg, NULL, 0u)) ||
        WS_FAILED(temp->start(&s_temp_sampling)) || WS_FAILED(safety->start(&s_safety_monitor)) ||
        WS_FAILED(oven->start(&s_oven_control))) {
        s_stop_systems();
        return WS_ERR(ws_app_error_t, WS_APP_SYSTEM_INIT_FAILED, WS_SEVERITY_FATAL,
                      "sensing, safety or oven control startup failed", "ws_app.start");
    }

    if (WS_FAILED(ws_board_watchdog_start(WS_CFG_WATCHDOG_TIMEOUT_MS))) {
        s_stop_systems();
        return WS_ERR(ws_app_error_t, WS_APP_BOARD_INIT_FAILED, WS_SEVERITY_FATAL,
                      "hardware watchdog start failed", "ws_app.start");
    }

    s_running = true;
    s_hello_emitted = false;
    s_abort_seen = false;
    ws_board_led_set(WS_BOARD_LED_STATUS, true);
    ws_board_led_set(WS_BOARD_LED_FAULT, ws_safety_monitor_active_mask(&s_safety_monitor) != 0u);
#if !defined(REFLOW_PLATFORM_HOST)
    s_last_telemetry_ms = (ws_time_ms_t)(ws_board_time_us() / UINT64_C(1000));
#endif

#if WS_CFG_CONSOLE_ENABLE
    (void)ws_board_console_write("reflow_oven: hello world\n");
    (void)ws_board_console_write("last reset: ");
    (void)ws_board_console_write(ws_board_reset_cause());
    (void)ws_board_console_write("\n");
#if defined(REFLOW_FAULT_DRILL)
    ws_board_fault_drill();
#endif
    s_hello_emitted = true;
#endif
    return WS_ERR_OK(ws_app_error_t);
}

ws_app_error_t ws_app_stop(void)
{
    if (!s_running) {
        return WS_ERR(ws_app_error_t, WS_APP_NOT_RUNNING, WS_SEVERITY_RECOVERABLE,
                      "application not running", "ws_app.stop");
    }
    s_stop_systems();
    s_running = false;
    return WS_ERR_OK(ws_app_error_t);
}

ws_app_status_t ws_app_status(void)
{
    uint8_t healthy = 0u;
    uint8_t degraded = 0u;
    const char *detail = NULL;

    if (s_running) {
        /* The last unhealthy one supplies the detail, so safety goes last. */
        const ws_health_status_t health[] = {
            s_oven_control.vtable->health(&s_oven_control),
            s_temp_sampling.vtable->health(&s_temp_sampling),
            s_safety_monitor.vtable->health(&s_safety_monitor),
        };
        for (size_t i = 0u; i < sizeof(health) / sizeof(health[0]); ++i) {
            if (health[i].state == WS_HEALTH_HEALTHY) {
                healthy += 1u;
            } else {
                degraded += 1u;
                detail = health[i].detail;
            }
        }
    }

    const ws_app_status_t st = {
        .running = s_running,
        .healthy_systems = healthy,
        .degraded_systems = degraded,
        .degraded_detail = detail,
    };
    return st;
}

void ws_app_step(void)
{
    if (!s_running) {
        return;
    }
    (void)ws_bus_dispatch(&s_bus);
    const bool sampled_ok = WS_OK(ws_temp_sampling_step(&s_temp_sampling, NULL));
    const bool safety_ok = WS_OK(ws_safety_monitor_step(&s_safety_monitor));
    s_poll_abort_button();
    const bool control_ok = WS_OK(ws_oven_control_step(&s_oven_control));
    if (sampled_ok && safety_ok && control_ok) {
        /* The only feed: sensing, every safety check, and control completed this turn. */
        ws_board_watchdog_feed();
    }
    ws_board_led_set(WS_BOARD_LED_FAULT, ws_safety_monitor_active_mask(&s_safety_monitor) != 0u);

#if defined(REFLOW_PLATFORM_HOST)
    /* On host smoke runs, stop cleanly after emitting the hello banner and one step. */
    if (s_hello_emitted && !s_keep_running) {
        (void)ws_app_stop();
    }
#else
    (void)s_hello_emitted;
#if WS_CFG_CONSOLE_ENABLE
    s_emit_target_telemetry();
#endif
    ws_board_delay_ms(WS_CFG_TEMP_SAMPLE_PERIOD_MS);
#endif
}

_Noreturn void ws_app_panic(const char *reason)
{
    s_kill_heater(NULL);
    ws_board_led_set(WS_BOARD_LED_STATUS, false);
    ws_board_led_set(WS_BOARD_LED_FAULT, true);
    s_running = false;
#if WS_CFG_CONSOLE_ENABLE
    (void)ws_board_console_write("PANIC: ");
    (void)ws_board_console_write(reason != NULL ? reason : "unknown");
    (void)ws_board_console_write("\n");
#else
    (void)reason;
#endif
#if defined(REFLOW_PLATFORM_HOST)
    exit(EXIT_FAILURE);
#else
    /* Heater latched OFF. If the watchdog is already running it resets the MCU from here. */
    for (;;) {
        ws_board_ssr_set(false);
    }
#endif
}
