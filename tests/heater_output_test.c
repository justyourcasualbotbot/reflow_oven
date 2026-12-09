/**
 * @file heater_output_test.c
 * @brief Unity host tests for the zero-crossing SSR windowed heater output driver (P3.S1.T1).
 *
 * Verifies:
 *   - Default-OFF invariant at init and re-init (SSR pin LOW, TIM6 stopped).
 *   - Window boundaries (0%, 50%, 100% continuous, mid-window buffering, immediate 0% cut).
 *   - Minimum-off-time protection (high-duty clamping, post-force_off hold, mid-window 0->100%
 *     hold, non-multiple min_off rounding, and post-hold min_on sliver suppression).
 *   - End-to-end HAL WS_TIMER_6 + board SSR GPIO (PF12 / PI2) integration.
 *   - Invalid configuration and uninitialized handle error paths.
 */
#include <stdbool.h>
#include <stdint.h>

#include <unity.h>

#include <board_pins.h>
#include <heater_output.h>
#include <ws/hal/stm32f7/gpio.h>
#include <ws/hal/stm32f7/rcc.h>
#include <ws/hal/stm32f7/timer.h>

typedef struct {
    bool level;
    uint32_t on_transitions;
    uint32_t off_transitions;
    uint32_t write_count;
} s_ssr_sink_t;

typedef struct {
    uint32_t count;
    uint16_t last_duty;
    uint32_t last_window_ms;
    uint32_t last_window_count;
} s_window_log_t;

static bool s_ssr_pin_level(void)
{
    ws_gpio_fake_pin_state_t ps = { 0 };
    TEST_ASSERT_TRUE(ws_gpio_fake_get_pin_state(WS_BOARD_SSR_PORT, WS_BOARD_SSR_PIN, &ps));
    TEST_ASSERT_TRUE(ps.configured);
    TEST_ASSERT_EQUAL_INT(WS_GPIO_MODE_OUTPUT_PP, ps.mode);
    TEST_ASSERT_EQUAL_INT(WS_GPIO_PULL_DOWN, ps.pull);
    return ps.level;
}

static void s_ssr_write(void *ctx, bool on)
{
    s_ssr_sink_t *sink = (s_ssr_sink_t *)ctx;
    if (on && !sink->level) {
        sink->on_transitions += 1u;
    } else if (!on && sink->level) {
        sink->off_transitions += 1u;
    }
    sink->level = on;
    sink->write_count += 1u;
}

static void s_on_window(void *ctx, uint16_t duty_permille, uint32_t window_ms,
                        uint32_t window_count)
{
    s_window_log_t *log = (s_window_log_t *)ctx;
    log->count += 1u;
    log->last_duty = duty_permille;
    log->last_window_ms = window_ms;
    log->last_window_count = window_count;
}

void setUp(void)
{
    ws_rcc_fake_reset();
    ws_gpio_fake_reset();
    ws_timer_fake_reset();

    const ws_rcc_cfg_t rcc_cfg = {
        .hse_hz = WS_BOARD_HSE_HZ,
        .hse_bypass = WS_BOARD_HSE_BYPASS,
        .sysclk_hz = 216000000u,
        .apb1_hz = 54000000u,
        .apb2_hz = 108000000u,
    };
    TEST_ASSERT_TRUE(WS_OK(ws_rcc_init(&rcc_cfg)));
}

void tearDown(void)
{
}

