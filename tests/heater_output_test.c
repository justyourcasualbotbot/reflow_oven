/**
 * @file heater_output_test.c
 * @brief Unity host tests for the windowed SSR heater driver (P3.S1.T1 / T2). No HAL or board.
 *
 * Verifies window boundaries, duty buffering, minimum on/off times, the latched safety kill,
 * the command timeout, the tick hooks, and critical-section balance. The driver together with
 * the real board and safety_monitor is covered by heater_safety_integration_test.c.
 */
#include <stdbool.h>
#include <stdint.h>

#include <unity.h>

#include <heater_output.h>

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

static uint32_t s_lock_depth = 0u;
static uint32_t s_lock_calls = 0u;

static uint32_t s_test_lock(void)
{
    s_lock_calls += 1u;
    return s_lock_depth++;
}

static void s_test_unlock(uint32_t state)
{
    s_lock_depth = state;
}

typedef struct {
    bool running;
    bool fail_start;
    uint32_t starts;
    uint32_t stops;
} s_tick_source_t;

static bool s_tick_start(void *ctx)
{
    s_tick_source_t *src = (s_tick_source_t *)ctx;
    src->starts += 1u;
    src->running = !src->fail_start;
    return src->running;
}

static void s_tick_stop(void *ctx)
{
    s_tick_source_t *src = (s_tick_source_t *)ctx;
    src->stops += 1u;
    src->running = false;
}

/** Default timing on a test sink. The command timeout is off unless a test is about it. */
static ws_heater_output_cfg_t s_test_cfg(s_ssr_sink_t *sink)
{
    ws_heater_output_cfg_t cfg = ws_heater_output_default_cfg();
    cfg.command_timeout_ms = UINT32_MAX;
    cfg.write_ssr = s_ssr_write;
    cfg.write_ssr_ctx = sink;
    return cfg;
}

void setUp(void)
{
    s_lock_depth = 0u;
    s_lock_calls = 0u;
}

void tearDown(void)
{
}

static void test_default_off_and_inhibited_at_init_and_reinit(void)
{
    s_ssr_sink_t sink = { .level = true }; /* start ON to prove init drives it OFF */
    ws_heater_output_t out = { 0 };
    const ws_heater_output_cfg_t cfg = s_test_cfg(&sink);
    TEST_ASSERT_EQUAL_UINT32(2000u, cfg.window_ms);
    TEST_ASSERT_EQUAL_UINT32(20u, cfg.tick_ms);
    TEST_ASSERT_EQUAL_UINT32(200u, cfg.min_off_ms);
    TEST_ASSERT_EQUAL_UINT32(100u, cfg.min_on_ms);
    TEST_ASSERT_EQUAL_UINT32(3000u, ws_heater_output_default_cfg().command_timeout_ms);

    TEST_ASSERT_TRUE(WS_OK(ws_heater_output_init(&out, &cfg)));
    TEST_ASSERT_FALSE(sink.level);

    /* Nothing can turn it on until the safety owner releases it. */
    TEST_ASSERT_EQUAL_INT(WS_HEATER_OUT_INHIBITED, ws_heater_output_set_duty(&out, 1000u).code);
    TEST_ASSERT_EQUAL_INT(WS_HEATER_OUT_INHIBITED, ws_heater_output_enable(&out, true).code);
    ws_heater_output_tick(&out);
    TEST_ASSERT_FALSE(sink.level);

    /* Released but not enabled: still OFF. */
    ws_heater_output_release(&out);
    TEST_ASSERT_TRUE(WS_OK(ws_heater_output_set_duty(&out, 1000u)));
    ws_heater_output_tick(&out);
    TEST_ASSERT_FALSE(sink.level);

    TEST_ASSERT_TRUE(WS_OK(ws_heater_output_enable(&out, true)));
    ws_heater_output_tick(&out);
    TEST_ASSERT_TRUE(sink.level);
    TEST_ASSERT_TRUE(ws_heater_output_is_on(&out));

    /* Re-init of a live output snaps back to OFF and inhibited. */
    TEST_ASSERT_TRUE(WS_OK(ws_heater_output_init(&out, &cfg)));
    TEST_ASSERT_FALSE(sink.level);
    TEST_ASSERT_FALSE(ws_heater_output_is_on(&out));
    TEST_ASSERT_EQUAL_INT(WS_HEATER_OUT_INHIBITED, ws_heater_output_enable(&out, true).code);
}

