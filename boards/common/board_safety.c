/**
 * @file board_safety.c
 * @brief Safety support shared by every board: SSR pin, heater tick, watchdog, CPU faults.
 *
 * This file is the only owner of the SSR pin. Everything that turns the heater on or off
 * goes through ws_board_ssr_set(), and ws_board_ssr_is_on() reads the pin itself, so
 * telemetry can never disagree with the hardware.
 */
#include <board.h>
#include <board_pins.h>
#include <board_safety.h>

#include <ws/hal/stm32f7/gpio.h>
#include <ws/hal/stm32f7/iwdg.h>
#include <ws/hal/stm32f7/rcc.h>
#include <ws/hal/stm32f7/system.h>
#include <ws/hal/stm32f7/timer.h>

static ws_gpio_t s_ssr_pin = { .port = WS_BOARD_SSR_PORT, .pin = WS_BOARD_SSR_PIN };
static volatile bool s_ssr_initialized = false;

static ws_timer_t s_heater_timer;
static ws_reset_cause_t s_last_reset = WS_RESET_CAUSE_UNKNOWN;

const char *ws_board_reset_cause(void)
{
    switch (s_last_reset) {
    case WS_RESET_CAUSE_POWER:
        return "power-on";
    case WS_RESET_CAUSE_PIN:
        return "reset pin";
    case WS_RESET_CAUSE_SOFTWARE:
        return "software reset (CPU fault or debugger)";
    case WS_RESET_CAUSE_IWDG:
        return "WATCHDOG (firmware hung)";
    case WS_RESET_CAUSE_WWDG:
        return "window watchdog";
    case WS_RESET_CAUSE_LOW_POWER:
        return "illegal low-power entry";
    case WS_RESET_CAUSE_UNKNOWN:
    default:
        return "unknown";
    }
}

ws_board_error_t ws_board_safety_init(void)
{
    s_ssr_initialized = false;
    s_last_reset = ws_rcc_take_reset_cause();

    const ws_gpio_cfg_t ssr_cfg = {
        .mode = WS_GPIO_MODE_OUTPUT_PP,
        .pull = WS_GPIO_PULL_DOWN,
        .speed = WS_GPIO_SPEED_LOW,
        .af = 0u,
    };
    if (WS_FAILED(ws_gpio_init(&s_ssr_pin, &ssr_cfg)) ||
        WS_FAILED(ws_gpio_write(&s_ssr_pin, false))) {
        return WS_ERR(ws_board_error_t, WS_BOARD_SSR_INIT_FAILED, WS_SEVERITY_FATAL,
                      WS_BOARD_SSR_NAME " SSR output init failed", "ws_board.safety_init");
    }
    s_ssr_initialized = true;
    return WS_ERR_OK(ws_board_error_t);
}

void ws_board_ssr_set(bool on)
{
    if (s_ssr_initialized) {
        (void)ws_gpio_write(&s_ssr_pin, on);
    }
}

bool ws_board_ssr_is_on(void)
{
    bool level = false;
    return s_ssr_initialized && WS_OK(ws_gpio_read(&s_ssr_pin, &level)) && level;
}

ws_board_error_t ws_board_heater_tick_init(uint32_t period_ms, void (*tick)(void *ctx), void *ctx)
{
    const ws_timer_cfg_t cfg = {
        .instance = WS_TIMER_6,
        .period_us = period_ms * 1000u,
        .tim_clk_hz = 0u, /* auto-query ws_rcc_apb1_tim_hz() */
        .callback = tick,
        .cb_ctx = ctx,
    };
    if (tick == NULL || period_ms > (UINT32_MAX / 1000u) ||
        WS_FAILED(ws_timer_init(&s_heater_timer, &cfg))) {
        return WS_ERR(ws_board_error_t, WS_BOARD_HEATER_TICK_FAILED, WS_SEVERITY_FATAL,
                      "TIM6 heater tick init failed", "ws_board.heater_tick_init");
    }
    return WS_ERR_OK(ws_board_error_t);
}

bool ws_board_heater_tick_start(void *ctx)
{
    (void)ctx;
    return WS_OK(ws_timer_start(&s_heater_timer));
}

void ws_board_heater_tick_stop(void *ctx)
{
    (void)ctx;
    (void)ws_timer_stop(&s_heater_timer);
}

uint32_t ws_board_irq_save(void)
{
    return ws_irq_save();
}

void ws_board_irq_restore(uint32_t state)
{
    ws_irq_restore(state);
}

ws_board_error_t ws_board_watchdog_start(uint32_t timeout_ms)
{
    const ws_iwdg_cfg_t cfg = { .timeout_ms = timeout_ms };
    if (WS_FAILED(ws_iwdg_start(&cfg))) {
        return WS_ERR(ws_board_error_t, WS_BOARD_WATCHDOG_FAILED, WS_SEVERITY_FATAL,
                      "IWDG start failed", "ws_board.watchdog_start");
    }
    return WS_ERR_OK(ws_board_error_t);
}

void ws_board_watchdog_feed(void)
{
    ws_iwdg_feed();
}

#if !defined(REFLOW_PLATFORM_HOST)
/*
 * CPU fault handlers. They replace the weak CMSIS defaults, which loop forever and would leave
 * the SSR pin at its last level: the external pull-down cannot override a driven push-pull pin.
 * If the fault is bad enough that even these cannot run (corrupt stack, CPU lockup), the
 * independent watchdog resets the MCU and the pin returns to Hi-Z.
 *
 * They must stay in this file: the linker only pulls strong handlers out of a static library
 * together with something else it needs, here ws_board_safety_init().
 */
static void s_fault_shutdown(void)
{
    ws_board_ssr_set(false);
    ws_system_reset();
    for (;;) {
    }
}

void NMI_Handler(void);
void HardFault_Handler(void);
void MemManage_Handler(void);
void BusFault_Handler(void);
void UsageFault_Handler(void);

void NMI_Handler(void)
{
    s_fault_shutdown();
}

void HardFault_Handler(void)
{
    s_fault_shutdown();
}

void MemManage_Handler(void)
{
    s_fault_shutdown();
}

void BusFault_Handler(void)
{
    s_fault_shutdown();
}

void UsageFault_Handler(void)
{
    s_fault_shutdown();
}

#if defined(REFLOW_FAULT_DRILL)
static void s_drill_hold_output_on(const char *what)
{
    (void)ws_board_console_write(what);
    ws_board_ssr_set(true);
    for (uint32_t i = 0u; i < 30u; ++i) {
        ws_board_watchdog_feed();
        ws_board_delay_ms(100u);
    }
}

void ws_board_fault_drill(void)
{
    (void)ws_board_console_write("*** FAULT DRILL BUILD: SELV BENCH ONLY, NEVER WITH MAINS ***\n");
    if (s_last_reset == WS_RESET_CAUSE_IWDG) {
        s_drill_hold_output_on("drill 2/2: SSR ON, CPU fault in 3 s\n");
        __asm volatile("udf #0");
    } else if (s_last_reset == WS_RESET_CAUSE_SOFTWARE) {
        (void)ws_board_console_write("DRILL COMPLETE: both resets switched the SSR OFF\n");
    } else {
        s_drill_hold_output_on("drill 1/2: SSR ON, firmware hang in 3 s\n");
        for (;;) {
        }
    }
}
#endif /* REFLOW_FAULT_DRILL */
#endif /* !REFLOW_PLATFORM_HOST */
