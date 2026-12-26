/**
 * @file phase0_sim.c
 * @brief Phase 0 Host Simulation Harness — human-observable pre-bench verification.
 *
 * Exercises the real Phase 0 stack (ws-error, ws-bus, ws-hal-stm32f7 fakes,
 * ws_board, and reflow_core/app_api) so a human can inspect actual hardware
 * bring-up state, watch bus message routing and overflow policies live, steer
 * 64-bit simulated time across the 32-bit wrap boundary, inject faults, read
 * the exact error wording/severity/source, and verify clean recovery — BEFORE
 * flashing anything to the STM32F746G-DISCO.
 *
 * Host-only target (`reflow_sim`); never compiled into target firmware.
 * Run via:
 *   scripts/test.sh --sim         (interactive REPL)
 *   scripts/test.sh --sim-demo    (non-interactive guided walkthrough)
 */
#define _POSIX_C_SOURCE 200809L /* fork, waitpid */

#include <ctype.h>
#include <inttypes.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#include <app_cfg.h>
#include <board.h>
#include <board_pins.h>
#include <reflow_events.h>
#include <safety_monitor.h>
#include <temp_sampling.h>
#include <user_api.h>
#include <ws/bus/bus.h>
#include <ws/drivers/max31855/max31855.h>
#include <ws/error/error.h>
#include <ws/hal/stm32f7/gpio.h>
#include <ws/hal/stm32f7/rcc.h>
#include <ws/hal/stm32f7/spi.h>
#include <ws/hal/stm32f7/timebase.h>
#include <ws/hal/stm32f7/uart.h>

#define SIM_LINE_MAX 256u
#define SIM_PAYLOAD_MAX 96u
#define SIM_TYPE_POOL_COUNT 32u
#define SIM_TYPE_NAME_MAX 48u

static char s_type_pool[SIM_TYPE_POOL_COUNT][SIM_TYPE_NAME_MAX];
static size_t s_type_pool_len = 0u;

/**
 * @brief Intern a message type name into stable static storage.
 *
 * ws_msg_header_t.type stores a pointer to a static string literal (no heap),
 * so interactive REPL input buffers must be interned before publishing.
 */
static const char *s_intern_type(const char *raw)
{
    if (raw == NULL) {
        return NULL;
    }
    for (size_t i = 0u; i < s_type_pool_len; ++i) {
        if (strcmp(s_type_pool[i], raw) == 0) {
            return s_type_pool[i];
        }
    }
    const size_t idx = s_type_pool_len % SIM_TYPE_POOL_COUNT;
    if (s_type_pool_len < SIM_TYPE_POOL_COUNT) {
        s_type_pool_len += 1u;
    }
    size_t n = strlen(raw);
    if (n >= SIM_TYPE_NAME_MAX) {
        n = SIM_TYPE_NAME_MAX - 1u;
    }
    for (size_t j = 0u; j < n; ++j) {
        s_type_pool[idx][j] = raw[j];
    }
    s_type_pool[idx][n] = '\0';
    return s_type_pool[idx];
}

/* ---------------------------------------------------------------------------
 * Simulated Phase-0 bus preview topology (3 distinct subscribers/policies).
 * --------------------------------------------------------------------------- */

static const char *const k_control_filters[] = { "TemperatureSampled", "FaultRaised" };
static const char *const k_display_filters[] = { "TemperatureSampled", "RunStateChanged" };

WS_BUS_QUEUE_STORAGE(s_control_store, 3u, SIM_PAYLOAD_MAX);
WS_BUS_QUEUE_STORAGE(s_logger_store, 4u, SIM_PAYLOAD_MAX);
WS_BUS_QUEUE_STORAGE(s_display_store, 2u, SIM_PAYLOAD_MAX);

static const ws_bus_cfg_t k_sim_bus_cfg = {
    .max_subscribers = 4u,
    .now_us = ws_time_us,
};

static ws_bus_t s_sim_bus;
static ws_queue_t s_q_control;
static ws_queue_t s_q_logger;
static ws_queue_t s_q_display;
static ws_uart_t s_sim_uart1;
static bool s_booted = false;

/* Phase 2 live sensing + safety simulation harness (real max31855 + temp_sampling +
 * safety_monitor). */
static ws_bus_t s_p2_bus;
static ws_queue_t s_p2_obs_queue;
WS_BUS_QUEUE_STORAGE(s_p2_obs_store, 16u, 32u);
static ws_max31855_t s_thermocouple;
static ws_temp_sampling_t s_p2_temp;
static ws_safety_monitor_t s_p2_safety;

static const ws_bus_cfg_t k_p2_bus_cfg = {
    .max_subscribers = 4u,
    .now_us = ws_board_time_us,
};

static void s_p2_force_ssr_off(void *ctx)
{
    (void)ctx;
    ws_board_ssr_set(false);
}

static uint32_t s_p2_pack_frame(int32_t tc_quarters, int32_t int_sixteenths, uint8_t fault_bits)
{
    const uint32_t u14 = ((uint32_t)tc_quarters) & 0x3FFFu;
    const uint32_t u12 = ((uint32_t)int_sixteenths) & 0x0FFFu;
    const uint32_t fault_summary = ((fault_bits & 0x07u) != 0u) ? (1u << 16) : 0u;
    return (u14 << 18) | fault_summary | (u12 << 4) | (uint32_t)(fault_bits & 0x07u);
}

static void s_p2_queue_spi_frame(uint32_t frame)
{
    const uint8_t b[4] = {
        (uint8_t)(frame >> 24),
        (uint8_t)(frame >> 16),
        (uint8_t)(frame >> 8),
        (uint8_t)frame,
    };
    ws_spi_fake_queue_rx(WS_BOARD_MAX31855_SPI, b, sizeof(b));
}

