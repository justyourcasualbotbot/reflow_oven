/**
 * @file board_init.c
 * @brief NUCLEO-F767ZI (MB1137) board startup (isolated CMake target `ws_board`).
 *
 * Owns all boot-time HAL calls (RCC 8 MHz ST-Link MCO bypass -> 216 MHz,
 * default-OFF PF12 SSR output, B1 PC13 physical abort input, LD1/LD2/LD3 status
 * LEDs, TIM2 1 MHz monotonic timebase, USART3 ST-Link VCP PD8/PD9 AF7 @ 115200).
 * Compiled with PRIVATE HAL include paths so app_api.c stays physically HAL-free.
 */
#include <app_cfg.h>
#include <board.h>
#include <board_pins.h>

#include <ws/hal/stm32f7/gpio.h>
#include <ws/hal/stm32f7/rcc.h>
#include <ws/hal/stm32f7/timebase.h>
#include <ws/hal/stm32f7/uart.h>

#if defined(REFLOW_PLATFORM_HOST)
#include <stdio.h>
#endif

static const ws_rcc_cfg_t k_rcc_cfg = {
    .hse_hz = WS_BOARD_HSE_HZ,
    .hse_bypass = WS_BOARD_HSE_BYPASS,
    .sysclk_hz = 216000000u,
    .apb1_hz = 54000000u,
    .apb2_hz = 108000000u,
};

static const ws_timebase_cfg_t k_timebase_cfg = {
    .tim_clk_hz = 0u, /* auto-query ws_rcc_apb1_tim_hz() -> 108 MHz */
};

static const ws_uart_cfg_t k_console_cfg = {
    .instance = WS_BOARD_CONSOLE_UART,
    .baud = 115200u,
    .tx_pin = { .port = WS_BOARD_CONSOLE_TX_PORT, .pin = WS_BOARD_CONSOLE_TX_PIN },
    .rx_pin = { .port = WS_BOARD_CONSOLE_RX_PORT, .pin = WS_BOARD_CONSOLE_RX_PIN },
    .af = WS_BOARD_CONSOLE_AF,
};

static ws_gpio_t s_ssr_pin = { .port = WS_BOARD_SSR_PORT, .pin = WS_BOARD_SSR_PIN };
static ws_gpio_t s_abort_pin = { .port = WS_BOARD_ABORT_PORT, .pin = WS_BOARD_ABORT_PIN };
static ws_gpio_t s_led_pins[3] = {
    { .port = WS_BOARD_LED1_PORT, .pin = WS_BOARD_LED1_PIN },
    { .port = WS_BOARD_LED2_PORT, .pin = WS_BOARD_LED2_PIN },
    { .port = WS_BOARD_LED3_PORT, .pin = WS_BOARD_LED3_PIN },
};

static bool s_ssr_initialized = false;
static bool s_ssr_on = false;
static bool s_io_initialized = false;

static ws_uart_t s_console;

const char *ws_board_name(void)
{
    return WS_BOARD_NAME;
}

