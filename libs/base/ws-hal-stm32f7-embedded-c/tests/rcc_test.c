/**
 * @file rcc_test.c
 * @brief Standalone host tests for ws-hal-stm32f7 RCC (plain assert-style,
 *        zero external deps — no test framework).
 *
 * Runs against fake/rcc_fake.c (test seams) and prints one summary line.
 * Exit code: 0 = all green, non-zero = at least one failure.
 */

#include <stdio.h>

#include <ws/hal/stm32f7/rcc.h>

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
static const ws_rcc_cfg_t k_rcc_cfg = {
    .sysclk_hz = 216000000u,
    .apb1_hz = 54000000u,
    .apb2_hz = 108000000u,
};

static void test_init_derives_state(void)
{
    ws_rcc_fake_state_t st;

    /* 216/54/108 MHz -> APB1 /4, APB2 /2 */
    ws_rcc_fake_reset();
    CHECK(ws_rcc_init(&k_rcc_cfg) == WS_RCC_OK);
    ws_rcc_fake_get_state(&st);
    CHECK(st.sysclk_hz == 216000000u);
    CHECK(st.apb1_hz == 54000000u);
    CHECK(st.apb2_hz == 108000000u);
    CHECK(st.apb1_prescaler == 4u);
    CHECK(st.apb2_prescaler == 2u);

    /* 180/45/90 MHz -> APB1 /4, APB2 /2 */
    const ws_rcc_cfg_t k_rcc_cfg_180m = {
        .sysclk_hz = 180000000u,
        .apb1_hz = 45000000u,
        .apb2_hz = 90000000u,
    };
    ws_rcc_fake_reset();
    CHECK(ws_rcc_init(&k_rcc_cfg_180m) == WS_RCC_OK);
    ws_rcc_fake_get_state(&st);
    CHECK(st.apb1_prescaler == 4u);
    CHECK(st.apb2_prescaler == 2u);

    /* undivided buses are legal: /1 and /2 */
    const ws_rcc_cfg_t k_rcc_cfg_48m = {
        .sysclk_hz = 48000000u,
        .apb1_hz = 48000000u,
        .apb2_hz = 24000000u,
    };
    ws_rcc_fake_reset();
    CHECK(ws_rcc_init(&k_rcc_cfg_48m) == WS_RCC_OK);
    ws_rcc_fake_get_state(&st);
    CHECK(st.apb1_prescaler == 1u);
    CHECK(st.apb2_prescaler == 2u);
}

static void test_bad_frequency(void)
{
    ws_rcc_fake_state_t st;

    /* rejected loudly, nothing half-configured */
    ws_rcc_fake_reset();
    CHECK(ws_rcc_init(NULL) == WS_RCC_BAD_FREQ);
    ws_rcc_fake_get_state(&st);
    CHECK(st.sysclk_hz == 0u);

    /* zero frequencies */
    ws_rcc_cfg_t bad = k_rcc_cfg;
    bad.sysclk_hz = 0u;
    CHECK(ws_rcc_init(&bad) == WS_RCC_BAD_FREQ);

    bad = k_rcc_cfg;
    bad.apb1_hz = 0u;
    CHECK(ws_rcc_init(&bad) == WS_RCC_BAD_FREQ);

    bad = k_rcc_cfg;
    bad.apb2_hz = 0u;
    CHECK(ws_rcc_init(&bad) == WS_RCC_BAD_FREQ);

    /* over-limit (provisional caps: sysclk 216M, apb1 54M, apb2 108M) */
    bad = k_rcc_cfg;
    bad.sysclk_hz = 217000000u;
    CHECK(ws_rcc_init(&bad) == WS_RCC_BAD_FREQ);

    bad = k_rcc_cfg;
    bad.apb1_hz = 55000000u;
    CHECK(ws_rcc_init(&bad) == WS_RCC_BAD_FREQ);

    bad = k_rcc_cfg;
    bad.apb2_hz = 110000000u;
    CHECK(ws_rcc_init(&bad) == WS_RCC_BAD_FREQ);

    /* APB faster than sysclk */
    bad.sysclk_hz = 40000000u;
    bad.apb1_hz = 50000000u;
    bad.apb2_hz = 20000000u;
    CHECK(ws_rcc_init(&bad) == WS_RCC_BAD_FREQ);

    /* underivable ratio (no exact {1,2,4,8,16} prescaler: 216/36 = 6) */
    bad = k_rcc_cfg;
    bad.apb1_hz = 36000000u;
    CHECK(ws_rcc_init(&bad) == WS_RCC_BAD_FREQ);

    /* never half-configures: a bad init leaves previous state untouched */
    ws_rcc_fake_reset();
    CHECK(ws_rcc_init(&k_rcc_cfg) == WS_RCC_OK);
    bad = k_rcc_cfg;
    bad.sysclk_hz = 0u;
    CHECK(ws_rcc_init(&bad) == WS_RCC_BAD_FREQ);
    ws_rcc_fake_get_state(&st);
    CHECK(st.sysclk_hz == 216000000u && st.apb1_prescaler == 4u &&
          st.apb2_prescaler == 2u);
}

static void test_port_enable(void)
{
    ws_rcc_fake_reset();

    /* idempotent: one effective enable, repeated calls succeed */
    CHECK(ws_rcc_enable_gpio_port(WS_GPIO_PORT_A) == WS_RCC_OK);
    CHECK(ws_rcc_enable_gpio_port(WS_GPIO_PORT_A) == WS_RCC_OK);
    CHECK(ws_rcc_fake_port_enabled(WS_GPIO_PORT_A));
    CHECK(ws_rcc_fake_port_enable_count(WS_GPIO_PORT_A) == 1u);

    /* every port A..K enables */
    for (unsigned p = 0u; p < (unsigned)WS_GPIO_PORT_COUNT; ++p) {
        CHECK(ws_rcc_enable_gpio_port((ws_gpio_port_t)p) == WS_RCC_OK);
        CHECK(ws_rcc_fake_port_enabled((ws_gpio_port_t)p));
    }
    CHECK(ws_rcc_fake_port_enable_count(WS_GPIO_PORT_A) == 1u);

    /* out-of-range ports rejected loudly */
    CHECK(ws_rcc_enable_gpio_port((ws_gpio_port_t)(WS_GPIO_PORT_K + 1)) ==
          WS_RCC_BAD_PORT);
    CHECK(ws_rcc_enable_gpio_port((ws_gpio_port_t)255) == WS_RCC_BAD_PORT);
    CHECK(!ws_rcc_fake_port_enabled((ws_gpio_port_t)(WS_GPIO_PORT_K + 1)));
    CHECK(ws_rcc_fake_port_enable_count((ws_gpio_port_t)255) == 0u);
}

static void test_error_messages(void)
{
    CHECK(ws_rcc_error_message(WS_RCC_OK) != NULL);
    CHECK(ws_rcc_error_message(WS_RCC_BAD_FREQ) != NULL);
    CHECK(ws_rcc_error_message(WS_RCC_BAD_PORT) != NULL);
}

int main(void)
{
    test_init_derives_state();
    test_bad_frequency();
    test_port_enable();
    test_error_messages();

    (void)printf("rcc_test: %s (%d checks, %d failures)\n",
                 (s_failures == 0) ? "PASS" : "FAIL", s_checks, s_failures);
    return (s_failures == 0) ? 0 : 1;
}