static void s_p2_init(void)
{
    s_p2_bus = (ws_bus_t){ 0 };
    s_p2_obs_queue = (ws_queue_t){ 0 };
    ws_max31855_cfg_t sensor_cfg = { .timeout_ms = WS_CFG_SPI_TIMEOUT_MS };
    (void)ws_board_thermocouple_spi_init(&sensor_cfg.spi);
    (void)ws_max31855_init(&s_thermocouple, &sensor_cfg);
    (void)ws_bus_init(&s_p2_bus, &k_p2_bus_cfg);

    const ws_queue_cfg_t obs_cfg = {
        .depth = 16u,
        .payload_size = 32u,
        .overflow = WS_OVERFLOW_DROP_OLDEST,
        .filters = NULL,
        .filter_count = 0u,
        .storage = &s_p2_obs_store,
    };
    (void)ws_bus_subscribe(&s_p2_bus, &obs_cfg, &s_p2_obs_queue);

    const ws_temp_sampling_cfg_t tcfg = {
        .bus = &s_p2_bus,
        .now_us = ws_board_time_us,
        .reader = ws_temp_read_max31855,
        .reader_ctx = &s_thermocouple,
        .sample_period_ms = WS_CFG_TEMP_SAMPLE_PERIOD_MS,
        .filter_window = 1u,
        .cal_offset_centi_c = 0,
        .max_step_centi_c = 0,
    };
    const ws_safety_cfg_t scfg = {
        .bus = &s_p2_bus,
        .now_us = ws_board_time_us,
        .force_output_off = s_p2_force_ssr_off,
        .force_output_off_ctx = NULL,
        .max_temp_centi_c = WS_CFG_SAFETY_MAX_TEMP_CENTI_C,
        .max_runaway_slope_centi_c_per_min = WS_CFG_SAFETY_RUNAWAY_CENTI_C_PER_MIN,
        .runaway_window_ms = WS_CFG_SAFETY_RUNAWAY_WINDOW_MS,
        .sensor_stale_timeout_ms = WS_CFG_SAFETY_STALE_TIMEOUT_MS,
        .output_timeout_ms = WS_CFG_SAFETY_OUTPUT_TIMEOUT_MS,
    };
    s_p2_temp = (ws_temp_sampling_t){ 0 };
    (void)ws_temp_sampling_setup(&s_p2_temp, &tcfg);
    s_p2_safety = (ws_safety_monitor_t){ 0 };
    (void)ws_safety_monitor_setup(&s_p2_safety, &scfg);
    (void)s_p2_temp.vtable->initialize(&s_p2_temp, NULL, NULL, 0u);
    (void)s_p2_safety.vtable->initialize(&s_p2_safety, NULL, NULL, 0u);
    (void)s_p2_temp.vtable->start(&s_p2_temp);
    (void)s_p2_safety.vtable->start(&s_p2_safety);

    /* Drain startup HealthChanged events. */
    ws_msg_header_t h = { 0 };
    uint8_t dummy[32];
    uint16_t l = 0u;
    while (WS_OK(ws_bus_receive(&s_p2_obs_queue, &h, dummy, sizeof(dummy), &l))) {
    }
}

static void s_p2_print_events(void)
{
    ws_msg_header_t hdr = { 0 };
    uint8_t buf[32];
    uint16_t len = 0u;
    while (WS_OK(ws_bus_receive(&s_p2_obs_queue, &hdr, buf, sizeof(buf), &len))) {
        if (hdr.type == NULL) {
            continue;
        }
        if (strcmp(hdr.type, WS_EVT_TEMPERATURE_SAMPLED) == 0 &&
            len == (uint16_t)sizeof(ws_temp_sample_msg_t)) {
            ws_temp_sample_msg_t m = { 0 };
            (void)ws_copy_bytes(&m, sizeof(m), buf, sizeof(m));
            printf("    [BUS] TemperatureSampled: tc=%.2f C cjc=%.2f C validity=%u t=%u ms\n",
                   (double)m.temp_centi_c / 100.0, (double)m.internal_centi_c / 100.0,
                   (unsigned)m.validity, (unsigned)m.sample_time_ms);
        } else if (strcmp(hdr.type, WS_EVT_FAULT_RAISED) == 0 &&
                   len == (uint16_t)sizeof(ws_fault_event_t)) {
            ws_fault_event_t e = { 0 };
            (void)ws_copy_bytes(&e, sizeof(e), buf, sizeof(e));
            printf("    [BUS] FaultRaised: code=%s severity=%s requires_reset=%s detail=%d\n",
                   ws_fault_code_str((ws_fault_code_t)e.fault_code),
                   ws_severity_str((ws_severity_t)e.severity), e.requires_reset ? "YES" : "no",
                   (int)e.detail_value);
        } else if (strcmp(hdr.type, WS_EVT_FAULT_CLEARED) == 0 &&
                   len == (uint16_t)sizeof(ws_fault_event_t)) {
            ws_fault_event_t e = { 0 };
            (void)ws_copy_bytes(&e, sizeof(e), buf, sizeof(e));
            printf("    [BUS] FaultCleared: code=%s cid=%" PRIu32 " actor_role=%u\n",
                   ws_fault_code_str((ws_fault_code_t)e.fault_code), hdr.correlation_id,
                   (unsigned)e.actor.role);
        }
    }
    printf("    [SAFE] output_allowed=%s  %s_SSR=%s  active_fault_mask=0x%04X\n",
           ws_safety_monitor_is_output_allowed(&s_p2_safety) ? "YES" : "NO", WS_BOARD_SSR_NAME,
           ws_board_ssr_is_on() ? "ON" : "OFF",
           (unsigned)ws_safety_monitor_active_mask(&s_p2_safety));
}

static void s_cmd_sensor(const char *arg)
{
    if (arg == NULL) {
        printf("  usage: sensor <temp_c | open | short_gnd | short_vcc | noise | spi_err>\n");
        return;
    }
    ws_timebase_fake_advance_us(UINT64_C(100000));
    if (strcmp(arg, "open") == 0) {
        s_p2_queue_spi_frame(s_p2_pack_frame(0, 400, WS_MAX31855_FLAG_OC));
    } else if (strcmp(arg, "short_gnd") == 0) {
        s_p2_queue_spi_frame(s_p2_pack_frame(0, 400, WS_MAX31855_FLAG_SCG));
    } else if (strcmp(arg, "short_vcc") == 0) {
        s_p2_queue_spi_frame(s_p2_pack_frame(0, 400, WS_MAX31855_FLAG_SCV));
    } else if (strcmp(arg, "noise") == 0) {
        s_p2_queue_spi_frame(0xFFFFFFFFu);
    } else if (strcmp(arg, "spi_err") == 0) {
        ws_spi_fake_set_timeout(WS_BOARD_MAX31855_SPI, true);
    } else {
        const double tc_c = strtod(arg, NULL);
        const int32_t quarters = (int32_t)(tc_c * 4.0);
        s_p2_queue_spi_frame(s_p2_pack_frame(quarters, 400, 0u));
    }
    (void)ws_temp_sampling_step(&s_p2_temp, NULL);
    ws_spi_fake_set_timeout(WS_BOARD_MAX31855_SPI, false);
    (void)ws_safety_monitor_step(&s_p2_safety);
    s_p2_print_events();
}

static void s_cmd_heater(const char *arg)
{
    if (arg == NULL) {
        printf("  usage: heater <on|off>\n");
        return;
    }
    const bool on = (strcmp(arg, "on") == 0);
    const ws_heater_window_msg_t msg = {
        .output_commanded_on = on ? 1u : 0u,
        .duty_percent = on ? 80u : 0u,
        .window_ms = 2000u,
        .update_time_ms = (ws_time_ms_t)(ws_board_time_us() / UINT64_C(1000)),
    };
    const ws_msg_header_t hdr = {
        .type = WS_EVT_HEATER_WINDOW_UPDATED,
        .source = "sim_oven_control",
        .timestamp_us = 0u,
        .correlation_id = 0u,
        .expects_response = false,
    };
    if (on && ws_safety_monitor_is_output_allowed(&s_p2_safety)) {
        ws_board_ssr_set(true);
    } else if (!on) {
        ws_board_ssr_set(false);
    }
    (void)ws_bus_publish(&s_p2_bus, &hdr, &msg, (uint16_t)sizeof(msg));
    (void)ws_safety_monitor_step(&s_p2_safety);
    s_p2_print_events();
}