static void test_window_boundaries_zero_half_and_full_duty(void)
{
    s_ssr_sink_t sink = { 0 };
    s_window_log_t wlog = { 0 };
    ws_heater_output_t out = { 0 };
    ws_heater_output_cfg_t cfg = s_test_cfg(&sink);
    cfg.on_window = s_on_window;
    cfg.on_window_ctx = &wlog;

    TEST_ASSERT_TRUE(WS_OK(ws_heater_output_init(&out, &cfg)));
    ws_heater_output_release(&out);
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
    ws_heater_output_cfg_t cfg = s_test_cfg(&sink);

    TEST_ASSERT_TRUE(WS_OK(ws_heater_output_init(&out, &cfg)));
    ws_heater_output_release(&out);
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
    ws_heater_output_cfg_t cfg = s_test_cfg(&sink);

    TEST_ASSERT_TRUE(WS_OK(ws_heater_output_init(&out, &cfg)));
    ws_heater_output_release(&out);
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

    ws_heater_output_release(&out);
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
        .command_timeout_ms = UINT32_MAX,
        .write_ssr = s_ssr_write,
        .write_ssr_ctx = &sink,
    };

    TEST_ASSERT_TRUE(WS_OK(ws_heater_output_init(&out, &cfg)));
    ws_heater_output_release(&out);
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
    ws_heater_output_release(&out);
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

static void test_zero_then_full_duty_before_next_tick_keeps_min_off(void)
{
    s_ssr_sink_t sink = { 0 };
    ws_heater_output_t out = { 0 };
    const ws_heater_output_cfg_t cfg = s_test_cfg(&sink);
    TEST_ASSERT_TRUE(WS_OK(ws_heater_output_init(&out, &cfg)));
    ws_heater_output_release(&out);
    TEST_ASSERT_TRUE(WS_OK(ws_heater_output_set_duty(&out, 1000u)));
    TEST_ASSERT_TRUE(WS_OK(ws_heater_output_enable(&out, true)));
    ws_heater_output_tick(&out);
    TEST_ASSERT_TRUE(sink.level);

    TEST_ASSERT_TRUE(WS_OK(ws_heater_output_set_duty(&out, 0u)));
    TEST_ASSERT_FALSE(sink.level);
    TEST_ASSERT_TRUE(WS_OK(ws_heater_output_set_duty(&out, 1000u)));
    ws_heater_output_tick(&out);
    TEST_ASSERT_FALSE(sink.level);

    ws_heater_output_state_t st = { 0 };
    TEST_ASSERT_TRUE(WS_OK(ws_heater_output_get_state(&out, &st)));
    TEST_ASSERT_EQUAL_UINT32(180u, st.min_off_remaining_ms);

    /* The rest of this window stays OFF; the new duty starts with the next one. */
    for (uint32_t t = 2u; t < 100u; ++t) {
        ws_heater_output_tick(&out);
        TEST_ASSERT_FALSE(sink.level);
    }
    ws_heater_output_tick(&out);
    TEST_ASSERT_TRUE(sink.level);
}

