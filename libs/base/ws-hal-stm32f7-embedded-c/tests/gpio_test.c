/**
 * @file gpio_test.c
 * @brief Standalone host tests for ws-hal-stm32f7 GPIO (plain assert-style,
 *        zero external deps — no test framework).
 *
 * Runs against fake/gpio_fake.c (test seams) and prints one summary line.
 * Exit code: 0 = all green, non-zero = at least one failure.
 */

#include <stdio.h>

#include <ws/hal/stm32f7/gpio.h>

/* ---- tiny assert-style harness (no framework, no heap) ---- */
static int s_checks = 0;
static int s_failures = 0;

#define CHECK(cond)                                                          \
    do {                                                                     \
        ++s_checks;                                                          \
        if (!(cond)) {                                                       \
            ++s_failures;                                                    \
            (void)printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);     \
        }                                                                    \
    } while (0)

/* ---- config tables: const, designated initializers, k_<periph>_cfg ---- */
static const ws_gpio_cfg_t k_gpio_led_cfg = {
    .mode = WS_GPIO_MODE_OUTPUT_PP,
    .pull = WS_GPIO_PULL_NONE,
    .speed = WS_GPIO_SPEED_LOW,
    .af = 0,
};

static const ws_gpio_cfg_t k_gpio_uart_af_cfg = {
    .mode = WS_GPIO_MODE_ALTERNATE,
    .pull = WS_GPIO_PULL_UP,
    .speed = WS_GPIO_SPEED_VERY_HIGH,
    .af = 7,
};

static const ws_gpio_cfg_t k_gpio_btn_cfg = {
    .mode = WS_GPIO_MODE_INPUT,
    .pull = WS_GPIO_PULL_UP,
    .speed = WS_GPIO_SPEED_LOW,
    .af = 0,
};

static void reset_all(void)
{
    ws_gpio_fake_reset();
    ws_rcc_fake_reset();
}

static void test_init_from_config(void)
{
    ws_gpio_fake_pin_state_t st;

    /* Plain output pin from its config table. */
    ws_gpio_t led = { .port = WS_GPIO_PORT_A, .pin = 5 };
    CHECK(ws_gpio_init(&led, &k_gpio_led_cfg) == WS_GPIO_OK);
    CHECK(ws_gpio_fake_get_pin_state(led.port, led.pin, &st));
    CHECK(st.configured);
    CHECK(st.mode == WS_GPIO_MODE_OUTPUT_PP);
    CHECK(st.pull == WS_GPIO_PULL_NONE);
    CHECK(st.speed == WS_GPIO_SPEED_LOW);
    CHECK(st.af == 0);
    CHECK(ws_rcc_fake_port_enabled(WS_GPIO_PORT_A));

    /* Alternate-function pin: mode/pull/speed/af all set from the table. */
    ws_gpio_t uart_tx = { .port = WS_GPIO_PORT_B, .pin = 7 };
    CHECK(ws_gpio_init(&uart_tx, &k_gpio_uart_af_cfg) == WS_GPIO_OK);
    CHECK(ws_gpio_fake_get_pin_state(uart_tx.port, uart_tx.pin, &st));
    CHECK(st.configured);
    CHECK(st.mode == WS_GPIO_MODE_ALTERNATE);
    CHECK(st.pull == WS_GPIO_PULL_UP);
    CHECK(st.speed == WS_GPIO_SPEED_VERY_HIGH);
    CHECK(st.af == 7);
    CHECK(ws_rcc_fake_port_enabled(WS_GPIO_PORT_B));
}

static void test_write_read_toggle(void)
{
    ws_gpio_t led = { .port = WS_GPIO_PORT_C, .pin = 13 };
    bool level = false;

    CHECK(ws_gpio_init(&led, &k_gpio_led_cfg) == WS_GPIO_OK);

    /* write/read round-trip */
    CHECK(ws_gpio_write(&led, true) == WS_GPIO_OK);
    CHECK(ws_gpio_read(&led, &level) == WS_GPIO_OK && level == true);
    CHECK(ws_gpio_write(&led, false) == WS_GPIO_OK);
    CHECK(ws_gpio_read(&led, &level) == WS_GPIO_OK && level == false);

    /* toggle round-trip */
    CHECK(ws_gpio_toggle(&led) == WS_GPIO_OK);
    CHECK(ws_gpio_read(&led, &level) == WS_GPIO_OK && level == true);
    CHECK(ws_gpio_toggle(&led) == WS_GPIO_OK);
    CHECK(ws_gpio_read(&led, &level) == WS_GPIO_OK && level == false);

    /* injected read values win over the driven level (input pin scenario) */
    ws_gpio_t btn = { .port = WS_GPIO_PORT_G, .pin = 2 };
    CHECK(ws_gpio_init(&btn, &k_gpio_btn_cfg) == WS_GPIO_OK);
    CHECK(ws_gpio_read(&btn, &level) == WS_GPIO_OK && level == false);
    ws_gpio_fake_inject_read(btn.port, btn.pin, true);
    CHECK(ws_gpio_read(&btn, &level) == WS_GPIO_OK && level == true);
    ws_gpio_fake_inject_read(btn.port, btn.pin, false);
    CHECK(ws_gpio_read(&btn, &level) == WS_GPIO_OK && level == false);
}

