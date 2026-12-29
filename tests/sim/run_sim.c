/**
 * @file run_sim.c
 * @brief Watch a reflow run: the real application on a simulated oven (P3.S2.T2). Host only.
 *
 * Run through scripts/test.sh --sim-run, or see the usage text below.
 */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <app_test_hooks.h>
#include <reflow_events.h>

#include "app_on_oven.h"

static app_on_oven_t s_sim;
static ws_queue_t s_obs;
WS_BUS_QUEUE_STORAGE(s_obs_storage, 64u, 32u);

static const char *const k_phase[] = { "-", "preheat", "soak", "reflow", "cool" };
static const char *const k_abort[] = {
    "none",    "AbortRun or button", "safety fault", "sensor lost", "too slow", "did not cool down",
    "stopped", "heater inhibited",   "heater fault",
};

static void s_usage(void)
{
    puts("usage: reflow_run_sim [sac305|sn63] [event ...]\n"
         "  button=<s>       press the abort button after <s> seconds\n"
         "  open=<s>         break the thermocouple wire\n"
         "  fallout=<s>      the probe falls out and reads the room\n"
         "  stall=<s>        the main loop hangs for 4 seconds\n"
         "  override=<s>:<C> change the target of the current segment\n"
         "Example: reflow_run_sim sac305 override=200:245");
}

static void s_send(const char *type, const void *payload, size_t len)
{
    const ws_msg_header_t hdr = { .type = type, .source = "run_sim", .correlation_id = 1u };
    if (WS_FAILED(ws_bus_publish(ws_app_test_bus(), &hdr, payload, (uint16_t)len))) {
        printf("       >> %s was not accepted by the bus\n", type);
    }
}

static void s_print_events(void)
{
    ws_msg_header_t hdr = { 0 };
    uint8_t buf[32] = { 0 };
    uint16_t len = 0u;
    while (WS_OK(ws_bus_receive(&s_obs, &hdr, buf, sizeof(buf), &len))) {
        printf("       >> %s", hdr.type);
        if (strcmp(hdr.type, WS_EVT_FAULT_RAISED) == 0) {
            ws_fault_event_t e = { 0 };
            (void)ws_copy_bytes(&e, sizeof(e), buf, sizeof(e));
            printf(": %s", ws_fault_code_str((ws_fault_code_t)e.fault_code));
        } else if (strcmp(hdr.type, WS_EVT_RUN_ABORTED) == 0) {
            ws_run_aborted_msg_t e = { 0 };
            (void)ws_copy_bytes(&e, sizeof(e), buf, sizeof(e));
            printf(": %s", k_abort[e.reason]);
        } else if (strcmp(hdr.type, WS_EVT_RUN_COMPLETED) == 0) {
            ws_run_completed_msg_t e = { 0 };
            (void)ws_copy_bytes(&e, sizeof(e), buf, sizeof(e));
            printf(": peak %.1f C after %u s", (double)e.peak_centi_c / 100.0,
                   (unsigned)(e.duration_ms / 1000u));
        } else if (strcmp(hdr.type, WS_EVT_PHASE_CHANGED) == 0) {
            ws_phase_changed_msg_t e = { 0 };
            (void)ws_copy_bytes(&e, sizeof(e), buf, sizeof(e));
            printf(": %s, target %.0f C", k_phase[e.phase], (double)e.target_centi_c / 100.0);
        } else if (strcmp(hdr.type, WS_EVT_SETPOINT_OVERRIDDEN) == 0) {
            ws_setpoint_overridden_msg_t e = { 0 };
            (void)ws_copy_bytes(&e, sizeof(e), buf, sizeof(e));
            printf(": target %.0f C for this segment", (double)e.target_centi_c / 100.0);
        } else if (strcmp(hdr.type, WS_EVT_COMMAND_REJECTED) == 0) {
            ws_command_rejected_msg_t e = { 0 };
            (void)ws_copy_bytes(&e, sizeof(e), buf, sizeof(e));
            printf(": %s, error %u from %s", e.command, (unsigned)e.error, hdr.source);
        }
        printf("\n");
    }
}

static void s_print_line(uint32_t second)
{
    const ws_oven_control_status_t st = ws_oven_control_status(ws_app_test_oven_control());
    char bar[53];
    for (size_t i = 0u; i < sizeof(bar) - 1u; ++i) {
        bar[i] = ' ';
    }
    bar[sizeof(bar) - 1u] = '\0';
    const int oven = (int)(s_sim.oven.chamber_c / 5.0f);
    const int set = (int)(st.setpoint_centi_c / 500);
    if (st.wants_heat && set >= 0 && set < 52) {
        bar[set] = '|';
    }
    if (oven >= 0 && oven < 52) {
        bar[oven] = '*';
    }
    printf("%5us %-7s set=%5.1f oven=%5.1f duty=%3u%% %s\n", (unsigned)second, k_phase[st.phase],
           (double)st.setpoint_centi_c / 100.0, (double)s_sim.oven.chamber_c,
           (unsigned)(st.duty_permille + 5u) / 10u, bar);
}

