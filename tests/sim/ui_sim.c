/**
 * @file ui_sim.c
 * @brief The real application on a simulated oven, driven by text lines. Host only.
 *
 * This is the engine behind the browser simulator (scripts/test.sh --sim-ui). It reads one command
 * per line from stdin and answers with JSON lines on stdout, ending with {"type":"done"}. Simulated
 * time only passes in `step <ms>`, so a script always gets the same result. tests/sim/ui/bridge.py
 * paces it and connects it to the browser.
 *
 * Every value it reports comes from the firmware, and only the firmware accepts or refuses a
 * command. See s_execute() for the command list.
 */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <app_test_hooks.h>
#include <reflow_events.h>
#include <temp_sampling.h>

#include "app_on_oven.h"
#include "ui_front.h"

#define MAX_STEP_MS 60000u
#define STALL_MS 5000u /* long enough for F5 */
#define PUSH_ABOVE_C 10.0f /* a runaway or overtemp push stops this far above the F4 limit */

typedef struct {
    app_on_oven_t bench;
    ws_actor_t actor;
    uint32_t stall_ms; /**< The main loop hangs for this much longer. */
    uint32_t button_turns; /**< The abort button is still held for this many turns. */
    uint32_t last_point_s; /**< Last whole second that was reported. */
    bool runaway;
    bool overtemp;
    float cool_to_c; /**< After a repair, cool quickly to this. 0 = no. */

    /* What the screen needs to remember, taken from events. */
    ui_result_t result;
    ui_slope_t slope;

    uint16_t check_mask; /**< Faults present when ClearFault or ResetFault was sent. */
} ui_sim_t;

static ui_sim_t s_ui;
static ws_queue_t s_obs;
WS_BUS_QUEUE_STORAGE(s_obs_storage, 64u, 32u);

static uint32_t s_now_ms(void)
{
    return (uint32_t)(ws_board_time_us() / UINT64_C(1000));
}

static double s_c(ws_temp_centi_c_t centi)
{
    return (double)centi / 100.0;
}

/** Everything that stays the same until the next power cycle, so the page repeats no constant. */
static void s_print_boot(void)
{
    const ws_safety_monitor_t *safety = ws_app_test_safety_monitor();
    const ws_oven_control_t *oven = ws_app_test_oven_control();
    const ws_safety_cfg_t *cfg = &safety->cfg;

    printf("{\"type\":\"boot\",\"profiles\":[");
    ui_print_profile(ws_profile_builtin(WS_PROFILE_ID_SAC305));
    printf(",");
    ui_print_profile(ws_profile_builtin(WS_PROFILE_ID_SN63PB37));
    printf("],\"ram_id\":%u,\"max_segments\":%u,\"faults\":[", (unsigned)WS_PROFILE_ID_RAM,
           (unsigned)WS_PROFILE_MAX_SEGMENTS);
    for (unsigned i = 1u; i <= (unsigned)WS_FAULT_LAST; ++i) {
        printf("%s{\"code\":%u,\"label\":\"%s\",\"name\":\"%s\",\"text\":\"%s\"}",
               (i > 1u) ? "," : "", i, ui_fault((ws_fault_code_t)i)->label,
               ws_fault_code_str((ws_fault_code_t)i), ui_fault((ws_fault_code_t)i)->text);
    }
    printf("],\"limit_min\":[%.0f,%.0f,%u],\"limit_max\":[%.0f,%.0f,%u]",
           s_c(cfg->limit_floor.max_temp_centi_c),
           s_c(cfg->limit_floor.max_runaway_slope_centi_c_per_min),
           (unsigned)cfg->limit_floor.sensor_stale_timeout_ms,
           s_c(safety->ceiling.max_temp_centi_c),
           s_c(safety->ceiling.max_runaway_slope_centi_c_per_min),
           (unsigned)safety->ceiling.sensor_stale_timeout_ms);
    printf(",\"fixed\":{\"f5_ms\":%u,\"f15_c\":%.0f,\"f15_ms\":%u,\"f15_duty\":%u,"
           "\"f16_c\":%.0f,\"f16_ms\":%u,\"f16_grace_ms\":%u}",
           (unsigned)cfg->output_timeout_ms, s_c(cfg->no_rise_min_centi_c),
           (unsigned)cfg->no_rise_window_ms, (unsigned)cfg->no_rise_duty_percent,
           s_c(cfg->idle_rise_max_centi_c), (unsigned)cfg->idle_rise_window_ms,
           (unsigned)cfg->idle_rise_grace_ms);
    printf(",\"window_min\":%u,\"window_max\":%u,\"cal_max\":%.0f,\"cool_c\":%.0f,"
           "\"max_hold_s\":%u,\"min_ramp\":%.2f,\"power_w\":%.0f}\n",
           (unsigned)oven->cfg.window_min_ms, (unsigned)oven->cfg.window_max_ms,
           s_c(WS_TEMP_CAL_LIMIT_CENTI_C), s_c(oven->cfg.limits.cool_done_centi_c),
           (unsigned)oven->cfg.limits.max_hold_s,
           (double)oven->cfg.limits.min_ramp_centi_c_per_s / 100.0,
           (double)s_ui.bench.oven.power_w);
}