/* A control task that was interrupted by a safety trip must not be able to undo it. */
static void test_force_off_latches_until_release(void)
{
    s_ssr_sink_t sink = { 0 };
    ws_heater_output_t out = { 0 };
    const ws_heater_output_cfg_t cfg = s_test_cfg(&sink);
    TEST_ASSERT_TRUE(WS_OK(ws_heater_output_init(&out, &cfg)));
    ws_heater_output_release(&out);
    TEST_ASSERT_TRUE(WS_OK(ws_heater_output_set_duty(&out, 1000u)));
    TEST_ASSERT_TRUE(WS_OK(ws_heater_output_enable(&out, true)));
    ws_heater_output_tick(&out);
    TEST_ASSERT_TRUE(sink.level);

    ws_heater_output_force_off(&out);
    TEST_ASSERT_FALSE(sink.level);
    TEST_ASSERT_EQUAL_INT(WS_HEATER_OUT_INHIBITED, ws_heater_output_set_duty(&out, 1000u).code);
    TEST_ASSERT_EQUAL_INT(WS_HEATER_OUT_INHIBITED, ws_heater_output_enable(&out, true).code);
    TEST_ASSERT_TRUE(WS_OK(ws_heater_output_set_duty(&out, 0u))); /* OFF is always accepted */
    for (uint32_t t = 0u; t < 200u; ++t) {
        ws_heater_output_tick(&out);
        TEST_ASSERT_FALSE(sink.level);
    }

    /* Release alone never restarts heating: enable and duty must both be commanded again. */
    ws_heater_output_release(&out);
    ws_heater_output_tick(&out);
    TEST_ASSERT_FALSE(sink.level);
    TEST_ASSERT_TRUE(WS_OK(ws_heater_output_enable(&out, true)));
    for (uint32_t t = 0u; t < 100u; ++t) {
        ws_heater_output_tick(&out);
        TEST_ASSERT_FALSE(sink.level);
    }
    TEST_ASSERT_TRUE(WS_OK(ws_heater_output_set_duty(&out, 1000u)));
    ws_heater_output_tick(&out);
    TEST_ASSERT_TRUE(sink.level);
}

static void test_disable_forgets_the_old_duty(void)
{
    s_ssr_sink_t sink = { 0 };
    ws_heater_output_t out = { 0 };
    const ws_heater_output_cfg_t cfg = s_test_cfg(&sink);
    TEST_ASSERT_TRUE(WS_OK(ws_heater_output_init(&out, &cfg)));
    ws_heater_output_release(&out);
    TEST_ASSERT_TRUE(WS_OK(ws_heater_output_set_duty(&out, 1000u)));
    TEST_ASSERT_TRUE(WS_OK(ws_heater_output_enable(&out, true)));
    ws_heater_output_tick(&out);
    TEST_ASSERT_TRUE(sink.level);

    TEST_ASSERT_TRUE(WS_OK(ws_heater_output_enable(&out, false)));
    TEST_ASSERT_FALSE(sink.level);
    TEST_ASSERT_TRUE(WS_OK(ws_heater_output_enable(&out, true)));
    for (uint32_t t = 0u; t < 150u; ++t) {
        ws_heater_output_tick(&out);
        TEST_ASSERT_FALSE(sink.level);
    }
}

static void test_command_timeout_drops_a_frozen_controller(void)
{
    s_ssr_sink_t sink = { 0 };
    ws_heater_output_t out = { 0 };
    ws_heater_output_cfg_t cfg = s_test_cfg(&sink);
    cfg.command_timeout_ms = 3000u;
    TEST_ASSERT_TRUE(WS_OK(ws_heater_output_init(&out, &cfg)));
    ws_heater_output_release(&out);
    TEST_ASSERT_TRUE(WS_OK(ws_heater_output_enable(&out, true)));

    /* A live 1 Hz controller repeating the same duty is never cut. */
    for (uint32_t s = 0u; s < 10u; ++s) {
        TEST_ASSERT_TRUE(WS_OK(ws_heater_output_set_duty(&out, 1000u)));
        for (uint32_t t = 0u; t < 50u; ++t) {
            ws_heater_output_tick(&out);
            TEST_ASSERT_TRUE(sink.level || s == 0u);
        }
    }

    /* It freezes: 3000 ms after its last command the heater goes OFF and stays OFF. */
    TEST_ASSERT_TRUE(WS_OK(ws_heater_output_set_duty(&out, 1000u)));
    for (uint32_t t = 0u; t < 150u; ++t) {
        ws_heater_output_tick(&out);
        TEST_ASSERT_TRUE(sink.level);
    }
    ws_heater_output_state_t st = { 0 };
    for (uint32_t t = 0u; t < 300u; ++t) {
        ws_heater_output_tick(&out);
        TEST_ASSERT_FALSE(sink.level);
    }
    TEST_ASSERT_TRUE(WS_OK(ws_heater_output_get_state(&out, &st)));
    TEST_ASSERT_TRUE(st.command_expired);
    TEST_ASSERT_FALSE(st.inhibited);

    /* A controller that comes back can heat again without a reset. */
    TEST_ASSERT_TRUE(WS_OK(ws_heater_output_set_duty(&out, 1000u)));
    for (uint32_t t = 0u; t < 100u; ++t) {
        ws_heater_output_tick(&out);
    }
    TEST_ASSERT_TRUE(sink.level);
    TEST_ASSERT_TRUE(WS_OK(ws_heater_output_get_state(&out, &st)));
    TEST_ASSERT_FALSE(st.command_expired);
}