static void s_cmd_fault_action(bool is_reset)
{
    const ws_fault_cmd_t cmd = {
        .fault_code = (uint16_t)WS_FAULT_NONE,
        .actor = { .role = (uint8_t)(is_reset ? WS_ROLE_ADMIN : WS_ROLE_OPERATOR),
                   .account_id = 1u },
    };
    const ws_msg_header_t hdr = {
        .type = is_reset ? WS_CMD_RESET_FAULT : WS_CMD_CLEAR_FAULT,
        .source = "sim_operator",
        .timestamp_us = 0u,
        .correlation_id = ws_bus_next_correlation(&s_p2_bus),
        .expects_response = true,
    };
    (void)ws_bus_publish(&s_p2_bus, &hdr, &cmd, (uint16_t)sizeof(cmd));
    (void)ws_safety_monitor_step(&s_p2_safety);
    s_p2_print_events();
}

static void s_print_banner(const char *title);

static void s_run_phase2_demo(void)
{
    s_print_banner(
        "SCENARIO 7: Phase 2 Sensing & Safety (MAX31855 -> temp_sampling -> safety F1-F5)");
    s_p2_init();

    printf("  [F1] Normal room temp (25.00 C) -> heater ON -> open thermocouple -> PI2 SSR OFF:\n");
    s_cmd_sensor("25.0");
    s_cmd_heater("on");
    s_cmd_sensor("open");
    printf("  Attempt ClearFault while still OPEN (must stay tripped):\n");
    s_cmd_fault_action(false);
    printf("  Reconnect thermocouple (25.50 C) -> ClearFault succeeds:\n");
    s_cmd_sensor("25.5");
    s_cmd_fault_action(false);

    printf("\n  [F2] Sensor stale (advance 1000 ms without sampling) -> SENSOR_STALE + PI2 OFF:\n");
    s_cmd_heater("on");
    ws_timebase_fake_advance_us(UINT64_C(1000000));
    (void)ws_safety_monitor_step(&s_p2_safety);
    s_p2_print_events();
    s_cmd_sensor("26.0");
    s_cmd_fault_action(false);

    printf("\n  [F3] Runaway slope while heating (+6.0 C / 1 s = 360 C/min > 240 C/min):\n");
    s_cmd_heater("on");
    s_cmd_sensor("50.0");
    ws_timebase_fake_advance_us(UINT64_C(900000));
    s_cmd_sensor("56.0");
    printf("  Plain ClearFault refused for latched runaway; explicit ResetFault clears:\n");
    s_cmd_fault_action(false);
    s_cmd_fault_action(true);

    printf("\n  [F4] Overtemp (285.00 C > 280.00 C) -> OVERTEMP + PI2 OFF; cools to 240 C:\n");
    s_cmd_heater("on");
    s_cmd_sensor("285.0");
    s_cmd_sensor("240.0");
    s_cmd_fault_action(false);

    printf("\n  [F5] Control loop stall (heater ON, no window refresh for 5000 ms) -> "
           "OUTPUT_TIMEOUT:\n");
    s_cmd_heater("on");
    for (int i = 0; i < 10; ++i) {
        ws_timebase_fake_advance_us(UINT64_C(400000));
        s_cmd_sensor("120.0");
    }
    s_cmd_fault_action(false);
}

typedef struct {
    const char *name;
    ws_queue_t *queue;
    const char *role;
} sim_sub_view_t;

static const sim_sub_view_t k_subs[] = {
    { "control", &s_q_control,
      "events=[TemperatureSampled, FaultRaised], cmds=[StartRun, AbortRun]" },
    { "logger", &s_q_logger, "events=[* wildcard], cmds=none" },
    { "display", &s_q_display, "events=[TemperatureSampled, RunStateChanged], cmds=none" },
};

/* ---------------------------------------------------------------------------
 * Formatting helpers (human-readable diagnostics, never opaque numbers).
 * --------------------------------------------------------------------------- */

static const char *s_overflow_str(ws_overflow_t policy)
{
    switch (policy) {
    case WS_OVERFLOW_DROP_OLDEST:
        return "DROP_OLDEST";
    case WS_OVERFLOW_DROP_NEWEST:
        return "DROP_NEWEST";
    case WS_OVERFLOW_REJECT:
        return "REJECT";
    default:
        return "UNKNOWN";
    }
}

static const char *s_gpio_mode_str(ws_gpio_mode_t mode)
{
    switch (mode) {
    case WS_GPIO_MODE_INPUT:
        return "INPUT";
    case WS_GPIO_MODE_OUTPUT_PP:
        return "OUT_PP";
    case WS_GPIO_MODE_OUTPUT_OD:
        return "OUT_OD";
    case WS_GPIO_MODE_ALTERNATE:
        return "ALT_FN";
    case WS_GPIO_MODE_ANALOG:
        return "ANALOG";
    default:
        return "?";
    }
}

static const char *s_gpio_pull_str(ws_gpio_pull_t pull)
{
    switch (pull) {
    case WS_GPIO_PULL_NONE:
        return "NONE";
    case WS_GPIO_PULL_UP:
        return "PULL_UP";
    case WS_GPIO_PULL_DOWN:
        return "PULL_DOWN";
    default:
        return "?";
    }
}

static const char *s_bus_code_str(ws_bus_err_t code)
{
    switch (code) {
    case WS_BUS_OK:
        return "WS_BUS_OK";
    case WS_BUS_BAD_CONFIG:
        return "WS_BUS_BAD_CONFIG";
    case WS_BUS_FULL:
        return "WS_BUS_FULL";
    case WS_BUS_REJECTED:
        return "WS_BUS_REJECTED";
    case WS_BUS_EMPTY:
        return "WS_BUS_EMPTY";
    case WS_BUS_NO_SLOT:
        return "WS_BUS_NO_SLOT";
    case WS_BUS_PAYLOAD_TOO_LARGE:
        return "WS_BUS_PAYLOAD_TOO_LARGE";
    case WS_BUS_DUPLICATE_HANDLER:
        return "WS_BUS_DUPLICATE_HANDLER";
    case WS_BUS_BUFFER_TOO_SMALL:
        return "WS_BUS_BUFFER_TOO_SMALL";
    default:
        return "WS_BUS_UNKNOWN";
    }
}

static const char *s_uart_code_str(ws_uart_err_t code)
{
    switch (code) {
    case WS_UART_OK:
        return "WS_UART_OK";
    case WS_UART_BAD_CONFIG:
        return "WS_UART_BAD_CONFIG";
    case WS_UART_TIMEOUT:
        return "WS_UART_TIMEOUT";
    case WS_UART_NO_DATA:
        return "WS_UART_NO_DATA";
    case WS_UART_OVERRUN:
        return "WS_UART_OVERRUN";
    case WS_UART_RX_ERROR:
        return "WS_UART_RX_ERROR";
    default:
        return "WS_UART_UNKNOWN";
    }
}

