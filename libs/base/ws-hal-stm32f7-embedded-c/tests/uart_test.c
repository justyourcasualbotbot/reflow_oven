/**
 * @file uart_test.c
 * @brief Standalone host tests for ws-hal-stm32f7 UART console (plain assert-style,
 *        zero external deps — no test framework).
 *
 * Runs against fake/uart_fake.c (test seams) + fake/gpio_fake.c (pin
 * observation) and prints one summary line.
 * Exit code: 0 = all green, non-zero = at least one failure.
 */

#include <stdio.h>
#include <string.h>

#include <ws/hal/stm32f7/uart.h>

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

/* ---- config table: const, designated initializers, k_<periph>_cfg ---- */
static const ws_uart_cfg_t k_uart_cfg = {
    .baud = 115200u,
    .tx_pin = { .port = WS_GPIO_PORT_A, .pin = 9 },
    .rx_pin = { .port = WS_GPIO_PORT_B, .pin = 7 },
    .af = 7,
};

static void reset_all(void)
{
    ws_uart_fake_reset();
    ws_gpio_fake_reset();
    ws_rcc_fake_reset();
}

static void test_init_from_config(void)
{
    ws_gpio_fake_pin_state_t st;

    /* console config: USART1 on the ST-Link VCP (TX PA9, RX PB7, AF7) */
    reset_all();
    CHECK(ws_uart_init(&k_uart_cfg) == WS_UART_OK);

    /* pins/AF visible via the gpio fake — TX */
    CHECK(ws_gpio_fake_get_pin_state(WS_GPIO_PORT_A, 9, &st));
    CHECK(st.configured);
    CHECK(st.mode == WS_GPIO_MODE_ALTERNATE);
    CHECK(st.af == 7);

    /* pins/AF visible via the gpio fake — RX */
    CHECK(ws_gpio_fake_get_pin_state(WS_GPIO_PORT_B, 7, &st));
    CHECK(st.configured);
    CHECK(st.mode == WS_GPIO_MODE_ALTERNATE);
    CHECK(st.af == 7);

    /* pin config came through gpio.h -> rcc.h: port clocks enabled */
    CHECK(ws_rcc_fake_port_enabled(WS_GPIO_PORT_A));
    CHECK(ws_rcc_fake_port_enabled(WS_GPIO_PORT_B));
}

static void test_write_order(void)
{
    uint8_t out[8];

    reset_all();
    CHECK(ws_uart_init(&k_uart_cfg) == WS_UART_OK);

    /* write + write_str land in the capture buffer in order */
    const uint8_t abc[] = { 'a', 'b', 'c' };
    CHECK(ws_uart_write(abc, 3) == 3);
    CHECK(ws_uart_write_str("de") == 2);
    CHECK(ws_uart_fake_take_output(out, sizeof out) == 5);
    CHECK(memcmp(out, "abcde", 5) == 0);

    /* the take drained the buffer */
    CHECK(ws_uart_fake_take_output(out, sizeof out) == 0);

    /* NULL / zero-length writes write nothing */
    CHECK(ws_uart_write(NULL, 3) == 0);
    CHECK(ws_uart_write(abc, 0) == 0);
    CHECK(ws_uart_write_str(NULL) == 0);
    CHECK(ws_uart_fake_take_output(out, sizeof out) == 0);

    /* partial takes keep the remainder in order */
    CHECK(ws_uart_write_str("hello") == 5);
    CHECK(ws_uart_fake_take_output(out, 2) == 2);
    CHECK(out[0] == 'h' && out[1] == 'e');
    CHECK(ws_uart_fake_take_output(out, sizeof out) == 3);
    CHECK(memcmp(out, "llo", 3) == 0);
    CHECK(ws_uart_fake_take_output(out, sizeof out) == 0);
}

static void test_rx_round_trip(void)
{
    uint8_t b = 0;

    reset_all();
    CHECK(ws_uart_init(&k_uart_cfg) == WS_UART_OK);

    /* empty RX: read_byte reports no data */
    CHECK(!ws_uart_read_byte(&b));

    /* inject + read_byte round-trip, in order */
    const uint8_t rx[] = { 'h', 'i' };
    ws_uart_fake_inject_rx(rx, 2);
    CHECK(ws_uart_read_byte(&b) && b == 'h');
    CHECK(ws_uart_read_byte(&b) && b == 'i');
    CHECK(!ws_uart_read_byte(&b)); /* drained */

    /* NULL out is never a byte */
    CHECK(!ws_uart_read_byte(NULL));

    /* NULL injection is a no-op */
    ws_uart_fake_inject_rx(NULL, 2);
    CHECK(!ws_uart_read_byte(&b));
}

static void test_bad_config(void)
{
    ws_gpio_fake_pin_state_t st;
    ws_uart_cfg_t bad;

    reset_all();

    /* rejected loudly, never half-configures */
    CHECK(ws_uart_init(NULL) == WS_UART_BAD_CONFIG);
    CHECK(!ws_gpio_fake_get_pin_state(WS_GPIO_PORT_A, 9, &st) || !st.configured);

    /* bad baud 0 */
    bad = k_uart_cfg;
    bad.baud = 0u;
    CHECK(ws_uart_init(&bad) == WS_UART_BAD_CONFIG);

    /* invalid pin handles */
    bad = k_uart_cfg;
    bad.tx_pin.pin = 16;
    CHECK(ws_uart_init(&bad) == WS_UART_BAD_CONFIG);

    bad = k_uart_cfg;
    bad.rx_pin.pin = 255;
    CHECK(ws_uart_init(&bad) == WS_UART_BAD_CONFIG);

    bad = k_uart_cfg;
    bad.tx_pin.port = (ws_gpio_port_t)(WS_GPIO_PORT_K + 1);
    CHECK(ws_uart_init(&bad) == WS_UART_BAD_CONFIG);

    /* af > 15 */
    bad = k_uart_cfg;
    bad.af = 16;
    CHECK(ws_uart_init(&bad) == WS_UART_BAD_CONFIG);

    /* never half-configures: a bad init leaves good pins untouched */
    CHECK(ws_uart_init(&k_uart_cfg) == WS_UART_OK);
    bad = k_uart_cfg;
    bad.baud = 0u;
    CHECK(ws_uart_init(&bad) == WS_UART_BAD_CONFIG);
    CHECK(ws_gpio_fake_get_pin_state(WS_GPIO_PORT_A, 9, &st));
    CHECK(st.configured && st.mode == WS_GPIO_MODE_ALTERNATE && st.af == 7);
    CHECK(ws_gpio_fake_get_pin_state(WS_GPIO_PORT_B, 7, &st));
    CHECK(st.configured && st.mode == WS_GPIO_MODE_ALTERNATE && st.af == 7);
}

static void test_error_messages(void)
{
    CHECK(ws_uart_error_message(WS_UART_OK) != NULL);
    CHECK(ws_uart_error_message(WS_UART_BAD_CONFIG) != NULL);
    CHECK(ws_uart_error_message(WS_UART_BUSY) != NULL);
    CHECK(ws_uart_error_message(WS_UART_NO_DATA) != NULL);
}

int main(void)
{
    reset_all();
    test_init_from_config();

    test_write_order();

    test_rx_round_trip();

    test_bad_config();

    test_error_messages();

    (void)printf("uart_test: %s (%d checks, %d failures)\n",
                 (s_failures == 0) ? "PASS" : "FAIL", s_checks, s_failures);
    return (s_failures == 0) ? 0 : 1;
}