static void test_tick_hooks_and_lock_balance(void)
{
    s_ssr_sink_t sink = { 0 };
    s_tick_source_t src = { 0 };
    ws_heater_output_t out = { 0 };
    ws_heater_output_cfg_t cfg = s_test_cfg(&sink);
    cfg.tick_start = s_tick_start;
    cfg.tick_stop = s_tick_stop;
    cfg.tick_ctx = &src;
    cfg.lock = s_test_lock;
    cfg.unlock = s_test_unlock;

    TEST_ASSERT_TRUE(WS_OK(ws_heater_output_init(&out, &cfg)));
    TEST_ASSERT_TRUE(WS_FAILED(ws_heater_output_enable(&out, true)));
    TEST_ASSERT_EQUAL_UINT32(0u, src.starts); /* inhibited: the tick never starts */
    ws_heater_output_release(&out);

    src.fail_start = true;
    TEST_ASSERT_EQUAL_INT(WS_HEATER_OUT_HW_FAULT, ws_heater_output_enable(&out, true).code);
    src.fail_start = false;
    TEST_ASSERT_TRUE(WS_OK(ws_heater_output_enable(&out, true)));
    TEST_ASSERT_TRUE(WS_OK(ws_heater_output_enable(&out, true))); /* already on: no restart */
    TEST_ASSERT_EQUAL_UINT32(2u, src.starts);
    TEST_ASSERT_TRUE(WS_OK(ws_heater_output_set_duty(&out, 500u)));
    ws_heater_output_tick(&out);
    TEST_ASSERT_TRUE(ws_heater_output_is_on(&out));

    ws_heater_output_force_off(&out);
    TEST_ASSERT_FALSE(src.running);
    TEST_ASSERT_EQUAL_UINT32(1u, src.stops);
    TEST_ASSERT_TRUE(WS_OK(ws_heater_output_enable(&out, false)));
    ws_heater_output_tick(&out);

    TEST_ASSERT_TRUE(s_lock_calls > 0u);
    TEST_ASSERT_EQUAL_UINT32(0u, s_lock_depth);
}