static const char *s_rcc_code_str(ws_rcc_err_t code)
{
    switch (code) {
    case WS_RCC_OK:
        return "WS_RCC_OK";
    case WS_RCC_BAD_FREQ:
        return "WS_RCC_BAD_FREQ";
    case WS_RCC_BAD_PORT:
        return "WS_RCC_BAD_PORT";
    case WS_RCC_BAD_PERIPH:
        return "WS_RCC_BAD_PERIPH";
    case WS_RCC_TIMEOUT:
        return "WS_RCC_TIMEOUT";
    default:
        return "WS_RCC_UNKNOWN";
    }
}

static const char *s_board_code_str(ws_board_err_t code)
{
    switch (code) {
    case WS_BOARD_OK:
        return "WS_BOARD_OK";
    case WS_BOARD_CLOCK_INIT_FAILED:
        return "WS_BOARD_CLOCK_INIT_FAILED";
    case WS_BOARD_TIMEBASE_INIT_FAILED:
        return "WS_BOARD_TIMEBASE_INIT_FAILED";
    case WS_BOARD_CONSOLE_INIT_FAILED:
        return "WS_BOARD_CONSOLE_INIT_FAILED";
    case WS_BOARD_CONSOLE_WRITE_FAILED:
        return "WS_BOARD_CONSOLE_WRITE_FAILED";
    case WS_BOARD_SSR_INIT_FAILED:
        return "WS_BOARD_SSR_INIT_FAILED";
    default:
        return "WS_BOARD_UNKNOWN";
    }
}

static const char *s_app_code_str(ws_app_err_t code)
{
    switch (code) {
    case WS_APP_OK:
        return "WS_APP_OK";
    case WS_APP_CONFIG_NOT_FOUND:
        return "WS_APP_CONFIG_NOT_FOUND";
    case WS_APP_CONFIG_INVALID:
        return "WS_APP_CONFIG_INVALID";
    case WS_APP_BOARD_INIT_FAILED:
        return "WS_APP_BOARD_INIT_FAILED";
    case WS_APP_SYSTEM_INIT_FAILED:
        return "WS_APP_SYSTEM_INIT_FAILED";
    case WS_APP_ALREADY_RUNNING:
        return "WS_APP_ALREADY_RUNNING";
    case WS_APP_NOT_RUNNING:
        return "WS_APP_NOT_RUNNING";
    default:
        return "WS_APP_UNKNOWN";
    }
}

static void s_print_error_detail(const char *code_str, ws_severity_t sev, const char *source,
                                 const char *msg, const char *recovery_hint)
{
    printf("  [t=%" PRIu64 " us] ERROR [%s] code=%s source=%s\n", ws_time_us(),
           ws_severity_str(sev), code_str, source != NULL ? source : "(none)");
    printf("    message : %s\n", msg != NULL ? msg : "(none)");
    if (recovery_hint != NULL) {
        printf("    recovery: %s\n", recovery_hint);
    }
}

static void s_print_banner(const char *title)
{
    printf("\n======================================================================\n");
    printf("  %s\n", title);
    printf("======================================================================\n");
}

static void s_drain_uart_capture(const char *label)
{
    uint8_t buf[256];
    const size_t n = ws_uart_fake_take_output(WS_BOARD_CONSOLE_UART, buf, sizeof(buf) - 1u);
    buf[n] = '\0';
    if (n > 0u) {
        printf("  %s VCP capture (%s, %zu B): \"", WS_BOARD_CONSOLE_UART_NAME, label, n);
        for (size_t i = 0u; i < n; ++i) {
            if (buf[i] == '\n') {
                fputs("\\n", stdout);
            } else if (buf[i] == '\r') {
                fputs("\\r", stdout);
            } else {
                putchar((int)buf[i]);
            }
        }
        printf("\"\n");
    } else {
        printf("  %s VCP capture (%s): (empty)\n", WS_BOARD_CONSOLE_UART_NAME, label);
    }
}

static void s_print_queue_table(void)
{
    printf("  %-10s %-12s %6s %-9s %s\n", "Queue", "Policy", "Used", "Deferred", "Subscription");
    printf("  %-10s %-12s %6s %-9s %s\n", "----------", "------------", "------", "---------",
           "--------------------------------------------------------");
    for (size_t i = 0u; i < (sizeof(k_subs) / sizeof(k_subs[0])); ++i) {
        const ws_queue_t *q = k_subs[i].queue;
        printf("  %-10s %-12s %2u/%-3u %-9s %s\n", k_subs[i].name, s_overflow_str(q->overflow),
               (unsigned)q->count, (unsigned)q->depth, q->pending_work ? "YES (ISR)" : "no",
               k_subs[i].role);
    }
}

static void s_print_board_state(void)
{
    ws_rcc_fake_state_t rcc;
    ws_rcc_fake_get_state(&rcc);

    ws_gpio_fake_pin_state_t tx_pin;
    ws_gpio_fake_pin_state_t rx_pin;
    (void)ws_gpio_fake_get_pin_state(WS_BOARD_CONSOLE_TX_PORT, WS_BOARD_CONSOLE_TX_PIN, &tx_pin);
    (void)ws_gpio_fake_get_pin_state(WS_BOARD_CONSOLE_RX_PORT, WS_BOARD_CONSOLE_RX_PIN, &rx_pin);

    const uint64_t now_us = ws_time_us();
    const ws_app_status_t st = ws_app_status();

    printf("  [Clock Tree — %s simulated RCC]\n", ws_board_name());
    printf("    HSE      : %.1f MHz (%s)\n", (double)rcc.hse_hz / 1.0e6,
           rcc.hse_bypass ? "external clock bypass" : "crystal");
    printf("    PLL      : M=%" PRIu32 " N=%" PRIu32 " P=%" PRIu32 " -> SYSCLK=%.1f MHz\n",
           rcc.pll_m, rcc.pll_n, rcc.pll_p, (double)rcc.sysclk_hz / 1.0e6);
    printf("    Buses    : APB1=%.1f MHz (/%u), APB1_TIM2=%.1f MHz, APB2=%.1f MHz (/%u)\n",
           (double)rcc.apb1_hz / 1.0e6, (unsigned)rcc.apb1_prescaler,
           (double)ws_rcc_apb1_tim_hz() / 1.0e6, (double)rcc.apb2_hz / 1.0e6,
           (unsigned)rcc.apb2_prescaler);
    printf("    Flash/PWR: %" PRIu32 " wait states, Over-Drive=%s\n", rcc.flash_ws,
           rcc.overdrive ? "ON (>180 MHz)" : "OFF");
    printf("    Clocks ON: TIM2=%s  %s=%s  TX_PORT=%s  RX_PORT=%s\n",
           ws_rcc_fake_periph_enabled(WS_RCC_PERIPH_TIM2) ? "ON" : "off",
           WS_BOARD_CONSOLE_UART_NAME,
           ws_rcc_fake_periph_enabled(WS_BOARD_CONSOLE_RCC_PERIPH) ? "ON" : "off",
           ws_rcc_fake_port_enabled(WS_BOARD_CONSOLE_TX_PORT) ? "ON" : "off",
           ws_rcc_fake_port_enabled(WS_BOARD_CONSOLE_RX_PORT) ? "ON" : "off");
    printf("    VCP Pins : %s(TX)=%s AF%u %s | %s(RX)=%s AF%u %s\n", WS_BOARD_CONSOLE_TX_NAME,
           s_gpio_mode_str(tx_pin.mode), (unsigned)tx_pin.af, s_gpio_pull_str(tx_pin.pull),
           WS_BOARD_CONSOLE_RX_NAME, s_gpio_mode_str(rx_pin.mode), (unsigned)rx_pin.af,
           s_gpio_pull_str(rx_pin.pull));
    printf("  [Timebase & App]\n");
    printf("    TIM2 64b : %" PRIu64 " us (%.3f ms)%s\n", now_us, (double)now_us / 1000.0,
           now_us > 0xFFFFFFFFULL ? "  <-- PAST 32-bit 71.5-min wrap!" : "");
    printf("    App state: running=%s  console_timeout=%u ms\n", st.running ? "YES" : "NO",
           (unsigned)WS_CFG_CONSOLE_TIMEOUT_MS);
    printf("  [Message Bus Topology]\n");
    s_print_queue_table();
}