ws_board_error_t ws_board_init(void)
{
    s_ssr_initialized = false;
    s_ssr_on = false;
    s_io_initialized = false;

    if (WS_FAILED(ws_rcc_init(&k_rcc_cfg))) {
        return WS_ERR(ws_board_error_t, WS_BOARD_CLOCK_INIT_FAILED, WS_SEVERITY_FATAL,
                      "RCC 216 MHz init failed", "ws_board.init");
    }

    /* Drive SSR control pin LOW (OFF) as early as possible (hardware_tech_spec H3 default-off). */
    const ws_gpio_cfg_t ssr_cfg = {
        .mode = WS_GPIO_MODE_OUTPUT_PP,
        .pull = WS_GPIO_PULL_DOWN,
        .speed = WS_GPIO_SPEED_LOW,
        .af = 0u,
    };
    if (WS_FAILED(ws_gpio_init(&s_ssr_pin, &ssr_cfg)) ||
        WS_FAILED(ws_gpio_write(&s_ssr_pin, false))) {
        return WS_ERR(ws_board_error_t, WS_BOARD_SSR_INIT_FAILED, WS_SEVERITY_FATAL,
                      WS_BOARD_SSR_NAME " SSR output init failed", "ws_board.init");
    }
    s_ssr_initialized = true;
    s_ssr_on = false;

    const ws_gpio_cfg_t abort_cfg = {
        .mode = WS_GPIO_MODE_INPUT,
        .pull = WS_GPIO_PULL_DOWN,
        .speed = WS_GPIO_SPEED_LOW,
        .af = 0u,
    };
    if (WS_FAILED(ws_gpio_init(&s_abort_pin, &abort_cfg))) {
        return WS_ERR(ws_board_error_t, WS_BOARD_IO_INIT_FAILED, WS_SEVERITY_FATAL,
                      "B1 PC13 abort button init failed", "ws_board.init");
    }

    const ws_gpio_cfg_t led_cfg = {
        .mode = WS_GPIO_MODE_OUTPUT_PP,
        .pull = WS_GPIO_PULL_NONE,
        .speed = WS_GPIO_SPEED_LOW,
        .af = 0u,
    };
    for (size_t i = 0u; i < 3u; ++i) {
        if (WS_FAILED(ws_gpio_init(&s_led_pins[i], &led_cfg)) ||
            WS_FAILED(ws_gpio_write(&s_led_pins[i], false))) {
            return WS_ERR(ws_board_error_t, WS_BOARD_IO_INIT_FAILED, WS_SEVERITY_FATAL,
                          "Nucleo user LED init failed", "ws_board.init");
        }
    }
    s_io_initialized = true;

    if (WS_FAILED(ws_timebase_init(&k_timebase_cfg))) {
        return WS_ERR(ws_board_error_t, WS_BOARD_TIMEBASE_INIT_FAILED, WS_SEVERITY_FATAL,
                      "TIM2 timebase init failed", "ws_board.init");
    }
    if (WS_FAILED(ws_uart_init(&s_console, &k_console_cfg))) {
        return WS_ERR(ws_board_error_t, WS_BOARD_CONSOLE_INIT_FAILED, WS_SEVERITY_FATAL,
                      WS_BOARD_CONSOLE_UART_NAME " VCP init failed", "ws_board.init");
    }
    return WS_ERR_OK(ws_board_error_t);
}

ws_board_error_t ws_board_console_write(const char *msg)
{
    if (msg == NULL) {
        return WS_ERR(ws_board_error_t, WS_BOARD_CONSOLE_WRITE_FAILED, WS_SEVERITY_RECOVERABLE,
                      "NULL console message", "ws_board.console_write");
    }

    size_t written = 0u;
    if (WS_FAILED(ws_uart_write_str(&s_console, msg, WS_CFG_CONSOLE_TIMEOUT_MS, &written))) {
        return WS_ERR(ws_board_error_t, WS_BOARD_CONSOLE_WRITE_FAILED, WS_SEVERITY_DEGRADED,
                      WS_BOARD_CONSOLE_UART_NAME " console write failed/timed out",
                      "ws_board.console_write");
    }
#if defined(REFLOW_PLATFORM_HOST)
    (void)fputs(msg, stdout);
#endif
    return WS_ERR_OK(ws_board_error_t);
}

uint64_t ws_board_time_us(void)
{
    return ws_time_us();
}

void ws_board_delay_ms(uint32_t ms)
{
    ws_time_delay_ms(ms);
}

void ws_board_ssr_set(bool on)
{
    if (!s_ssr_initialized) {
        s_ssr_on = false;
        return;
    }
    if (WS_OK(ws_gpio_write(&s_ssr_pin, on))) {
        s_ssr_on = on;
    } else {
        s_ssr_on = false;
    }
}

bool ws_board_ssr_is_on(void)
{
    return s_ssr_initialized && s_ssr_on;
}

void ws_board_led_set(ws_board_led_t led, bool on)
{
    if (!s_io_initialized || (unsigned)led >= 3u) {
        return;
    }
    (void)ws_gpio_write(&s_led_pins[(unsigned)led], on);
}

bool ws_board_abort_button_pressed(void)
{
    if (!s_io_initialized) {
        return false;
    }
    bool level = false;
    if (WS_FAILED(ws_gpio_read(&s_abort_pin, &level))) {
        return false;
    }
    return WS_BOARD_ABORT_ACTIVE_HIGH ? level : !level;
}