/* Re-init must shut the old instance down through its OLD hooks before adopting new ones. */
static void test_reinit_stops_the_old_tick_and_sink(void)
{
    s_ssr_sink_t old_sink = { 0 };
    s_ssr_sink_t new_sink = { 0 };
    s_tick_source_t old_src = { 0 };
    ws_heater_output_t out = { 0 };
    ws_heater_output_cfg_t cfg = s_test_cfg(&old_sink);
    cfg.tick_start = s_tick_start;
    cfg.tick_stop = s_tick_stop;
    cfg.tick_ctx = &old_src;
    cfg.lock = s_test_lock;
    cfg.unlock = s_test_unlock;
    TEST_ASSERT_TRUE(WS_OK(ws_heater_output_init(&out, &cfg)));
    ws_heater_output_release(&out);
    TEST_ASSERT_TRUE(WS_OK(ws_heater_output_set_duty(&out, 1000u)));
    TEST_ASSERT_TRUE(WS_OK(ws_heater_output_enable(&out, true)));
    ws_heater_output_tick(&out);
    TEST_ASSERT_TRUE(old_sink.level);
    TEST_ASSERT_TRUE(old_src.running);

    const ws_heater_output_cfg_t new_cfg = s_test_cfg(&new_sink);
    TEST_ASSERT_TRUE(WS_OK(ws_heater_output_init(&out, &new_cfg)));
    TEST_ASSERT_FALSE(old_sink.level);
    TEST_ASSERT_FALSE(old_src.running);

    /* The minimum off time is about the relay, so it survives the re-init. */
    ws_heater_output_release(&out);
    TEST_ASSERT_TRUE(WS_OK(ws_heater_output_set_duty(&out, 1000u)));
    TEST_ASSERT_TRUE(WS_OK(ws_heater_output_enable(&out, true)));
    for (uint32_t t = 0u; t < 10u; ++t) {
        ws_heater_output_tick(&out);
        TEST_ASSERT_FALSE(new_sink.level);
    }
    ws_heater_output_tick(&out);
    TEST_ASSERT_TRUE(new_sink.level);
    TEST_ASSERT_FALSE(old_sink.level);
}

/* Switching to a config with a longer minimum off time must not skip it. */
static void test_reinit_applies_a_longer_min_off(void)
{
    s_ssr_sink_t sink = { 0 };
    ws_heater_output_t out = { 0 };
    ws_heater_output_cfg_t cfg = s_test_cfg(&sink);
    cfg.min_off_ms = 0u;
    TEST_ASSERT_TRUE(WS_OK(ws_heater_output_init(&out, &cfg)));
    ws_heater_output_release(&out);
    TEST_ASSERT_TRUE(WS_OK(ws_heater_output_set_duty(&out, 1000u)));
    TEST_ASSERT_TRUE(WS_OK(ws_heater_output_enable(&out, true)));
    ws_heater_output_tick(&out);
    TEST_ASSERT_TRUE(sink.level);

    cfg.min_off_ms = 200u;
    TEST_ASSERT_TRUE(WS_OK(ws_heater_output_init(&out, &cfg)));
    ws_heater_output_state_t st = { 0 };
    TEST_ASSERT_TRUE(WS_OK(ws_heater_output_get_state(&out, &st)));
    TEST_ASSERT_EQUAL_UINT32(200u, st.min_off_remaining_ms);
}

static void test_invalid_configs_and_uninitialized_rejected(void)
{
    ws_heater_output_t out = { 0 };
    ws_heater_output_state_t st = { 0 };
    s_ssr_sink_t sink = { 0 };
    const ws_heater_output_cfg_t cfg = s_test_cfg(&sink);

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

    bad = cfg;
    bad.write_ssr = NULL;
    TEST_ASSERT_EQUAL_INT(WS_HEATER_OUT_BAD_CONFIG, ws_heater_output_init(&out, &bad).code);

    bad = cfg;
    bad.command_timeout_ms = 0u;
    TEST_ASSERT_EQUAL_INT(WS_HEATER_OUT_BAD_CONFIG, ws_heater_output_init(&out, &bad).code);

    /* A tick source means a second context, so it is refused without a lock. */
    bad = cfg;
    bad.tick_start = s_tick_start;
    bad.tick_stop = s_tick_stop;
    TEST_ASSERT_EQUAL_INT(WS_HEATER_OUT_BAD_CONFIG, ws_heater_output_init(&out, &bad).code);
    bad.lock = s_test_lock;
    TEST_ASSERT_EQUAL_INT(WS_HEATER_OUT_BAD_CONFIG, ws_heater_output_init(&out, &bad).code);
    bad.unlock = s_test_unlock;
    bad.tick_stop = NULL;
    TEST_ASSERT_EQUAL_INT(WS_HEATER_OUT_BAD_CONFIG, ws_heater_output_init(&out, &bad).code);

    /* Fault paths may call these before init. */
    ws_heater_output_force_off(NULL);
    ws_heater_output_force_off(&out);
    ws_heater_output_release(&out);

    /* Valid init then out-of-range duty (> 1000). */
    TEST_ASSERT_TRUE(WS_OK(ws_heater_output_init(&out, &cfg)));
    TEST_ASSERT_EQUAL_INT(WS_HEATER_OUT_BAD_CONFIG, ws_heater_output_set_duty(&out, 1001u).code);
}