/* ---------------------------------------------------------------------------
 * Boot / reset the simulated Phase 0 environment.
 * --------------------------------------------------------------------------- */

static void s_sim_boot(void)
{
    if (ws_app_status().running) {
        (void)ws_app_stop();
    }
    ws_rcc_fake_reset();
    ws_gpio_fake_reset();
    ws_timebase_fake_reset();
    ws_uart_fake_reset();
    ws_spi_fake_reset();

    printf("  Starting firmware via ws_app_start()...\n");
    printf("  (live stdout from board_init.c follows):\n  > ");
    const ws_app_error_t aerr = ws_app_start();
    if (WS_FAILED(aerr)) {
        s_print_error_detail(s_app_code_str(aerr.code), aerr.severity, aerr.source, aerr.message,
                             "Check the board startup sequence.");
        return;
    }

    /* Wire an observable console UART handle to inspect RX fault clearing directly. */
    const ws_uart_cfg_t u1_cfg = {
        .instance = WS_BOARD_CONSOLE_UART,
        .baud = 115200u,
        .tx_pin = { .port = WS_BOARD_CONSOLE_TX_PORT, .pin = WS_BOARD_CONSOLE_TX_PIN },
        .rx_pin = { .port = WS_BOARD_CONSOLE_RX_PORT, .pin = WS_BOARD_CONSOLE_RX_PIN },
        .af = WS_BOARD_CONSOLE_AF,
    };
    (void)ws_uart_init(&s_sim_uart1, &u1_cfg);

    /* Wire the Phase-0 preview bus topology. */
    s_q_control = (ws_queue_t){ 0 };
    s_q_logger = (ws_queue_t){ 0 };
    s_q_display = (ws_queue_t){ 0 };

    (void)ws_bus_init(&s_sim_bus, &k_sim_bus_cfg);

    const ws_queue_cfg_t cfg_control = {
        .depth = 3u,
        .payload_size = SIM_PAYLOAD_MAX,
        .overflow = WS_OVERFLOW_DROP_OLDEST,
        .filters = k_control_filters,
        .filter_count = 2u,
        .storage = &s_control_store,
    };
    const ws_queue_cfg_t cfg_logger = {
        .depth = 4u,
        .payload_size = SIM_PAYLOAD_MAX,
        .overflow = WS_OVERFLOW_REJECT,
        .filters = NULL,
        .filter_count = 0u,
        .storage = &s_logger_store,
    };
    const ws_queue_cfg_t cfg_display = {
        .depth = 2u,
        .payload_size = SIM_PAYLOAD_MAX,
        .overflow = WS_OVERFLOW_DROP_NEWEST,
        .filters = k_display_filters,
        .filter_count = 2u,
        .storage = &s_display_store,
    };

    (void)ws_bus_subscribe(&s_sim_bus, &cfg_control, &s_q_control);
    (void)ws_bus_subscribe(&s_sim_bus, &cfg_logger, &s_q_logger);
    (void)ws_bus_subscribe(&s_sim_bus, &cfg_display, &s_q_display);
    (void)ws_bus_register_command(&s_sim_bus, "StartRun", &s_q_control);
    (void)ws_bus_register_command(&s_sim_bus, "AbortRun", &s_q_control);

    s_p2_init();

    s_booted = true;
    s_drain_uart_capture("boot banner");
    s_print_board_state();
}

/* ---------------------------------------------------------------------------
 * Bus operations (observable routing, ISR deferral, receive, overflow).
 * --------------------------------------------------------------------------- */

static void s_cmd_pub(const char *type, const char *payload, bool from_isr, bool is_cmd)
{
    const char *stable_type = s_intern_type(type);
    uint16_t before[3] = { s_q_control.count, s_q_logger.count, s_q_display.count };
    ws_msg_header_t hdr = {
        .type = stable_type,
        .source = from_isr ? "sim_isr" : (is_cmd ? "sim_operator" : "sim_sensor"),
        .timestamp_us = 0u,
        .correlation_id = is_cmd ? ws_bus_next_correlation(&s_sim_bus) : 0u,
        .expects_response = is_cmd,
    };
    const size_t plen = (payload != NULL) ? strlen(payload) : 0u;
    const uint16_t ulen = (plen > SIM_PAYLOAD_MAX) ? (uint16_t)SIM_PAYLOAD_MAX : (uint16_t)plen;

    const ws_bus_error_t err = from_isr ? ws_bus_publish_from_isr(&s_sim_bus, &hdr, payload, ulen)
                                        : ws_bus_publish(&s_sim_bus, &hdr, payload, ulen);

    printf("  [t=%" PRIu64 " us] %s type=\"%s\" src=%s cid=%" PRIu32 " payload=\"%s\" -> %s\n",
           ws_time_us(), from_isr ? "ISR_PUBLISH" : (is_cmd ? "COMMAND" : "EVENT"), type,
           hdr.source, hdr.correlation_id, payload != NULL ? payload : "",
           s_bus_code_str(err.code));

    if (WS_FAILED(err)) {
        s_print_error_detail(s_bus_code_str(err.code), err.severity, err.source, err.message,
                             "Drain full REJECT queue with 'recv <queue>' or widen depth.");
    }

    for (size_t i = 0u; i < 3u; ++i) {
        const ws_queue_t *q = k_subs[i].queue;
        const char *note = "unchanged";
        if (q->count > before[i]) {
            note = from_isr ? "ENQUEUED (HELD/DEFERRED until dispatch)" : "DELIVERED";
        } else if (q->count == q->depth && before[i] == q->depth) {
            note = (q->overflow == WS_OVERFLOW_DROP_OLDEST)
                       ? "FULL -> DROP_OLDEST (replaced oldest if matched)"
                       : (q->overflow == WS_OVERFLOW_DROP_NEWEST ? "FULL -> DROP_NEWEST"
                                                                 : "FULL -> REJECTED");
        }
        printf("    -> %-8s [%u/%u] %s\n", k_subs[i].name, (unsigned)q->count, (unsigned)q->depth,
               note);
    }
}