static void s_print_injections(void)
{
    const app_on_oven_t *b = &s_ui.bench;
    const struct {
        const char *name;
        bool active;
    } k_list[] = {
        { "open", b->probe_open },       { "short", b->probe_short },
        { "stale", b->sensor_dead },     { "fallout", b->probe_fell_out },
        { "stall", s_ui.stall_ms > 0u }, { "stuck", b->heater_stuck_on },
        { "runaway", s_ui.runaway },     { "overtemp", s_ui.overtemp },
    };
    bool first = true;
    printf(",\"inject\":[");
    for (size_t i = 0u; i < sizeof(k_list) / sizeof(k_list[0]); ++i) {
        if (k_list[i].active) {
            printf("%s\"%s\"", first ? "" : ",", k_list[i].name);
            first = false;
        }
    }
    printf("]");
}

static void s_print_more(void)
{
    printf(",\"chamber\":%.2f,\"element\":%.2f,\"room\":%.1f", (double)s_ui.bench.oven.chamber_c,
           (double)s_ui.bench.oven.element_c, (double)s_ui.bench.oven.room_c);
    s_print_injections();
}

static void s_print_frame(bool point)
{
    /* The same values that host_link sends to a computer. */
    const ws_host_link_source_t *source = &ws_app_test_host_link()->cfg.source;
    ws_proto_telemetry_t telemetry = { 0 };
    ws_proto_settings_t settings = { 0 };
    source->telemetry(&telemetry);
    source->settings(&settings);
    const ui_frame_t frame = {
        .t_ms = s_now_ms(),
        .point = point,
        .telemetry = &telemetry,
        .settings = &settings,
        .slope = &s_ui.slope,
        .result = &s_ui.result,
        .ssr_on_ms = s_ui.bench.ssr_on_ms,
        .link_health = "HEALTHY",
        .actor = s_ui.actor,
        .print_more = s_print_more,
    };
    ui_print_frame(&frame);
}

/* ---------------------------------------------------------------------------
 * Bus events.
 * --------------------------------------------------------------------------- */

/** The two messages that never stop: log only one a second. */
static bool s_take_tick_event(const char *type, const ws_proto_message_t *m, uint16_t len,
                              bool log_ticks)
{
    if (strcmp(type, WS_EVT_TEMPERATURE_SAMPLED) == 0) {
        ws_temp_sample_msg_t e = { 0 };
        if (len == sizeof(e) && ws_copy_bytes(&e, sizeof(e), m, len)) {
            ui_slope_add(&s_ui.slope, e.sample_time_ms, e.validity, e.temp_centi_c);
            if (log_ticks) {
                ui_log("tick", "info", type, "%.2f C, %s", s_c(e.temp_centi_c),
                       ui_validity_name(e.validity));
            }
        }
        return true;
    }
    if (strcmp(type, WS_EVT_HEATER_WINDOW_UPDATED) == 0) {
        ws_heater_window_msg_t e = { 0 };
        if (len == sizeof(e) && ws_copy_bytes(&e, sizeof(e), m, len)) {
            ui_log("tick", "info", type, "%s, duty %u %%, window %u ms",
                   (e.output_commanded_on != 0u) ? "ON" : "OFF", (unsigned)e.duty_percent,
                   (unsigned)e.window_ms);
        }
        return true;
    }
    return false;
}

static void s_drain_events(bool log_ticks)
{
    ws_msg_header_t hdr = { 0 };
    ws_proto_message_t m;
    uint16_t len = 0u;
    while (WS_OK(ws_bus_receive(&s_obs, &hdr, &m, (uint16_t)sizeof(m), &len))) {
        if (s_take_tick_event(hdr.type, &m, len, log_ticks)) {
            continue;
        }
        const uint8_t type = ws_proto_type_id(hdr.type);
        const char *source = (hdr.source != NULL) ? hdr.source : "?";
        if (type == WS_PROTO_NONE || len != ws_proto_message_size(type) ||
            !ui_log_event(s_now_ms(), type, source, &m, &s_ui.result)) {
            ui_log("sim", "info", hdr.type,
                   " "); /* a later phase's event still shows up, by name */
        } else if (type == WS_PROTO_PROFILE_SAVED) {
            ui_print_custom_profile(&ws_app_test_oven_control()->ram_profile);
        }
    }
}