static void test_default_off_at_init_and_reinit(void)
{
    ws_heater_output_t out = { 0 };
    const ws_heater_output_cfg_t cfg = ws_heater_output_default_cfg();

    TEST_ASSERT_EQUAL_UINT32(2000u, cfg.window_ms);
    TEST_ASSERT_EQUAL_UINT32(20u, cfg.tick_ms);
    TEST_ASSERT_EQUAL_UINT32(200u, cfg.min_off_ms);
    TEST_ASSERT_EQUAL_UINT32(100u, cfg.min_on_ms);
    TEST_ASSERT_TRUE(cfg.use_hw_timer);

    TEST_ASSERT_TRUE(WS_OK(ws_heater_output_init(&out, &cfg)));
    TEST_ASSERT_FALSE(ws_heater_output_is_on(&out));
    TEST_ASSERT_FALSE(s_ssr_pin_level());

    ws_timer_fake_state_t tstate = { 0 };
    TEST_ASSERT_TRUE(ws_timer_fake_get_state(WS_TIMER_6, &tstate));
    TEST_ASSERT_TRUE(tstate.configured);
    TEST_ASSERT_FALSE(tstate.running);
    TEST_ASSERT_EQUAL_UINT32(20000u, tstate.period_us);
    TEST_ASSERT_EQUAL_UINT32(35u, tstate.psc);
    TEST_ASSERT_EQUAL_UINT32(59999u, tstate.arr);

    /* Setting duty while disabled and advancing clock keeps SSR strictly OFF. */
    TEST_ASSERT_TRUE(WS_OK(ws_heater_output_set_duty(&out, 1000u)));
    ws_timer_fake_advance_us(1000000ULL);
    TEST_ASSERT_FALSE(ws_heater_output_is_on(&out));
    TEST_ASSERT_FALSE(s_ssr_pin_level());

    /* Enable and turn ON, then re-init: must snap back to default-OFF and stop TIM6. */
    TEST_ASSERT_TRUE(WS_OK(ws_heater_output_enable(&out, true)));
    ws_timer_fake_tick(WS_TIMER_6, 1u);
    TEST_ASSERT_TRUE(ws_heater_output_is_on(&out));
    TEST_ASSERT_TRUE(s_ssr_pin_level());

    TEST_ASSERT_TRUE(WS_OK(ws_heater_output_init(&out, &cfg)));
    TEST_ASSERT_FALSE(ws_heater_output_is_on(&out));
    TEST_ASSERT_FALSE(s_ssr_pin_level());
    TEST_ASSERT_TRUE(ws_timer_fake_get_state(WS_TIMER_6, &tstate));
    TEST_ASSERT_FALSE(tstate.running);
}

static void test_window_boundaries_zero_half_and_full_duty(void)
{
    s_ssr_sink_t sink = { 0 };
    s_window_log_t wlog = { 0 };
    ws_heater_output_t out = { 0 };
    ws_heater_output_cfg_t cfg = ws_heater_output_default_cfg();
    cfg.use_hw_timer = false;
    cfg.write_ssr = s_ssr_write;
    cfg.write_ssr_ctx = &sink;
    cfg.on_window = s_on_window;
    cfg.on_window_ctx = &wlog;

    TEST_ASSERT_TRUE(WS_OK(ws_heater_output_init(&out, &cfg)));
    TEST_ASSERT_TRUE(WS_OK(ws_heater_output_enable(&out, true)));

    /* Window 1: 0% duty -> strictly OFF across all 100 ticks (2000 ms). */
    for (uint32_t i = 0u; i < 100u; ++i) {
        ws_heater_output_tick(&out);
        TEST_ASSERT_FALSE(sink.level);
    }
    TEST_ASSERT_EQUAL_UINT32(1u, wlog.count);
    TEST_ASSERT_EQUAL_UINT16(0u, wlog.last_duty);
    TEST_ASSERT_EQUAL_UINT32(0u, sink.on_transitions);

    /* Windows 2-4: 50% duty -> exact 50 ticks (1000 ms) ON + 50 ticks (1000 ms) OFF each. */
    TEST_ASSERT_TRUE(WS_OK(ws_heater_output_set_duty(&out, 500u)));
    for (uint32_t w = 0u; w < 3u; ++w) {
        uint32_t on_ticks = 0u;
        uint32_t off_ticks = 0u;
        for (uint32_t t = 0u; t < 100u; ++t) {
            ws_heater_output_tick(&out);
            if (t < 50u) {
                TEST_ASSERT_TRUE(sink.level);
                on_ticks += 1u;
            } else {
                TEST_ASSERT_FALSE(sink.level);
                off_ticks += 1u;
            }
        }
        TEST_ASSERT_EQUAL_UINT32(50u, on_ticks);
        TEST_ASSERT_EQUAL_UINT32(50u, off_ticks);
    }
    TEST_ASSERT_EQUAL_UINT32(4u, wlog.count);
    TEST_ASSERT_EQUAL_UINT16(500u, wlog.last_duty);

    /* Windows 5-7: 100% duty -> continuously ON across window boundaries with zero dropouts. */
    const uint32_t off_before_full = sink.off_transitions;
    TEST_ASSERT_TRUE(WS_OK(ws_heater_output_set_duty(&out, 1000u)));
    for (uint32_t t = 0u; t < 250u; ++t) {
        ws_heater_output_tick(&out);
        TEST_ASSERT_TRUE(sink.level);
    }
    TEST_ASSERT_EQUAL_UINT32(off_before_full, sink.off_transitions);
    TEST_ASSERT_EQUAL_UINT32(7u, wlog.count);
    TEST_ASSERT_EQUAL_UINT16(1000u, wlog.last_duty);
}