static void s_recv_one_queue(const char *name, ws_queue_t *q)
{
    printf("  Draining queue '%s' (count=%u/%u, deferred=%s):\n", name, (unsigned)q->count,
           (unsigned)q->depth, q->pending_work ? "YES" : "no");
    int drained = 0;
    for (;;) {
        ws_msg_header_t hdr;
        char payload[SIM_PAYLOAD_MAX + 1u];
        uint16_t len = 0u;
        const ws_bus_error_t err = ws_bus_receive(q, &hdr, payload, SIM_PAYLOAD_MAX, &len);
        if (WS_FAILED(err)) {
            if (drained == 0) {
                printf("    (%s: %s)\n", s_bus_code_str(err.code),
                       err.message != NULL ? err.message : "");
            }
            break;
        }
        payload[len] = '\0';
        printf("    #%d [t=%" PRIu64 " us] type=\"%s\" src=%s cid=%" PRIu32 " payload=\"%s\"\n",
               drained + 1, hdr.timestamp_us, hdr.type != NULL ? hdr.type : "?",
               hdr.source != NULL ? hdr.source : "?", hdr.correlation_id, payload);
        drained++;
    }
}

static void s_cmd_recv(const char *target)
{
    if (target == NULL || strcmp(target, "all") == 0) {
        for (size_t i = 0u; i < 3u; ++i) {
            s_recv_one_queue(k_subs[i].name, k_subs[i].queue);
        }
        return;
    }
    for (size_t i = 0u; i < 3u; ++i) {
        if (strcmp(target, k_subs[i].name) == 0) {
            s_recv_one_queue(k_subs[i].name, k_subs[i].queue);
            return;
        }
    }
    printf("  Unknown queue '%s' (use: control | logger | display | all)\n", target);
}

static void s_cmd_dispatch(void)
{
    const ws_bus_error_t err = ws_bus_dispatch(&s_sim_bus);
    if (WS_OK(err)) {
        printf("  [t=%" PRIu64 " us] ws_bus_dispatch() -> WS_BUS_OK "
               "(ISR-deferred messages promoted and now visible to recv)\n",
               ws_time_us());
    } else {
        printf("  [t=%" PRIu64 " us] ws_bus_dispatch() -> %s (%s)\n", ws_time_us(),
               s_bus_code_str(err.code), err.message != NULL ? err.message : "");
    }
    s_print_queue_table();
}

static void s_cmd_overflow_demo(void)
{
    printf("  Clearing all queues first, then flooding 5 TemperatureSampled events...\n");
    for (size_t i = 0u; i < 3u; ++i) {
        ws_msg_header_t h;
        char dummy[SIM_PAYLOAD_MAX];
        uint16_t l = 0u;
        while (WS_OK(ws_bus_receive(k_subs[i].queue, &h, dummy, SIM_PAYLOAD_MAX, &l))) {
        }
    }

    static const char *const k_samples[] = {
        "sample#1 25.0C", "sample#2 60.0C", "sample#3 120.0C", "sample#4 180.0C", "sample#5 235.0C",
    };
    for (size_t i = 0u; i < 5u; ++i) {
        ws_timebase_fake_advance_us(100000ULL); /* 100 ms sample cadence */
        s_cmd_pub("TemperatureSampled", k_samples[i], false, false);
    }

    printf("\n  Inspecting what each policy actually kept:\n");
    printf("  (Expect: control[DROP_OLDEST]=#3,#4,#5 | logger[REJECT]=#1..#4 + error on #5 | "
           "display[DROP_NEWEST]=#1,#2)\n");
    s_cmd_recv("all");
}

/* ---------------------------------------------------------------------------
 * Fault injection & recovery scenarios ("How to break it").
 * --------------------------------------------------------------------------- */

static void s_cmd_fault(const char *kind)
{
    if (kind == NULL) {
        printf("  Specify a fault: uart_stall | uart_ore | uart_rx_err | bad_clock | "
               "dup_cmd | double_start | panic\n");
        return;
    }

    if (strcmp(kind, "uart_stall") == 0) {
        ws_uart_fake_set_tx_stall(WS_BOARD_CONSOLE_UART, true);
        const uint64_t t0 = ws_time_us();
        printf("  Injected %s TX stall -> attempting ws_board_console_write(\"status\\n\"):\n",
               WS_BOARD_CONSOLE_UART_NAME);
        const ws_board_error_t err = ws_board_console_write("status\n");
        const uint64_t dt_ms = (ws_time_us() - t0) / 1000ULL;
        if (WS_FAILED(err)) {
            s_print_error_detail(
                s_board_code_str(err.code), err.severity, err.source, err.message,
                "TX timed out cleanly (no infinite spin). Run 'recover uart_stall' to clear.");
            printf("    elapsed simulated time: %" PRIu64 " ms (budget = %u ms)\n", dt_ms,
                   (unsigned)WS_CFG_CONSOLE_TIMEOUT_MS);
        }
    } else if (strcmp(kind, "uart_ore") == 0) {
        const uint8_t bytes[] = { 'O', 'K' };
        ws_uart_fake_inject_rx(WS_BOARD_CONSOLE_UART, bytes, sizeof(bytes));
        ws_uart_fake_inject_overrun(WS_BOARD_CONSOLE_UART);
        printf("  Injected %s RX bytes \"OK\" + hardware Overrun (ORE) latch.\n",
               WS_BOARD_CONSOLE_UART_NAME);
        uint8_t b = 0u;
        const ws_uart_error_t e1 = ws_uart_read_byte(&s_sim_uart1, &b);
        s_print_error_detail(s_uart_code_str(e1.code), e1.severity, e1.source, e1.message,
                             "HAL cleared USART_ICR_ORECF; next reads must deliver buffered data.");
        const ws_uart_error_t e2 = ws_uart_read_byte(&s_sim_uart1, &b);
        printf("  Read #2 after ORE clear: %s -> byte='%c' (0x%02X)\n", s_uart_code_str(e2.code),
               isprint(b) ? (char)b : '?', (unsigned)b);
        const ws_uart_error_t e3 = ws_uart_read_byte(&s_sim_uart1, &b);
        printf("  Read #3 after ORE clear: %s -> byte='%c' (0x%02X)\n", s_uart_code_str(e3.code),
               isprint(b) ? (char)b : '?', (unsigned)b);
    } else if (strcmp(kind, "uart_rx_err") == 0) {
        const uint8_t bytes[] = { 0xFFu, 'A' };
        ws_uart_fake_inject_rx(WS_BOARD_CONSOLE_UART, bytes, sizeof(bytes));
        ws_uart_fake_inject_rx_error(WS_BOARD_CONSOLE_UART);
        printf("  Injected corrupted byte 0xFF + valid byte 'A' + FE/NE/PE latch.\n");
        uint8_t b = 0u;
        const ws_uart_error_t e1 = ws_uart_read_byte(&s_sim_uart1, &b);
        s_print_error_detail(s_uart_code_str(e1.code), e1.severity, e1.source, e1.message,
                             "HAL cleared ICR and discarded bad byte; next read delivers 'A'.");
        const ws_uart_error_t e2 = ws_uart_read_byte(&s_sim_uart1, &b);
        printf("  Read #2 after RX error clear: %s -> byte='%c' (0x%02X)\n",
               s_uart_code_str(e2.code), isprint(b) ? (char)b : '?', (unsigned)b);
    } else if (strcmp(kind, "bad_clock") == 0) {
        const ws_rcc_cfg_t overclock = {
            .hse_hz = 25000000u,
            .hse_bypass = true,
            .sysclk_hz = 250000000u, /* exceeds STM32F746 216 MHz max */
            .apb1_hz = 50000000u,
            .apb2_hz = 100000000u,
        };
        printf("  Requesting illegal 250 MHz SYSCLK (> 216 MHz DS10916 limit)...\n");
        const ws_rcc_error_t err = ws_rcc_init(&overclock);
        s_print_error_detail(s_rcc_code_str(err.code), err.severity, err.source, err.message,
                             "Active clock tree stays unchanged at safe frequency.");
        printf("    active SYSCLK still: %.1f MHz\n", (double)ws_rcc_sysclk_hz() / 1.0e6);
    } else if (strcmp(kind, "dup_cmd") == 0) {
        printf("  Attempting to register 'logger' as a SECOND handler for command 'StartRun'...\n");
        const ws_bus_error_t err = ws_bus_register_command(&s_sim_bus, "StartRun", &s_q_logger);
        s_print_error_detail(s_bus_code_str(err.code), err.severity, err.source, err.message,
                             "Single-handler invariant preserved; 'control' still owns StartRun.");
    } else if (strcmp(kind, "double_start") == 0) {
        printf("  Calling ws_app_start() while already running...\n");
        const ws_app_error_t err = ws_app_start();
        s_print_error_detail(s_app_code_str(err.code), err.severity, err.source, err.message,
                             "Call ws_app_stop() before restarting.");
    } else if (strcmp(kind, "panic") == 0) {
        /* A panic never returns, so let a copy of this process panic. */
        printf("  Triggering ws_app_panic(\"thermal runaway drill\")...\n  > ");
        (void)fflush(stdout);
        const pid_t child = fork();
        if (child == 0) {
            ws_app_panic("thermal runaway drill");
        }
        int status = 0;
        const bool stopped = child > 0 && waitpid(child, &status, 0) == child &&
                             WIFEXITED(status) && WEXITSTATUS(status) == EXIT_FAILURE;
        printf(
            "  Panicked process stopped with an error: %s. On the board the watchdog resets it.\n",
            stopped ? "YES" : "NO");
    } else {
        printf("  Unknown fault '%s'.\n", kind);
    }
}

