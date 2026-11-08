/**
 * @file timebase_test.c
 * @brief Standalone host tests for ws-hal-stm32f7 TIMEBASE (plain assert-style,
 *        zero external deps — no test framework).
 *
 * Runs against fake/timebase_fake.c (test seams) and prints one summary line.
 * Exit code: 0 = all green, non-zero = at least one failure.
 */

#include <stdio.h>

#include <ws/hal/stm32f7/timebase.h>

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
static const ws_timebase_cfg_t k_timebase_cfg = {
    .sysclk_hz = 216000000u,
};

static void test_fake_clock_round_trip(void)
{
    /* set / advance / read round-trip — the steerable clock */
    ws_timebase_fake_reset();
    CHECK(ws_time_us() == 0u);

    ws_timebase_fake_set_us(12345u);
    CHECK(ws_time_us() == 12345u);

    ws_timebase_fake_advance_us(55u);
    CHECK(ws_time_us() == 12400u);

    ws_timebase_fake_advance_us(0u);
    CHECK(ws_time_us() == 12400u);

    ws_timebase_fake_set_us(0u);
    CHECK(ws_time_us() == 0u);

    /* 64-bit range: far beyond any 32-bit microsecond counter */
    ws_timebase_fake_set_us(5000000000ull);
    CHECK(ws_time_us() == 5000000000ull);
    ws_timebase_fake_advance_us(1000ull);
    CHECK(ws_time_us() == 5000001000ull);
}

static void test_delay_consumes_fake_time(void)
{
    /* delays consume exactly the requested fake time */
    ws_timebase_fake_reset();
    ws_timebase_fake_set_us(1000u);

    ws_time_delay_ms(5);
    CHECK(ws_time_us() == 6000u); /* 5 ms = 5000 us */

    ws_time_delay_us(250);
    CHECK(ws_time_us() == 6250u);

    ws_time_delay_ms(1);
    CHECK(ws_time_us() == 7250u);

    /* zero delays consume nothing */
    ws_time_delay_ms(0);
    ws_time_delay_us(0);
    CHECK(ws_time_us() == 7250u);

    /* large delay: 64-bit scaling, total beyond 2^32 us (a 32-bit ms->us
     * total would overflow here) */
    ws_time_delay_ms(5000000u);
    CHECK(ws_time_us() == 7250u + 5000000000ull);
}

static void test_init_accepts_config(void)
{
    /* accepted configs restart the clock at 0 (mirrors the target) */
    ws_timebase_fake_reset();
    ws_timebase_fake_set_us(42u);
    CHECK(ws_timebase_init(&k_timebase_cfg) == WS_TIMEBASE_OK);
    CHECK(ws_time_us() == 0u);

    /* boundary: the smallest accepted clock (1 MHz exactly) */
    const ws_timebase_cfg_t k_timebase_cfg_1m = {
        .sysclk_hz = 1000000u,
    };
    CHECK(ws_timebase_init(&k_timebase_cfg_1m) == WS_TIMEBASE_OK);

    /* boundary: the largest accepted clock (216 MHz exactly) */
    const ws_timebase_cfg_t k_timebase_cfg_max = {
        .sysclk_hz = 216000000u,
    };
    CHECK(ws_timebase_init(&k_timebase_cfg_max) == WS_TIMEBASE_OK);
}

static void test_bad_config(void)
{
    /* rejected loudly, nothing half-configured */
    ws_timebase_fake_reset();
    CHECK(ws_timebase_init(NULL) == WS_TIMEBASE_BAD_CONFIG);

    const ws_timebase_cfg_t k_timebase_cfg_zero = {
        .sysclk_hz = 0u,
    };
    CHECK(ws_timebase_init(&k_timebase_cfg_zero) == WS_TIMEBASE_BAD_CONFIG);

    /* not an exact multiple of 1 MHz */
    const ws_timebase_cfg_t k_timebase_cfg_frac = {
        .sysclk_hz = 216000001u,
    };
    CHECK(ws_timebase_init(&k_timebase_cfg_frac) == WS_TIMEBASE_BAD_CONFIG);

    /* over the provisional 216 MHz limit */
    const ws_timebase_cfg_t k_timebase_cfg_over = {
        .sysclk_hz = 217000000u,
    };
    CHECK(ws_timebase_init(&k_timebase_cfg_over) == WS_TIMEBASE_BAD_CONFIG);

    /* a rejected init never touches the clock */
    ws_timebase_fake_set_us(123u);
    CHECK(ws_timebase_init(NULL) == WS_TIMEBASE_BAD_CONFIG);
    CHECK(ws_time_us() == 123u);
    CHECK(ws_timebase_init(&k_timebase_cfg_over) == WS_TIMEBASE_BAD_CONFIG);
    CHECK(ws_time_us() == 123u);
}

static void test_error_messages(void)
{
    CHECK(ws_timebase_error_message(WS_TIMEBASE_OK) != NULL);
    CHECK(ws_timebase_error_message(WS_TIMEBASE_BAD_CONFIG) != NULL);
}

int main(void)
{
    test_fake_clock_round_trip();

    test_delay_consumes_fake_time();

    test_init_accepts_config();

    test_bad_config();

    test_error_messages();

    (void)printf("timebase_test: %s (%d checks, %d failures)\n",
                 (s_failures == 0) ? "PASS" : "FAIL", s_checks, s_failures);
    return (s_failures == 0) ? 0 : 1;
}