static void test_mid_window_buffering_and_immediate_zero_cut(void)
{
    s_ssr_sink_t sink = { 0 };
    ws_heater_output_t out = { 0 };
    ws_heater_output_cfg_t cfg = ws_heater_output_default_cfg();
    cfg.use_hw_timer = false;
    cfg.write_ssr = s_ssr_write;
    cfg.write_ssr_ctx = &sink;

    TEST_ASSERT_TRUE(WS_OK(ws_heater_output_init(&out, &cfg)));
    TEST_ASSERT_TRUE(WS_OK(ws_heater_output_set_duty(&out, 500u)));
    TEST_ASSERT_TRUE(WS_OK(ws_heater_output_enable(&out, true)));

    /* Run 10 ticks (200 ms) into Window 1, then request 25% (250 permille). */
    for (uint32_t t = 0u; t < 10u; ++t) {
        ws_heater_output_tick(&out);
        TEST_ASSERT_TRUE(sink.level);
    }
    TEST_ASSERT_TRUE(WS_OK(ws_heater_output_set_duty(&out, 250u)));

    /* Window 1 must finish with its latched 50% (ticks 10..49 ON, ticks 50..99 OFF). */
    for (uint32_t t = 10u; t < 100u; ++t) {
        ws_heater_output_tick(&out);
        if (t < 50u) {
            TEST_ASSERT_TRUE(sink.level);
        } else {
            TEST_ASSERT_FALSE(sink.level);
        }
    }

    /* Window 2 latches 25% -> 25 ticks (500 ms) ON, 75 ticks (1500 ms) OFF. */
    for (uint32_t t = 0u; t < 100u; ++t) {
        ws_heater_output_tick(&out);
        if (t < 25u) {
            TEST_ASSERT_TRUE(sink.level);
        } else {
            TEST_ASSERT_FALSE(sink.level);
        }
    }

    /* Window 3 at 100%, then cut to 0% mid-window: SSR must drop OFF immediately! */
    TEST_ASSERT_TRUE(WS_OK(ws_heater_output_set_duty(&out, 1000u)));
    for (uint32_t t = 0u; t < 20u; ++t) {
        ws_heater_output_tick(&out);
        TEST_ASSERT_TRUE(sink.level);
    }
    TEST_ASSERT_TRUE(WS_OK(ws_heater_output_set_duty(&out, 0u)));
    TEST_ASSERT_FALSE(sink.level);
    TEST_ASSERT_FALSE(ws_heater_output_is_on(&out));

    for (uint32_t t = 20u; t < 100u; ++t) {
        ws_heater_output_tick(&out);
        TEST_ASSERT_FALSE(sink.level);
    }
}