static void s_cmd_recover(const char *kind)
{
    if (kind == NULL) {
        printf("  Specify recovery target: uart_stall | app\n");
        return;
    }
    if (strcmp(kind, "uart_stall") == 0) {
        ws_uart_fake_set_tx_stall(WS_BOARD_CONSOLE_UART, false);
        printf("  Cleared %s TX stall -> verifying console write:\n  > ",
               WS_BOARD_CONSOLE_UART_NAME);
        const ws_board_error_t err = ws_board_console_write("console recovered\n");
        printf("  ws_board_console_write() -> %s\n", s_board_code_str(err.code));
        s_drain_uart_capture("post-recovery");
    } else if (strcmp(kind, "app") == 0) {
        s_sim_boot();
    } else {
        printf("  Unknown recovery target '%s'.\n", kind);
    }
}

/* ---------------------------------------------------------------------------
 * Guided walkthrough (--demo or REPL 'demo') covering all human checks.
 * --------------------------------------------------------------------------- */

static void s_run_demo(void)
{
    s_print_banner("SCENARIO 1: Cold Boot, STM32F746 Clock Tree & Console Banner");
    s_sim_boot();

    s_print_banner("SCENARIO 2: Bus Pub/Sub Filtering & Single-Handler Command Isolation");
    ws_timebase_fake_advance_us(250000ULL);
    s_cmd_pub("TemperatureSampled", "24.8C", false, false);
    ws_timebase_fake_advance_us(50000ULL);
    s_cmd_pub("RunStateChanged", "PREHEAT", false, false);
    ws_timebase_fake_advance_us(50000ULL);
    s_cmd_pub("StartRun", "profile=PbFree_SAC305", false, true);
    printf("\n  Reading each subscriber queue to verify exact routing:\n");
    s_cmd_recv("all");

    s_print_banner("SCENARIO 3: ISR Enqueue-and-Defer (Nothing Visible Until Dispatch)");
    ws_timebase_fake_advance_us(10000ULL);
    s_cmd_pub("FaultRaised", "THERMOCOUPLE_OPEN (from ISR)", true, false);
    printf("  Attempting receive BEFORE ws_bus_dispatch():\n");
    s_cmd_recv("control");
    printf("  Now calling ws_bus_dispatch() from thread context:\n");
    s_cmd_dispatch();
    printf("  Attempting receive AFTER ws_bus_dispatch():\n");
    s_cmd_recv("control");
    s_cmd_recv("logger");

    s_print_banner(
        "SCENARIO 4: Overflow Policies Side-by-Side (DROP_OLDEST / REJECT / DROP_NEWEST)");
    s_cmd_overflow_demo();

    s_print_banner("SCENARIO 5: 64-bit TIM2 Monotonic Wrap Past 32-bit 71.5-Minute Boundary");
    ws_timebase_fake_set_us(0xFFFFFFFFULL - 5000ULL);
    s_cmd_pub("TemperatureSampled", "before_32bit_wrap", false, false);
    ws_timebase_fake_advance_us(10000ULL);
    s_cmd_pub("TemperatureSampled", "after_32bit_wrap", false, false);
    s_cmd_recv("control");
    s_cmd_recv("logger");
    s_cmd_recv("display");

    s_print_banner("SCENARIO 6: Fault Injection, Human-Readable Errors & Clean Recovery");
    s_cmd_fault("uart_stall");
    s_cmd_recover("uart_stall");
    printf("\n");
    s_cmd_fault("uart_ore");
    printf("\n");
    s_cmd_fault("uart_rx_err");
    printf("\n");
    s_cmd_fault("bad_clock");
    printf("\n");
    s_cmd_fault("dup_cmd");
    printf("\n");
    s_cmd_fault("double_start");
    printf("\n");
    s_cmd_fault("panic");
    printf("\n");
    s_cmd_recover("app");

    s_run_phase2_demo();

    printf("\n[reflow_sim] Guided walkthrough complete. Inspect outputs above.\n");
}