static void test_bad_pin(void)
{
    ws_gpio_fake_pin_state_t st;
    bool level = false;

    /* pin 16+ is rejected loudly and never half-configures */
    ws_gpio_t bad = { .port = WS_GPIO_PORT_A, .pin = 16 };
    CHECK(ws_gpio_init(&bad, &k_gpio_led_cfg) == WS_GPIO_BAD_PIN);
    CHECK(!ws_gpio_fake_get_pin_state(bad.port, bad.pin, &st)); /* out of range */
    CHECK(!ws_gpio_fake_get_pin_state(WS_GPIO_PORT_A, 0, &st) || !st.configured);

    bad.pin = 255;
    CHECK(ws_gpio_init(&bad, &k_gpio_led_cfg) == WS_GPIO_BAD_PIN);

    /* port out of range */
    ws_gpio_t bad_port = { .port = (ws_gpio_port_t)(WS_GPIO_PORT_K + 1), .pin = 0 };
    CHECK(ws_gpio_init(&bad_port, &k_gpio_led_cfg) == WS_GPIO_BAD_PIN);

    /* NULL handle */
    CHECK(ws_gpio_init(NULL, &k_gpio_led_cfg) == WS_GPIO_BAD_PIN);

    /* interface calls reject bad handles too */
    ws_gpio_t pin16 = { .port = WS_GPIO_PORT_A, .pin = 16 };
    CHECK(ws_gpio_write(&pin16, true) == WS_GPIO_BAD_PIN);
    CHECK(ws_gpio_read(&pin16, &level) == WS_GPIO_BAD_PIN);
    CHECK(ws_gpio_toggle(&pin16) == WS_GPIO_BAD_PIN);
    CHECK(ws_gpio_read(NULL, &level) == WS_GPIO_BAD_PIN);
}

static void test_bad_config(void)
{
    ws_gpio_fake_pin_state_t st;
    ws_gpio_t pin = { .port = WS_GPIO_PORT_D, .pin = 0 };

    /* NULL config */
    CHECK(ws_gpio_init(&pin, NULL) == WS_GPIO_BAD_CONFIG);
    CHECK(!ws_gpio_fake_get_pin_state(pin.port, pin.pin, &st) || !st.configured);

    /* enum values out of range */
    ws_gpio_cfg_t bad = k_gpio_led_cfg;
    bad.mode = (ws_gpio_mode_t)99;
    CHECK(ws_gpio_init(&pin, &bad) == WS_GPIO_BAD_CONFIG);

    bad = k_gpio_led_cfg;
    bad.pull = (ws_gpio_pull_t)99;
    CHECK(ws_gpio_init(&pin, &bad) == WS_GPIO_BAD_CONFIG);

    bad = k_gpio_led_cfg;
    bad.speed = (ws_gpio_speed_t)99;
    CHECK(ws_gpio_init(&pin, &bad) == WS_GPIO_BAD_CONFIG);

    /* af > 15 */
    bad = k_gpio_uart_af_cfg;
    bad.af = 16;
    CHECK(ws_gpio_init(&pin, &bad) == WS_GPIO_BAD_CONFIG);

    /* read() with NULL out */
    CHECK(ws_gpio_read(&pin, NULL) == WS_GPIO_BAD_CONFIG);

    /* never half-configures: a bad init leaves an already-good pin untouched */
    CHECK(ws_gpio_init(&pin, &k_gpio_led_cfg) == WS_GPIO_OK);
    bad = k_gpio_led_cfg;
    bad.mode = (ws_gpio_mode_t)99;
    CHECK(ws_gpio_init(&pin, &bad) == WS_GPIO_BAD_CONFIG);
    CHECK(ws_gpio_fake_get_pin_state(pin.port, pin.pin, &st));
    CHECK(st.configured && st.mode == WS_GPIO_MODE_OUTPUT_PP);
}

static void test_error_messages(void)
{
    CHECK(ws_gpio_error_message(WS_GPIO_OK) != NULL);
    CHECK(ws_gpio_error_message(WS_GPIO_BAD_PIN) != NULL);
    CHECK(ws_gpio_error_message(WS_GPIO_BAD_CONFIG) != NULL);
}

int main(void)
{
    reset_all();
    test_init_from_config();

    reset_all();
    test_write_read_toggle();

    reset_all();
    test_bad_pin();

    reset_all();
    test_bad_config();

    test_error_messages();

    (void)printf("gpio_test: %s (%d checks, %d failures)\n",
                 (s_failures == 0) ? "PASS" : "FAIL", s_checks, s_failures);
    return (s_failures == 0) ? 0 : 1;
}