static void test_min_off_clamping_and_hold_protection(void)
{
    s_ssr_sink_t sink = { 0 };
    ws_heater_output_t out = { 0 };
    ws_heater_output_cfg_t cfg = ws_heater_output_default_cfg();
    cfg.use_hw_timer = false;
    cfg.write_ssr = s_ssr_write;
    cfg.write_ssr_ctx = &sink;

    TEST_ASSERT_TRUE(WS_OK(ws_heater_output_init(&out, &cfg)));
    TEST_ASSERT_TRUE(WS_OK(ws_heater_output_enable(&out, true)));

    /* 95% duty (1900 ms raw ON) leaves only 100 ms OFF < 200 ms min_off: must clamp to 1800 ms. */
    TEST_ASSERT_TRUE(WS_OK(ws_heater_output_set_duty(&out, 950u)));
    for (uint32_t t = 0u; t < 100u; ++t) {
        ws_heater_output_tick(&out);
        if (t < 90u) {
            TEST_ASSERT_TRUE(sink.level);
        } else {
            TEST_ASSERT_FALSE(sink.level);
        }
    }

    /* Next window at 100% turns ON cleanly at tick 0 because full 200 ms min_off elapsed. */
    TEST_ASSERT_TRUE(WS_OK(ws_heater_output_set_duty(&out, 1000u)));
    ws_heater_output_tick(&out);
    TEST_ASSERT_TRUE(sink.level);

    /* Tiny sliver 3% (60 ms < 100 ms min_on) suppresses to 0 ms ON in Window 3. */
    TEST_ASSERT_TRUE(WS_OK(ws_heater_output_set_duty(&out, 30u)));
    for (uint32_t t = 1u; t < 100u; ++t) {
        ws_heater_output_tick(&out);
        TEST_ASSERT_TRUE(sink.level);
    }
    for (uint32_t t = 0u; t < 100u; ++t) {
        ws_heater_output_tick(&out);
        TEST_ASSERT_FALSE(sink.level);
    }

    /* Turn ON, force_off(), then immediately re-enable at 100%: must hold OFF for 10 ticks. */
    TEST_ASSERT_TRUE(WS_OK(ws_heater_output_set_duty(&out, 1000u)));
    ws_heater_output_tick(&out);
    TEST_ASSERT_TRUE(sink.level);

    ws_heater_output_force_off(&out);
    TEST_ASSERT_FALSE(sink.level);
    TEST_ASSERT_FALSE(ws_heater_output_is_on(&out));

    ws_heater_output_state_t st = { 0 };
    TEST_ASSERT_TRUE(WS_OK(ws_heater_output_get_state(&out, &st)));
    TEST_ASSERT_EQUAL_UINT32(200u, st.min_off_remaining_ms);

    TEST_ASSERT_TRUE(WS_OK(ws_heater_output_set_duty(&out, 1000u)));
    TEST_ASSERT_TRUE(WS_OK(ws_heater_output_enable(&out, true)));

    for (uint32_t t = 0u; t < 10u; ++t) {
        ws_heater_output_tick(&out);
        TEST_ASSERT_FALSE(sink.level);
    }
    ws_heater_output_tick(&out);
    TEST_ASSERT_TRUE(sink.level);
}

static void test_non_multiple_min_off_and_sliver_suppression_after_hold(void)
{
    s_ssr_sink_t sink = { 0 };
    ws_heater_output_t out = { 0 };
    const ws_heater_output_cfg_t cfg = {
        .window_ms = 1000u,
        .tick_ms = 20u,
        .min_off_ms = 150u, /* rounds up to 8 ticks = 160 ms >= 150 ms */
        .min_on_ms = 100u,
        .use_hw_timer = false,
        .write_ssr = s_ssr_write,
        .write_ssr_ctx = &sink,
        .on_window = NULL,
        .on_window_ctx = NULL,
    };

    TEST_ASSERT_TRUE(WS_OK(ws_heater_output_init(&out, &cfg)));
    TEST_ASSERT_TRUE(WS_OK(ws_heater_output_set_duty(&out, 950u)));
    TEST_ASSERT_TRUE(WS_OK(ws_heater_output_enable(&out, true)));

    /* 50 ticks/window; max_nonfull_on = (50 - 8) * 20 = 840 ms (42 ticks ON, 8 ticks = 160 ms OFF).
     */
    for (uint32_t t = 0u; t < 50u; ++t) {
        ws_heater_output_tick(&out);
        if (t < 42u) {
            TEST_ASSERT_TRUE(sink.level);
        } else {
            TEST_ASSERT_FALSE(sink.level);
        }
    }

    /* Turn ON, force_off (150 ms hold = 8 ticks), then request 220 ms ON -> only 60 ms left
     * after 160 ms hold (< 100 ms min_on), so Window must stay OFF instead of emitting a sliver. */
    TEST_ASSERT_TRUE(WS_OK(ws_heater_output_set_duty(&out, 1000u)));
    ws_heater_output_tick(&out);
    TEST_ASSERT_TRUE(sink.level);

    ws_heater_output_force_off(&out);
    TEST_ASSERT_TRUE(WS_OK(ws_heater_output_set_duty(&out, 220u)));
    TEST_ASSERT_TRUE(WS_OK(ws_heater_output_enable(&out, true)));

    for (uint32_t t = 0u; t < 50u; ++t) {
        ws_heater_output_tick(&out);
        TEST_ASSERT_FALSE(sink.level);
    }

    /* Following window has no hold active and delivers full 220 ms (11 ticks) cleanly. */
    for (uint32_t t = 0u; t < 50u; ++t) {
        ws_heater_output_tick(&out);
        if (t < 11u) {
            TEST_ASSERT_TRUE(sink.level);
        } else {
            TEST_ASSERT_FALSE(sink.level);
        }
    }
}