static void s_print_help(void)
{
    printf("\nreflow_sim — Phase 0 interactive host simulator (fake STM32F746 HAL + live bus)\n");
    printf("Commands:\n");
    printf("  boot                     Cold-boot board + app + bus and show clock/pin state\n");
    printf("  state                    Show clock tree, TIM2 time, app state, and queue table\n");
    printf("  tick <ms>                Advance simulated TIM2 clock by <ms> milliseconds\n");
    printf("  warp32                   Jump TIM2 near 0xFFFFFFFF us and step across 32-bit wrap\n");
    printf("  pub <type> [payload]     Publish broadcast event and show per-subscriber delivery\n");
    printf("  cmd <type> [payload]     Send directed command with correlation ID\n");
    printf("  isr <type> [payload]     Publish from ISR (deferred until 'dispatch')\n");
    printf("  dispatch                 Promote ISR-deferred messages to visible\n");
    printf("  recv [control|logger|display|all]  Drain and print visible messages\n");
    printf("  overflow                 Flood 5 events to compare DROP_OLDEST/REJECT/DROP_NEWEST\n");
    printf("  fault <name>             Inject fault: uart_stall | uart_ore | uart_rx_err |\n");
    printf("                           bad_clock | dup_cmd | double_start | panic\n");
    printf("  recover <uart_stall|app> Recover from injected fault and verify normal operation\n");
    printf("  sensor <C|open|short_gnd|short_vcc|noise|spi_err>\n");
    printf("                           Inject MAX31855 SPI2 frame -> temp_sampling -> safety\n");
    printf("  heater <on|off>          Simulate HeaterWindowUpdated + PI2 SSR state\n");
    printf("  clear_fault              Send ClearFault command (operator role)\n");
    printf("  reset_fault              Send explicit ResetFault command (admin role, F3)\n");
    printf("  p2demo                   Run Phase 2 F1-F5 sensing & safety walkthrough\n");
    printf("  demo                     Run all 7 guided human-inspection scenarios\n");
    printf("  help | quit              Show this help / exit simulator\n\n");
}

static char *s_next_token(char **cursor)
{
    char *p = *cursor;
    while (*p != '\0' && isspace((unsigned char)*p)) {
        ++p;
    }
    if (*p == '\0') {
        *cursor = p;
        return NULL;
    }
    char *start = p;
    while (*p != '\0' && !isspace((unsigned char)*p)) {
        ++p;
    }
    if (*p != '\0') {
        *p = '\0';
        ++p;
    }
    *cursor = p;
    return start;
}

static char *s_rest_trimmed(char *p)
{
    while (*p != '\0' && isspace((unsigned char)*p)) {
        ++p;
    }
    size_t len = strlen(p);
    while (len > 0u && isspace((unsigned char)p[len - 1u])) {
        p[len - 1u] = '\0';
        --len;
    }
    return (len > 0u) ? p : NULL;
}

int main(int argc, char **argv)
{
    if (argc > 1 && strcmp(argv[1], "--demo") == 0) {
        s_run_demo();
        return 0;
    }
    if (argc > 1 && (strcmp(argv[1], "-h") == 0 || strcmp(argv[1], "--help") == 0)) {
        s_print_help();
        return 0;
    }

    s_print_banner("reflow_sim — Phase 0 Interactive Host Simulator");
    s_sim_boot();
    s_print_help();

    char line[SIM_LINE_MAX];
    for (;;) {
        printf("sim[%" PRIu64 "ms]> ", (uint64_t)(ws_time_us() / UINT64_C(1000)));
        (void)fflush(stdout);
        if (fgets(line, (int)sizeof(line), stdin) == NULL) {
            printf("\n");
            break;
        }
        char *cur = line;
        char *cmd = s_next_token(&cur);
        if (cmd == NULL) {
            continue;
        }
        if (strcmp(cmd, "quit") == 0 || strcmp(cmd, "exit") == 0 || strcmp(cmd, "q") == 0) {
            break;
        }
        if (strcmp(cmd, "help") == 0 || strcmp(cmd, "?") == 0) {
            s_print_help();
        } else if (strcmp(cmd, "boot") == 0 || strcmp(cmd, "reset") == 0) {
            s_sim_boot();
        } else if (strcmp(cmd, "state") == 0 || strcmp(cmd, "status") == 0) {
            s_print_board_state();
        } else if (strcmp(cmd, "tick") == 0) {
            char *arg = s_next_token(&cur);
            if (arg == NULL) {
                printf("  usage: tick <ms>\n");
            } else {
                const unsigned long ms = strtoul(arg, NULL, 10);
                ws_timebase_fake_advance_us((uint64_t)ms * 1000ULL);
                printf("  Advanced TIM2 by %lu ms -> now=%" PRIu64 " us\n", ms, ws_time_us());
            }
        } else if (strcmp(cmd, "warp32") == 0) {
            ws_timebase_fake_set_us(0xFFFFFFFFULL - 5000ULL);
            printf("  Warped TIM2 to %" PRIu64 " us (5 ms before 32-bit wrap)\n", ws_time_us());
            s_cmd_pub("TemperatureSampled", "pre_wrap", false, false);
            ws_timebase_fake_advance_us(10000ULL);
            printf("  Stepped +10 ms -> now=%" PRIu64 " us\n", ws_time_us());
            s_cmd_pub("TemperatureSampled", "post_wrap", false, false);
        } else if (strcmp(cmd, "pub") == 0) {
            char *type = s_next_token(&cur);
            char *pay = s_rest_trimmed(cur);
            if (type == NULL) {
                printf("  usage: pub <type> [payload]\n");
            } else {
                s_cmd_pub(type, pay, false, false);
            }
        } else if (strcmp(cmd, "cmd") == 0) {
            char *type = s_next_token(&cur);
            char *pay = s_rest_trimmed(cur);
            if (type == NULL) {
                printf("  usage: cmd <StartRun|AbortRun|...> [payload]\n");
            } else {
                s_cmd_pub(type, pay, false, true);
            }
        } else if (strcmp(cmd, "isr") == 0) {
            char *type = s_next_token(&cur);
            char *pay = s_rest_trimmed(cur);
            if (type == NULL) {
                printf("  usage: isr <type> [payload]\n");
            } else {
                s_cmd_pub(type, pay, true, false);
            }
        } else if (strcmp(cmd, "dispatch") == 0) {
            s_cmd_dispatch();
        } else if (strcmp(cmd, "recv") == 0) {
            char *target = s_next_token(&cur);
            s_cmd_recv(target);
        } else if (strcmp(cmd, "overflow") == 0) {
            s_cmd_overflow_demo();
        } else if (strcmp(cmd, "fault") == 0) {
            s_cmd_fault(s_next_token(&cur));
        } else if (strcmp(cmd, "recover") == 0) {
            s_cmd_recover(s_next_token(&cur));
        } else if (strcmp(cmd, "sensor") == 0) {
            s_cmd_sensor(s_next_token(&cur));
        } else if (strcmp(cmd, "heater") == 0) {
            s_cmd_heater(s_next_token(&cur));
        } else if (strcmp(cmd, "clear_fault") == 0) {
            s_cmd_fault_action(false);
        } else if (strcmp(cmd, "reset_fault") == 0) {
            s_cmd_fault_action(true);
        } else if (strcmp(cmd, "p2demo") == 0) {
            s_run_phase2_demo();
        } else if (strcmp(cmd, "demo") == 0) {
            s_run_demo();
        } else {
            printf("  Unknown command '%s'. Type 'help' for commands.\n", cmd);
        }
    }

    (void)s_booted;
    return 0;
}