typedef struct {
    long button_s;
    long open_s;
    long fallout_s;
    long stall_s;
    long override_s;
    long override_c;
} plan_t;

static bool s_parse(const char *arg, const char *key, long *out)
{
    const size_t n = strlen(key);
    if (strncmp(arg, key, n) != 0) {
        return false;
    }
    char *end = NULL;
    *out = strtol(arg + n, &end, 10);
    return end != arg + n && *end == '\0' && *out >= 0;
}

static bool s_parse_args(int argc, char **argv, uint8_t *profile, plan_t *plan)
{
    for (int i = 1; i < argc; ++i) {
        const char *colon = strchr(argv[i], ':');
        if (strcmp(argv[i], "sac305") == 0) {
            *profile = WS_PROFILE_ID_SAC305;
        } else if (strcmp(argv[i], "sn63") == 0) {
            *profile = WS_PROFILE_ID_SN63PB37;
        } else if (strncmp(argv[i], "override=", 9u) == 0 && colon != NULL) {
            char *end = NULL;
            plan->override_s = strtol(argv[i] + 9, &end, 10);
            if (end == argv[i] + 9 || end != colon || plan->override_s < 0 ||
                !s_parse(colon, ":", &plan->override_c)) {
                return false;
            }
        } else if (!s_parse(argv[i], "button=", &plan->button_s) &&
                   !s_parse(argv[i], "open=", &plan->open_s) &&
                   !s_parse(argv[i], "fallout=", &plan->fallout_s) &&
                   !s_parse(argv[i], "stall=", &plan->stall_s)) {
            return false;
        }
    }
    return true;
}

/** Do what the plan says for this second. */
static void s_play(const plan_t *plan, long second)
{
    if (second == plan->button_s) {
        printf("       >> abort button pressed\n");
        app_on_oven_press_button(true);
    }
    if (second == plan->open_s) {
        printf("       >> thermocouple wire broken\n");
        s_sim.probe_open = true;
    }
    if (second == plan->fallout_s) {
        printf("       >> probe fell out\n");
        s_sim.probe_fell_out = true;
    }
    if (second == plan->override_s) {
        const ws_override_setpoint_cmd_t cmd = {
            .target_centi_c = (ws_temp_centi_c_t)(plan->override_c * 100),
            .actor = { .role = WS_ROLE_OPERATOR, .account_id = 1u },
        };
        s_send(WS_CMD_OVERRIDE_SETPOINT, &cmd, sizeof(cmd));
    }
    if (second == plan->stall_s) {
        printf("       >> main loop hangs\n");
        app_on_oven_pass_time(&s_sim, 4000u);
        printf("       >> 4 s later the SSR is %s; the loop comes back\n",
               ws_board_ssr_is_on() ? "ON (WRONG)" : "OFF");
    }
}

int main(int argc, char **argv)
{
    uint8_t profile = WS_PROFILE_ID_SAC305;
    plan_t plan = { -1, -1, -1, -1, -1, -1 };
    if (!s_parse_args(argc, argv, &profile, &plan)) {
        s_usage();
        return 2;
    }

    app_on_oven_reset(&s_sim);
    ws_app_test_keep_running(true);
    if (WS_FAILED(ws_app_start())) {
        puts("the application did not start");
        return 1;
    }
    static const char *const k_events[] = {
        WS_EVT_RUN_STARTED,         WS_EVT_PHASE_CHANGED, WS_EVT_RUN_COMPLETED,
        WS_EVT_RUN_ABORTED,         WS_EVT_FAULT_RAISED,  WS_EVT_COMMAND_REJECTED,
        WS_EVT_SETPOINT_OVERRIDDEN,
    };
    const ws_queue_cfg_t obs = {
        .depth = 64u,
        .payload_size = 32u,
        .overflow = WS_OVERFLOW_DROP_OLDEST,
        .filters = k_events,
        .filter_count = (uint16_t)(sizeof(k_events) / sizeof(k_events[0])),
        .storage = &s_obs_storage,
    };
    (void)ws_bus_subscribe(ws_app_test_bus(), &obs, &s_obs);
    app_on_oven_turn(&s_sim);
    const ws_profile_cmd_t start = {
        .profile_id = profile,
        .actor = { .role = WS_ROLE_OPERATOR, .account_id = 1u },
    };
    s_send(WS_CMD_START_RUN, &start, sizeof(start));

    puts("'*' is the oven, '|' is the setpoint; the scale runs from 0 to 260 C.");
    bool active = true;
    for (uint32_t second = 0u; active && second < 7200u; ++second) {
        s_play(&plan, (long)second);
        for (uint32_t i = 0u; i < 1000u / WS_CFG_TEMP_SAMPLE_PERIOD_MS; ++i) {
            app_on_oven_turn(&s_sim);
            s_print_events();
        }
        active = ws_oven_control_status(ws_app_test_oven_control()).run_active;
        if (second % 15u == 0u || !active) {
            s_print_line(second);
        }
    }
    printf("SSR is %s.\n", ws_board_ssr_is_on() ? "ON (WRONG)" : "OFF");
    (void)ws_app_stop();
    return ws_board_ssr_is_on() ? 1 : 0;
}