static void test_hw_timer_and_board_ssr_pin_end_to_end(void)
{
    ws_heater_output_t out = { 0 };
    const ws_heater_output_cfg_t cfg = ws_heater_output_default_cfg();

    TEST_ASSERT_TRUE(WS_OK(ws_heater_output_init(&out, &cfg)));
    TEST_ASSERT_TRUE(WS_OK(ws_heater_output_set_duty(&out, 500u)));
    TEST_ASSERT_TRUE(WS_OK(ws_heater_output_enable(&out, true)));

    ws_timer_fake_state_t tstate = { 0 };
    TEST_ASSERT_TRUE(ws_timer_fake_get_state(WS_TIMER_6, &tstate));
    TEST_ASSERT_TRUE(tstate.running);

    /* Advance 1000 ms (50 ticks of 20 ms): SSR GPIO stays HIGH. */
    for (uint32_t i = 0u; i < 50u; ++i) {
        ws_timer_fake_advance_us(20000ULL);
        TEST_ASSERT_TRUE(s_ssr_pin_level());
    }

    /* Advance another 1000 ms (50 ticks): SSR GPIO stays LOW. */
    for (uint32_t i = 0u; i < 50u; ++i) {
        ws_timer_fake_advance_us(20000ULL);
        TEST_ASSERT_FALSE(s_ssr_pin_level());
    }

    /* Next window turns ON, then immediate duty=0 followed by duty=1000 before next tick:
     * physical pin drops LOW immediately and min_off_ms (200 ms) is still enforced on tick! */
    ws_timer_fake_advance_us(20000ULL);
    TEST_ASSERT_TRUE(s_ssr_pin_level());

    TEST_ASSERT_TRUE(WS_OK(ws_heater_output_set_duty(&out, 0u)));
    TEST_ASSERT_FALSE(s_ssr_pin_level());
    TEST_ASSERT_FALSE(ws_heater_output_is_on(&out));

    /* Request 1000 before next tick: must NOT clear immediate_off_req or bypass min_off. */
    TEST_ASSERT_TRUE(WS_OK(ws_heater_output_set_duty(&out, 1000u)));
    TEST_ASSERT_FALSE(ws_heater_output_is_on(&out));

    ws_timer_fake_advance_us(20000ULL);
    TEST_ASSERT_FALSE(s_ssr_pin_level());
    ws_heater_output_state_t st = { 0 };
    TEST_ASSERT_TRUE(WS_OK(ws_heater_output_get_state(&out, &st)));
    TEST_ASSERT_EQUAL_UINT32(180u, st.min_off_remaining_ms);

    /* Finish window 2 OFF, then window 3 turns ON. */
    ws_timer_fake_advance_us(98ULL * 20000ULL);
    TEST_ASSERT_FALSE(s_ssr_pin_level());
    ws_timer_fake_advance_us(20000ULL);
    TEST_ASSERT_TRUE(s_ssr_pin_level());

    /* force_off stops TIM6 and drives board SSR pin LOW immediately. */
    ws_heater_output_force_off(&out);
    TEST_ASSERT_FALSE(s_ssr_pin_level());
    TEST_ASSERT_TRUE(ws_timer_fake_get_state(WS_TIMER_6, &tstate));
    TEST_ASSERT_FALSE(tstate.running);

    /* force_off(NULL) is safe. */
    ws_heater_output_force_off(NULL);
    TEST_ASSERT_FALSE(s_ssr_pin_level());
}