/* ---------------------------------------------------------------------------
 * Time.
 * --------------------------------------------------------------------------- */

static void s_turn(void)
{
    app_on_oven_t *bench = &s_ui.bench;
    const ws_safety_limits_t lim = ws_safety_monitor_limits(ws_app_test_safety_monitor());
    bench->push_c_per_s = s_ui.overtemp ? 40.0f : (s_ui.runaway ? 6.0f : 0.0f);
    bench->push_until_c = ((float)lim.max_temp_centi_c / 100.0f) + PUSH_ABOVE_C;

    if (bench->oven.chamber_c > s_ui.cool_to_c && s_ui.cool_to_c > 0.0f) {
        /* 40 C/s. A single jump would look like sensor noise to the firmware. */
        bench->oven.chamber_c -= 4.0f;
        bench->oven.element_c = bench->oven.chamber_c;
    } else {
        s_ui.cool_to_c = 0.0f;
    }

    if (s_ui.stall_ms > 0u) {
        /* Hanging: time passes and the heater interrupt runs, but the main loop does not. */
        app_on_oven_pass_time(bench, WS_CFG_TEMP_SAMPLE_PERIOD_MS);
        s_ui.stall_ms -= WS_CFG_TEMP_SAMPLE_PERIOD_MS;
        if (s_ui.stall_ms == 0u) {
            ui_log("sim", "info", "SimInject", "The main loop runs again.");
        }
    } else {
        app_on_oven_press_button(s_ui.button_turns > 0u);
        s_ui.button_turns -= (s_ui.button_turns > 0u) ? 1u : 0u;
        const uint16_t mask_before = s_ui.check_mask;
        const bool check = mask_before != UINT16_MAX;
        s_ui.check_mask = UINT16_MAX;
        app_on_oven_turn(bench);
        s_drain_events(s_now_ms() / 1000u != s_ui.last_point_s);
        if (check) {
            const ws_safety_monitor_t *safety = ws_app_test_safety_monitor();
            ui_log_faults_left(mask_before, ws_safety_monitor_active_mask(safety),
                               safety->reset_required_mask);
        }
    }
}

static void s_step(uint32_t ms)
{
    bool reported = false;
    for (uint32_t passed = 0u; passed < ms; passed += WS_CFG_TEMP_SAMPLE_PERIOD_MS) {
        s_turn();
        const uint32_t second = s_now_ms() / 1000u;
        reported = second != s_ui.last_point_s;
        if (reported) {
            s_ui.last_point_s = second;
            s_print_frame(true);
        }
    }
    if (!reported) {
        s_print_frame(false);
    }
}

/* ---------------------------------------------------------------------------
 * Commands.
 * --------------------------------------------------------------------------- */

static void s_send(const ui_command_t *cmd)
{
    const char *type = ws_proto_type_name(cmd->type);
    if (cmd->type == WS_PROTO_CLEAR_FAULT || cmd->type == WS_PROTO_RESET_FAULT) {
        s_ui.check_mask = ws_safety_monitor_active_mask(ws_app_test_safety_monitor());
    }
    const ws_msg_header_t hdr = { .type = type, .source = "ui_sim", .correlation_id = 1u };
    if (WS_FAILED(ws_bus_publish(ws_app_test_bus(), &hdr, &cmd->message,
                                 (uint16_t)ws_proto_message_size(cmd->type)))) {
        ui_log("sim", "err", "Bus", "The command queue is full; the command was not delivered.");
    }
}

static bool s_cmd_inject(const ui_words_t *w)
{
    app_on_oven_t *b = &s_ui.bench;
    const char *what = NULL;
    if (w->count != 2u) {
        return false;
    }
    if (ui_is(w, 1u, "open")) {
        b->probe_open = true;
        what = "Thermocouple wire broken.";
    } else if (ui_is(w, 1u, "short")) {
        b->probe_short = true;
        what = "Thermocouple shorted to ground.";
    } else if (ui_is(w, 1u, "noise")) {
        b->noise_once = true;
        what = "One reading is 65 C too high.";
    } else if (ui_is(w, 1u, "spi")) {
        b->spi_error_once = true;
        what = "One SPI transfer fails.";
    } else if (ui_is(w, 1u, "stale")) {
        b->sensor_dead = true;
        what = "The sensor chip stops answering.";
    } else if (ui_is(w, 1u, "fallout")) {
        b->probe_fell_out = true;
        what = "The probe fell out and reads the room.";
    } else if (ui_is(w, 1u, "stall")) {
        s_ui.stall_ms = STALL_MS;
        what =
            "The main loop hangs for 5 s. On the board the watchdog resets the MCU after about 1 "
            "s; here the loop comes back, so F5 can be seen.";
    } else if (ui_is(w, 1u, "stuck")) {
        b->heater_stuck_on = true;
        what = "The SSR is welded: the oven heats whatever the pin says.";
    } else if (ui_is(w, 1u, "runaway")) {
        s_ui.runaway = true;
        what = "The oven heats 6 C/s faster than it should.";
    } else if (ui_is(w, 1u, "overtemp")) {
        s_ui.overtemp = true;
        what = "The oven is pushed past the F4 limit.";
    } else {
        return false;
    }
    s_ui.cool_to_c = 0.0f;
    ui_log("sim", "warn", "SimInject", "%s", what);
    return true;
}