static void test_window_length_changes_only_while_disabled(void)
{
    s_ssr_sink_t sink = { 0 };
    ws_heater_output_t out = { 0 };
    ws_heater_output_cfg_t cfg = s_test_cfg(&sink);
    cfg.lock = s_test_lock;
    cfg.unlock = s_test_unlock;
    TEST_ASSERT_EQUAL(WS_HEATER_OUT_NOT_INIT, ws_heater_output_set_window(&out, 1000u).code);
    TEST_ASSERT_EQUAL(WS_HEATER_OUT_NOT_INIT, ws_heater_output_set_window(NULL, 1000u).code);
    TEST_ASSERT_TRUE(WS_OK(ws_heater_output_init(&out, &cfg)));

    /* Allowed under a safety kill, and it must not lift it. */
    TEST_ASSERT_TRUE(WS_OK(ws_heater_output_set_window(&out, 1000u)));
    TEST_ASSERT_EQUAL(WS_HEATER_OUT_INHIBITED, ws_heater_output_enable(&out, true).code);

    TEST_ASSERT_EQUAL(WS_HEATER_OUT_BAD_CONFIG, ws_heater_output_set_window(&out, 1010u).code);
    TEST_ASSERT_EQUAL(WS_HEATER_OUT_BAD_CONFIG, ws_heater_output_set_window(&out, 200u).code);
    TEST_ASSERT_EQUAL(WS_HEATER_OUT_BAD_CONFIG, ws_heater_output_set_window(&out, 0u).code);

    ws_heater_output_release(&out);
    TEST_ASSERT_TRUE(WS_OK(ws_heater_output_enable(&out, true)));
    TEST_ASSERT_EQUAL(WS_HEATER_OUT_BUSY, ws_heater_output_set_window(&out, 2000u).code);

    /* 95 % of 1 s is 950 ms, but the new window still keeps its 200 ms minimum OFF time. */
    TEST_ASSERT_TRUE(WS_OK(ws_heater_output_set_duty(&out, 950u)));
    for (uint32_t w = 0u; w < 3u; ++w) {
        uint32_t on_ticks = 0u;
        for (uint32_t t = 0u; t < 50u; ++t) {
            ws_heater_output_tick(&out);
            on_ticks += sink.level ? 1u : 0u;
        }
        TEST_ASSERT_EQUAL_UINT32(40u, on_ticks);
    }
    TEST_ASSERT_EQUAL_UINT32(0u, s_lock_depth);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_default_off_and_inhibited_at_init_and_reinit);
    RUN_TEST(test_window_boundaries_zero_half_and_full_duty);
    RUN_TEST(test_mid_window_buffering_and_immediate_zero_cut);
    RUN_TEST(test_min_off_clamping_and_hold_protection);
    RUN_TEST(test_non_multiple_min_off_and_sliver_suppression_after_hold);
    RUN_TEST(test_zero_then_full_duty_before_next_tick_keeps_min_off);
    RUN_TEST(test_force_off_latches_until_release);
    RUN_TEST(test_disable_forgets_the_old_duty);
    RUN_TEST(test_command_timeout_drops_a_frozen_controller);
    RUN_TEST(test_tick_hooks_and_lock_balance);
    RUN_TEST(test_reinit_stops_the_old_tick_and_sink);
    RUN_TEST(test_reinit_applies_a_longer_min_off);
    RUN_TEST(test_invalid_configs_and_uninitialized_rejected);
    RUN_TEST(test_window_length_changes_only_while_disabled);
    return UNITY_END();
}