static void test_invalid_configs_and_uninitialized_rejected(void)
{
    ws_heater_output_t out = { 0 };
    ws_heater_output_state_t st = { 0 };
    ws_heater_output_cfg_t cfg = ws_heater_output_default_cfg();
    cfg.use_hw_timer = false;

    /* Uninitialized handle rejections. */
    TEST_ASSERT_EQUAL_INT(WS_HEATER_OUT_NOT_INIT, ws_heater_output_enable(&out, true).code);
    TEST_ASSERT_EQUAL_INT(WS_HEATER_OUT_NOT_INIT, ws_heater_output_set_duty(&out, 500u).code);
    TEST_ASSERT_FALSE(ws_heater_output_is_on(&out));

    /* NULL arguments. */
    TEST_ASSERT_EQUAL_INT(WS_HEATER_OUT_BAD_CONFIG, ws_heater_output_init(NULL, &cfg).code);
    TEST_ASSERT_EQUAL_INT(WS_HEATER_OUT_BAD_CONFIG, ws_heater_output_init(&out, NULL).code);
    TEST_ASSERT_EQUAL_INT(WS_HEATER_OUT_BAD_CONFIG, ws_heater_output_get_state(NULL, &st).code);
    TEST_ASSERT_EQUAL_INT(WS_HEATER_OUT_BAD_CONFIG, ws_heater_output_get_state(&out, NULL).code);

    /* Invalid timing geometries. */
    ws_heater_output_cfg_t bad = cfg;
    bad.window_ms = 0u;
    TEST_ASSERT_EQUAL_INT(WS_HEATER_OUT_BAD_CONFIG, ws_heater_output_init(&out, &bad).code);

    bad = cfg;
    bad.tick_ms = 0u;
    TEST_ASSERT_EQUAL_INT(WS_HEATER_OUT_BAD_CONFIG, ws_heater_output_init(&out, &bad).code);

    bad = cfg;
    bad.window_ms = 2010u; /* not divisible by 20 ms */
    TEST_ASSERT_EQUAL_INT(WS_HEATER_OUT_BAD_CONFIG, ws_heater_output_init(&out, &bad).code);

    bad = cfg;
    bad.window_ms = 20u; /* < 2 ticks */
    TEST_ASSERT_EQUAL_INT(WS_HEATER_OUT_BAD_CONFIG, ws_heater_output_init(&out, &bad).code);

    bad = cfg;
    bad.min_off_ms = 2000u; /* >= window_ms */
    TEST_ASSERT_EQUAL_INT(WS_HEATER_OUT_BAD_CONFIG, ws_heater_output_init(&out, &bad).code);

    bad = cfg;
    bad.min_on_ms = 1200u;
    bad.min_off_ms = 900u; /* sum > window_ms */
    TEST_ASSERT_EQUAL_INT(WS_HEATER_OUT_BAD_CONFIG, ws_heater_output_init(&out, &bad).code);

    /* Valid init then out-of-range duty (> 1000). */
    TEST_ASSERT_TRUE(WS_OK(ws_heater_output_init(&out, &cfg)));
    TEST_ASSERT_EQUAL_INT(WS_HEATER_OUT_BAD_CONFIG, ws_heater_output_set_duty(&out, 1001u).code);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_default_off_at_init_and_reinit);
    RUN_TEST(test_window_boundaries_zero_half_and_full_duty);
    RUN_TEST(test_mid_window_buffering_and_immediate_zero_cut);
    RUN_TEST(test_min_off_clamping_and_hold_protection);
    RUN_TEST(test_non_multiple_min_off_and_sliver_suppression_after_hold);
    RUN_TEST(test_hw_timer_and_board_ssr_pin_end_to_end);
    RUN_TEST(test_invalid_configs_and_uninitialized_rejected);
    return UNITY_END();
}