/** Repair everything that was injected. The faults stay until they are cleared. */
static void s_restore(void)
{
    app_on_oven_t *b = &s_ui.bench;
    b->probe_open = false;
    b->probe_short = false;
    b->sensor_dead = false;
    b->probe_fell_out = false;
    b->noise_once = false;
    b->spi_error_once = false;
    b->heater_stuck_on = false;
    s_ui.runaway = false;
    s_ui.overtemp = false;
    s_ui.stall_ms = 0u;

    /* Do not make people wait for an oven above the F4 limit. F4 looks at the reading with and
     * without the offset, so a positive offset needs a cooler oven. */
    const ws_safety_limits_t lim = ws_safety_monitor_limits(ws_app_test_safety_monitor());
    ws_proto_settings_t settings = { 0 };
    ws_app_test_host_link()->cfg.source.settings(&settings);
    const ws_temp_centi_c_t offset =
        (settings.cal_offset_centi_c > 0) ? settings.cal_offset_centi_c : 0;
    const float limit_c = (float)(lim.max_temp_centi_c - offset) / 100.0f;
    if (b->oven.chamber_c > limit_c - 1.0f) {
        s_ui.cool_to_c = limit_c - 20.0f;
    }
    ui_log("sim", "ok", "SimInject",
           "Sensor, heater and loop repaired. Clear or reset the faults next.");
}

static bool s_execute(const ui_words_t *w)
{
    double ms = 0.0;
    ui_command_t cmd;
    if (ui_is(w, 0u, "step")) {
        if (w->count != 2u || !ui_number(w->word[1], 1.0, (double)MAX_STEP_MS, &ms)) {
            return false;
        }
        s_step((uint32_t)ms);
        return true;
    }
    if (ui_is(w, 0u, "inject")) {
        return s_cmd_inject(w);
    }
    if (ui_parse_role(w, &s_ui.actor)) {
        s_print_frame(false);
        return true;
    }
    if (ui_is(w, 0u, "button") && w->count == 1u) {
        s_ui.button_turns = 2u;
        ui_log("sim", "warn", "Button", "B1 pressed for 0.2 s.");
        return true;
    }
    if (ui_is(w, 0u, "restore") && w->count == 1u) {
        s_restore();
        return true;
    }
    if (ui_parse_command(w, s_ui.actor, &cmd)) {
        s_send(&cmd);
        return true;
    }
    return false;
}

static bool s_boot(void)
{
    app_on_oven_reset(&s_ui.bench);
    s_ui.actor = (ws_actor_t){ .role = WS_ROLE_OPERATOR, .account_id = 1u };
    s_ui.result.outcome = "IDLE";
    ui_init(s_now_ms, false);
    s_ui.check_mask = UINT16_MAX;
    ws_app_test_keep_running(true);
    if (WS_FAILED(ws_app_start())) {
        return false;
    }
    /* No filter: whatever the firmware announces is shown. Every event fits 32 bytes. */
    const ws_queue_cfg_t obs = {
        .depth = 64u,
        .payload_size = 32u,
        .overflow = WS_OVERFLOW_DROP_OLDEST,
        .storage = &s_obs_storage,
    };
    return WS_OK(ws_bus_subscribe(ws_app_test_bus(), &obs, &s_obs));
}

int main(void)
{
    if (!s_boot()) {
        ui_log("sim", "err", "Boot", "The application did not start.");
        return 1;
    }
    s_print_boot();
    s_step(WS_CFG_TEMP_SAMPLE_PERIOD_MS);
    puts("{\"type\":\"done\"}");
    (void)fflush(stdout);

    static char s_line[512];
    while (fgets(s_line, (int)sizeof(s_line), stdin) != NULL) {
        ui_words_t w = { 0 };
        ui_split(s_line, &w);
        if (w.count > 0u && !s_execute(&w)) {
            ui_log("sim", "warn", "Input",
                   "Unknown command, or a value that is missing or not a number.");
        }
        puts("{\"type\":\"done\"}");
        (void)fflush(stdout);
    }
    (void)ws_app_stop();
    return 0;
}
