/**
 * @file profile_engine_test.c
 * @brief Unity suite for the reflow profile rules and segment state machine (P3.S2.T1).
 */
#include <stdbool.h>
#include <stdint.h>

#include <unity.h>

#include <app_cfg.h>
#include <profile_engine.h>

#define STEP_MS 100u

static const ws_profile_limits_t k_limits = {
    .max_target_centi_c = WS_CFG_PROFILE_MAX_TARGET_CENTI_C,
    .min_ramp_centi_c_per_s = WS_CFG_PROFILE_MIN_RAMP_CENTI_C_PER_S,
    .max_ramp_centi_c_per_s = WS_CFG_PROFILE_MAX_RAMP_CENTI_C_PER_S,
    .max_hold_s = WS_CFG_PROFILE_MAX_HOLD_S,
    .arrive_tol_centi_c = WS_CFG_PROFILE_ARRIVE_TOL_CENTI_C,
    .arrive_timeout_ms = WS_CFG_PROFILE_ARRIVE_TIMEOUT_MS,
    .cool_done_centi_c = WS_CFG_PROFILE_COOL_DONE_CENTI_C,
    .cool_timeout_ms = WS_CFG_PROFILE_COOL_TIMEOUT_MS,
};

/* 25 -> 100 C at 1 C/s (75 s), hold 20 s; 100 -> 120 C at 0.5 C/s (40 s), no hold. */
static const ws_profile_t k_two_step = {
    .id = WS_PROFILE_ID_RAM,
    .segment_count = 2u,
    .name = "two step",
    .segments = {
        { .target_centi_c = 10000,
          .ramp_centi_c_per_s = 100u,
          .hold_s = 20u,
          .phase = WS_PHASE_PREHEAT },
        { .target_centi_c = 12000, .ramp_centi_c_per_s = 50u, .phase = WS_PHASE_REFLOW },
    },
};

static ws_profile_engine_t s_eng;

void setUp(void)
{
    s_eng = (ws_profile_engine_t){ 0 };
}

void tearDown(void)
{
}

static void s_start(const ws_profile_t *profile, ws_temp_centi_c_t temp, ws_time_ms_t now)
{
    TEST_ASSERT_TRUE(WS_OK(ws_profile_engine_start(&s_eng, &k_limits, profile, temp, now)));
}

static ws_profile_step_t s_step(ws_temp_centi_c_t temp, ws_time_ms_t now)
{
    return ws_profile_engine_step(&s_eng, temp, now);
}

static void test_segments_ramp_hold_and_advance(void)
{
    s_start(&k_two_step, 2500, 1000u);
    TEST_ASSERT_EQUAL(WS_PHASE_PREHEAT, ws_profile_engine_phase(&s_eng));
    TEST_ASSERT_EQUAL_INT32(2500, s_eng.setpoint_centi_c);

    /* Halfway up the first ramp. */
    TEST_ASSERT_EQUAL(WS_PROFILE_STEP_NONE, s_step(6000, 1000u + 37500u));
    TEST_ASSERT_EQUAL_INT32(6250, s_eng.setpoint_centi_c);

    /* The hold starts at the end of the ramp, not when the oven gets there early. */
    TEST_ASSERT_EQUAL(WS_PROFILE_STEP_NONE, s_step(10000, 1000u + 74900u));
    TEST_ASSERT_FALSE(s_eng.holding);
    TEST_ASSERT_EQUAL(WS_PROFILE_STEP_NONE, s_step(10000, 76000u));
    TEST_ASSERT_TRUE(s_eng.holding);
    TEST_ASSERT_EQUAL_INT32(10000, s_eng.setpoint_centi_c);
    TEST_ASSERT_EQUAL(WS_PROFILE_STEP_NONE, s_step(10000, 76000u + 19999u));
    TEST_ASSERT_EQUAL(WS_PROFILE_STEP_SEGMENT_CHANGED, s_step(9800, 96000u));

    /* The second ramp continues from the first target when the oven reads a little less. */
    TEST_ASSERT_EQUAL_UINT8(1u, s_eng.segment_index);
    TEST_ASSERT_EQUAL(WS_PHASE_REFLOW, ws_profile_engine_phase(&s_eng));
    TEST_ASSERT_EQUAL_INT32(10000, s_eng.setpoint_centi_c);
    TEST_ASSERT_EQUAL(WS_PROFILE_STEP_NONE, s_step(9700, 96000u + 20000u));
    TEST_ASSERT_EQUAL_INT32(11000, s_eng.setpoint_centi_c);

    /* No hold: arriving moves straight on to cooling. */
    TEST_ASSERT_TRUE(ws_profile_engine_wants_heat(&s_eng));
    TEST_ASSERT_EQUAL(WS_PROFILE_STEP_SEGMENT_CHANGED, s_step(12000, 96000u + 40000u));
    TEST_ASSERT_EQUAL(WS_PHASE_COOL, ws_profile_engine_phase(&s_eng));
    TEST_ASSERT_FALSE(ws_profile_engine_wants_heat(&s_eng));
}

static void test_cool_phase_ends_the_run(void)
{
    s_start(&k_two_step, 2500, 0u);
    (void)s_step(10000, 75000u);
    (void)s_step(10000, 95000u);
    TEST_ASSERT_EQUAL(WS_PROFILE_STEP_SEGMENT_CHANGED, s_step(12100, 135000u));

    TEST_ASSERT_EQUAL_INT32(5000, ws_profile_engine_target(&s_eng));
    TEST_ASSERT_EQUAL(WS_PROFILE_STEP_NONE, s_step(12300, 136000u)); /* overshoot */
    TEST_ASSERT_EQUAL(WS_PROFILE_STEP_NONE, s_step(5001, 700000u));
    TEST_ASSERT_TRUE(s_eng.active);
    TEST_ASSERT_EQUAL(WS_PROFILE_STEP_COMPLETED, s_step(5000, 700100u));
    TEST_ASSERT_FALSE(s_eng.active);
    TEST_ASSERT_FALSE(ws_profile_engine_wants_heat(&s_eng));
    TEST_ASSERT_EQUAL(WS_PHASE_NONE, ws_profile_engine_phase(&s_eng));
    TEST_ASSERT_EQUAL_INT32(12300, s_eng.peak_centi_c);
    TEST_ASSERT_EQUAL(WS_PROFILE_STEP_NONE, s_step(5000, 700200u)); /* reported once */
}

static void test_cooling_that_takes_too_long_ends_the_run(void)
{
    s_start(&k_two_step, 2500, 0u);
    (void)s_step(10000, 75000u);
    (void)s_step(10000, 95000u);
    (void)s_step(12000, 135000u);
    TEST_ASSERT_EQUAL(WS_PROFILE_STEP_NONE, s_step(6000, 135000u + 3599999u));
    TEST_ASSERT_EQUAL(WS_PROFILE_STEP_COOL_TIMEOUT, s_step(6000, 135000u + 3600000u));
    TEST_ASSERT_FALSE(s_eng.active);
}

static void test_a_lagging_oven_is_waited_for(void)
{
    s_start(&k_two_step, 2500, 0u);
    TEST_ASSERT_EQUAL(WS_PROFILE_STEP_NONE, s_step(9499, 75000u));
    TEST_ASSERT_FALSE(s_eng.holding);
    TEST_ASSERT_EQUAL_INT32(10000, s_eng.setpoint_centi_c);
    TEST_ASSERT_EQUAL(WS_PROFILE_STEP_NONE, s_step(9499, 75000u + 119999u));
    TEST_ASSERT_TRUE(s_eng.active);

    /* Within 5 C counts as arrived, and the full hold follows from here. */
    TEST_ASSERT_EQUAL(WS_PROFILE_STEP_NONE, s_step(9500, 195000u));
    TEST_ASSERT_TRUE(s_eng.holding);
    TEST_ASSERT_EQUAL(WS_PROFILE_STEP_NONE, s_step(9900, 195000u + 19999u));
    TEST_ASSERT_EQUAL(WS_PROFILE_STEP_SEGMENT_CHANGED, s_step(9900, 215000u));
}

static void test_an_oven_that_never_arrives_ends_the_run(void)
{
    s_start(&k_two_step, 2500, 0u);
    TEST_ASSERT_EQUAL(WS_PROFILE_STEP_NONE, s_step(9000, 75000u + 119999u));
    TEST_ASSERT_EQUAL(WS_PROFILE_STEP_TOO_SLOW, s_step(9000, 75000u + 120000u));
    TEST_ASSERT_FALSE(s_eng.active);
    TEST_ASSERT_FALSE(ws_profile_engine_wants_heat(&s_eng));
}

/* Restarting in a warm oven: nothing to ramp, and the setpoint never starts above the target. */
static void test_starting_hotter_than_the_first_target(void)
{
    s_start(&k_two_step, 11000, 0u);
    TEST_ASSERT_EQUAL_INT32(10000, s_eng.setpoint_centi_c);
    TEST_ASSERT_EQUAL(WS_PROFILE_STEP_NONE, s_step(11000, STEP_MS));
    TEST_ASSERT_TRUE(s_eng.holding);
    TEST_ASSERT_EQUAL(WS_PROFILE_STEP_SEGMENT_CHANGED, s_step(10800, STEP_MS + 20000u));
}

static void test_the_millisecond_clock_may_wrap_during_a_run(void)
{
    const ws_time_ms_t start = UINT32_MAX - 30000u;
    s_start(&k_two_step, 2500, start);
    (void)s_step(6000, start + 37500u);
    TEST_ASSERT_EQUAL_INT32(6250, s_eng.setpoint_centi_c);
    (void)s_step(10000, start + 75000u);
    TEST_ASSERT_TRUE(s_eng.holding);
    TEST_ASSERT_EQUAL(WS_PROFILE_STEP_SEGMENT_CHANGED, s_step(10000, start + 95000u));
}

static void test_start_and_abort_rules(void)
{
    TEST_ASSERT_EQUAL(WS_PROFILE_STEP_NONE, s_step(2500, 0u));
    ws_profile_engine_abort(&s_eng);
    ws_profile_engine_abort(NULL);

    ws_profile_t bad = k_two_step;
    bad.segments[1].target_centi_c = 25001;
    TEST_ASSERT_EQUAL(WS_OVEN_CONTROL_PROFILE_INVALID,
                      ws_profile_engine_start(&s_eng, &k_limits, &bad, 2500, 0u).code);
    TEST_ASSERT_FALSE(s_eng.active);

    s_start(&k_two_step, 2500, 0u);
    (void)s_step(5000, 25000u);
    TEST_ASSERT_EQUAL(WS_OVEN_CONTROL_RUN_STATE_CONFLICT,
                      ws_profile_engine_start(&s_eng, &k_limits, &k_two_step, 2500, 30000u).code);
    TEST_ASSERT_EQUAL_UINT32(0u, s_eng.run_start_ms); /* the refused start changed nothing */
    ws_profile_engine_abort(&s_eng);
    TEST_ASSERT_FALSE(ws_profile_engine_wants_heat(&s_eng));
    s_start(&k_two_step, 5000, 40000u);
    TEST_ASSERT_EQUAL_UINT8(0u, s_eng.segment_index);
}

static void s_fill_name(ws_profile_t *p, size_t len)
{
    for (size_t i = 0u; i < WS_PROFILE_NAME_SIZE; ++i) {
        p->name[i] = (i < len) ? 'x' : '\0';
    }
}

/** Apply one change to a valid profile and report whether it is still accepted. */
#define ACCEPTS(change)                                                                            \
    do {                                                                                           \
        ws_profile_t p = k_two_step;                                                               \
        change;                                                                                    \
        TEST_ASSERT_TRUE_MESSAGE(ws_profile_is_valid(&p, &k_limits), #change);                     \
    } while (0)
#define REJECTS(change)                                                                            \
    do {                                                                                           \
        ws_profile_t p = k_two_step;                                                               \
        change;                                                                                    \
        TEST_ASSERT_FALSE_MESSAGE(ws_profile_is_valid(&p, &k_limits), #change);                    \
    } while (0)

static void test_profile_validation_at_every_edge(void)
{
    ACCEPTS((void)p);
    ACCEPTS(p.segments[1].target_centi_c = 25000);
    REJECTS(p.segments[1].target_centi_c = 25001);
    ACCEPTS(p.segments[1].target_centi_c = 10000);
    REJECTS(p.segments[1].target_centi_c = 9999); /* targets may not fall */
    ACCEPTS(p.segments[0].target_centi_c = 5001);
    REJECTS(p.segments[0].target_centi_c = 5000); /* would complete without cooling */
    REJECTS(p.segments[0].target_centi_c = INT32_MIN);
    ACCEPTS(p.segments[0].ramp_centi_c_per_s = 300u);
    REJECTS(p.segments[0].ramp_centi_c_per_s = 301u);
    ACCEPTS(p.segments[0].ramp_centi_c_per_s = 10u);
    REJECTS(p.segments[0].ramp_centi_c_per_s = 9u);
    REJECTS(p.segments[0].ramp_centi_c_per_s = 0u);
    ACCEPTS(p.segments[0].hold_s = 600u);
    REJECTS(p.segments[0].hold_s = 601u);
    REJECTS(p.segments[0].phase = WS_PHASE_NONE);
    REJECTS(p.segments[0].phase = WS_PHASE_COOL);
    REJECTS(p.segments[1].phase = 200u);
    REJECTS(p.segment_count = 0u);
    REJECTS(p.segment_count = WS_PROFILE_MAX_SEGMENTS + 1u);
    REJECTS(p.segment_count = 3u); /* the third segment is empty */
    REJECTS(p.name[0] = '\0');
    REJECTS(p.name[2] = '\n');
    REJECTS(s_fill_name(&p, WS_PROFILE_NAME_SIZE)); /* no terminator */
    ACCEPTS(s_fill_name(&p, WS_PROFILE_NAME_SIZE - 1u));
    TEST_ASSERT_FALSE(ws_profile_is_valid(NULL, &k_limits));

    ws_profile_t full = k_two_step;
    full.segment_count = WS_PROFILE_MAX_SEGMENTS;
    for (uint8_t i = 2u; i < WS_PROFILE_MAX_SEGMENTS; ++i) {
        full.segments[i] = full.segments[1];
    }
    TEST_ASSERT_TRUE(ws_profile_is_valid(&full, &k_limits));
    full.segments[WS_PROFILE_MAX_SEGMENTS - 1u].ramp_centi_c_per_s = 0u;
    TEST_ASSERT_FALSE(ws_profile_is_valid(&full, &k_limits));
}

static void test_limits_validation(void)
{
    TEST_ASSERT_TRUE(ws_profile_limits_valid(&k_limits));
    TEST_ASSERT_FALSE(ws_profile_limits_valid(NULL));
    const ws_profile_limits_t zero = { 0 };
    TEST_ASSERT_FALSE(ws_profile_limits_valid(&zero));
    ws_profile_limits_t bad = k_limits;
    bad.min_ramp_centi_c_per_s = 0u;
    TEST_ASSERT_FALSE(ws_profile_limits_valid(&bad));
    bad = k_limits;
    bad.max_target_centi_c = bad.cool_done_centi_c;
    TEST_ASSERT_FALSE(ws_profile_limits_valid(&bad));
    bad = k_limits;
    bad.arrive_timeout_ms = 0u;
    TEST_ASSERT_FALSE(ws_profile_limits_valid(&bad));
    bad = k_limits;
    bad.cool_timeout_ms = 0u;
    TEST_ASSERT_FALSE(ws_profile_limits_valid(&bad));
}

static void s_check_builtin(uint8_t id, const char *name, ws_temp_centi_c_t peak)
{
    const ws_profile_t *p = ws_profile_builtin(id);
    TEST_ASSERT_NOT_NULL(p);
    TEST_ASSERT_EQUAL_UINT8(id, p->id);
    TEST_ASSERT_EQUAL_STRING(name, p->name);
    TEST_ASSERT_TRUE(ws_profile_is_valid(p, &k_limits));
    TEST_ASSERT_EQUAL_UINT8(3u, p->segment_count);
    TEST_ASSERT_EQUAL(WS_PHASE_PREHEAT, p->segments[0].phase);
    TEST_ASSERT_EQUAL(WS_PHASE_SOAK, p->segments[1].phase);
    TEST_ASSERT_EQUAL(WS_PHASE_REFLOW, p->segments[2].phase);
    TEST_ASSERT_EQUAL_INT32(peak, p->segments[2].target_centi_c);
}

static void test_builtin_profiles(void)
{
    s_check_builtin(WS_PROFILE_ID_SAC305, "SAC305", 24000);
    s_check_builtin(WS_PROFILE_ID_SN63PB37, "Sn63Pb37", 21000);
    TEST_ASSERT_NULL(ws_profile_builtin(WS_PROFILE_ID_NONE));
    TEST_ASSERT_NULL(ws_profile_builtin(WS_PROFILE_ID_RAM));
    TEST_ASSERT_NULL(ws_profile_builtin(99u));

    TEST_ASSERT_TRUE(ws_profile_builtins_valid(&k_limits));
    ws_profile_limits_t tight = k_limits;
    tight.max_target_centi_c = 23999; /* rules out SAC305 only */
    TEST_ASSERT_FALSE(ws_profile_builtins_valid(&tight));
    tight = k_limits;
    tight.min_ramp_centi_c_per_s = 26u; /* rules out Sn63Pb37 only */
    TEST_ASSERT_FALSE(ws_profile_builtins_valid(&tight));
}

static ws_oven_control_err_t s_override(ws_temp_centi_c_t target, ws_temp_centi_c_t temp,
                                        ws_time_ms_t now)
{
    return ws_profile_engine_override(&s_eng, target, temp, now).code;
}

static void test_an_override_lasts_for_one_segment(void)
{
    s_start(&k_two_step, 2500, 0u);
    (void)s_step(9900, 75000u); /* arrived: holding at 100 C */
    TEST_ASSERT_TRUE(s_eng.holding);

    /* 110 C from the measured 99 C at 1 C/s: 11 s, then the 15 s that are left of the hold. */
    TEST_ASSERT_EQUAL(WS_OVEN_CONTROL_OK, s_override(11000, 9900, 80000u));
    TEST_ASSERT_TRUE(s_eng.overridden);
    TEST_ASSERT_EQUAL_INT32(11000, ws_profile_engine_target(&s_eng));
    TEST_ASSERT_EQUAL_INT32(9900, s_eng.setpoint_centi_c);
    (void)s_step(10000, 85000u);
    TEST_ASSERT_EQUAL_INT32(10400, s_eng.setpoint_centi_c);
    (void)s_step(11000, 91000u);
    TEST_ASSERT_EQUAL(WS_PROFILE_STEP_NONE, s_step(11000, 91000u + 14999u));
    TEST_ASSERT_EQUAL(WS_PROFILE_STEP_SEGMENT_CHANGED, s_step(11000, 106000u));

    /* The next segment uses its own target, and the caller's profile never changed. */
    TEST_ASSERT_FALSE(s_eng.overridden);
    TEST_ASSERT_EQUAL_INT32(12000, ws_profile_engine_target(&s_eng));
    TEST_ASSERT_EQUAL_INT32(10000, k_two_step.segments[0].target_centi_c);
}

static void test_clearing_an_override_restores_the_profile(void)
{
    s_start(&k_two_step, 2500, 0u);
    TEST_ASSERT_EQUAL(WS_OVEN_CONTROL_RUN_STATE_CONFLICT,
                      ws_profile_engine_clear_override(&s_eng, 2500, 0u).code);
    TEST_ASSERT_EQUAL(WS_OVEN_CONTROL_OK, s_override(11000, 2500, 0u));
    TEST_ASSERT_EQUAL(WS_OVEN_CONTROL_OK, s_override(9000, 2500, 0u)); /* twice in a row */
    TEST_ASSERT_TRUE(WS_OK(ws_profile_engine_clear_override(&s_eng, 5000, 25000u)));
    TEST_ASSERT_FALSE(s_eng.overridden);
    TEST_ASSERT_EQUAL_INT32(10000, ws_profile_engine_target(&s_eng));
    (void)s_step(6000, 35000u);
    TEST_ASSERT_EQUAL_INT32(6000, s_eng.setpoint_centi_c);
}

/** Override once per second, alternating, on an oven stuck at @p temp. Returns the end time. */
static uint32_t s_override_until_it_ends(ws_temp_centi_c_t a, ws_temp_centi_c_t b,
                                         ws_temp_centi_c_t temp, ws_profile_step_t expected)
{
    s_start(&k_two_step, 2500, 0u);
    for (uint32_t t = 1000u; t < 3600000u; t += 1000u) {
        const ws_profile_step_t step = s_step(temp, t);
        if (step != WS_PROFILE_STEP_NONE) {
            TEST_ASSERT_EQUAL(expected, step);
            return t;
        }
        TEST_ASSERT_EQUAL(WS_OVEN_CONTROL_OK, s_override(((t / 1000u) % 2u) ? a : b, temp, t));
    }
    TEST_FAIL_MESSAGE("overrides kept the segment alive for an hour");
    return 0u;
}

static void test_overrides_cannot_extend_a_segment_forever(void)
{
    /* Cold oven: 225 s for a ramp to 250 C, 120 s of lateness, and the 20 s hold. */
    TEST_ASSERT_EQUAL_UINT32(
        365000u, s_override_until_it_ends(15000, 15000, 3000, WS_PROFILE_STEP_TOO_SLOW));
    TEST_ASSERT_EQUAL_UINT32(
        365000u, s_override_until_it_ends(25000, 10000, 3000, WS_PROFILE_STEP_TOO_SLOW));

    /* Oven at the target: the hold cannot be stretched any further either. */
    TEST_ASSERT_EQUAL_UINT32(
        365000u, s_override_until_it_ends(10000, 10050, 10000, WS_PROFILE_STEP_SEGMENT_CHANGED));
}

/* The segment limit also counts when the newest override is only a few seconds late. */
static void test_the_segment_limit_beats_a_fresh_override(void)
{
    s_start(&k_two_step, 2500, 0u);
    TEST_ASSERT_EQUAL(WS_OVEN_CONTROL_OK, s_override(25000, 5000, 1000u));
    TEST_ASSERT_EQUAL(WS_OVEN_CONTROL_OK, s_override(5600, 5000, 350000u)); /* a 6 s ramp */
    TEST_ASSERT_EQUAL(WS_PROFILE_STEP_NONE, s_step(5000, 364900u));
    TEST_ASSERT_EQUAL(WS_PROFILE_STEP_TOO_SLOW, s_step(5000, 365000u));
}

/* Hold time from before an override belongs to its own segment only. */
static void test_the_next_segment_holds_in_full(void)
{
    ws_profile_t p = k_two_step;
    p.segments[1].hold_s = 20u;
    s_start(&p, 10000, 0u);
    (void)s_step(10000, 0u);
    TEST_ASSERT_EQUAL(WS_OVEN_CONTROL_OK, s_override(10000, 10000, 15000u));
    (void)s_step(10000, 15000u);
    TEST_ASSERT_EQUAL(WS_PROFILE_STEP_SEGMENT_CHANGED, s_step(10000, 20000u));
    (void)s_step(12000, 60000u);
    TEST_ASSERT_EQUAL(WS_PROFILE_STEP_NONE, s_step(12000, 79999u));
    TEST_ASSERT_EQUAL(WS_PROFILE_STEP_SEGMENT_CHANGED, s_step(12000, 80000u));
}

/* Clearing in a loop is no way around it either. */
static void test_clearing_does_not_reset_the_time_limit(void)
{
    s_start(&k_two_step, 2500, 0u);
    for (uint32_t t = 1000u; t < 365000u; t += 1000u) {
        TEST_ASSERT_EQUAL(WS_PROFILE_STEP_NONE, s_step(3000, t));
        TEST_ASSERT_EQUAL(WS_OVEN_CONTROL_OK, s_override(15000, 3000, t));
        TEST_ASSERT_TRUE(WS_OK(ws_profile_engine_clear_override(&s_eng, 3000, t)));
    }
    TEST_ASSERT_EQUAL(WS_PROFILE_STEP_TOO_SLOW, s_step(3000, 365000u));
}

/* A ramp from below the oven would just switch the heat off until the setpoint catches up. */
static void test_a_segment_never_ramps_from_below_the_oven(void)
{
    s_start(&k_two_step, 2500, 0u);
    (void)s_step(9400, 70000u);
    TEST_ASSERT_EQUAL(WS_OVEN_CONTROL_OK, s_override(8000, 9400, 70000u));
    (void)s_step(9400, 70100u);
    TEST_ASSERT_EQUAL(WS_PROFILE_STEP_SEGMENT_CHANGED, s_step(9400, 90100u));
    TEST_ASSERT_EQUAL_INT32(9400, s_eng.setpoint_centi_c); /* not 80 C */
    (void)s_step(9400, 90100u + 20000u);
    TEST_ASSERT_EQUAL_INT32(10400, s_eng.setpoint_centi_c);
}

static void test_an_override_stays_inside_the_limits(void)
{
    TEST_ASSERT_EQUAL(WS_OVEN_CONTROL_RUN_STATE_CONFLICT, s_override(10000, 2500, 0u));
    TEST_ASSERT_EQUAL(WS_OVEN_CONTROL_RUN_STATE_CONFLICT,
                      ws_profile_engine_override(NULL, 10000, 2500, 0u).code);
    s_start(&k_two_step, 2500, 0u);
    TEST_ASSERT_EQUAL(WS_OVEN_CONTROL_VALUE_OUT_OF_RANGE, s_override(25001, 2500, 0u));
    TEST_ASSERT_EQUAL(WS_OVEN_CONTROL_VALUE_OUT_OF_RANGE, s_override(5000, 2500, 0u));
    TEST_ASSERT_EQUAL_INT32(10000, ws_profile_engine_target(&s_eng)); /* refused: no change */
    TEST_ASSERT_FALSE(s_eng.overridden);
    TEST_ASSERT_EQUAL(WS_OVEN_CONTROL_OK, s_override(25000, 2500, 0u));
    TEST_ASSERT_EQUAL(WS_OVEN_CONTROL_OK, s_override(5001, 2500, 0u));

    /* An oven that cannot follow an override still ends the run. */
    TEST_ASSERT_EQUAL(WS_OVEN_CONTROL_OK, s_override(10000, 2500, 1000u));
    TEST_ASSERT_EQUAL(WS_PROFILE_STEP_NONE, s_step(2500, 1000u + 75000u + 119999u));
    TEST_ASSERT_EQUAL(WS_PROFILE_STEP_TOO_SLOW, s_step(2500, 1000u + 75000u + 120000u));

    /* No heating while cooling, whatever is asked for. */
    s_start(&k_two_step, 2500, 0u);
    (void)s_step(10000, 75000u);
    (void)s_step(10000, 95000u);
    (void)s_step(12000, 135000u);
    TEST_ASSERT_EQUAL(WS_PHASE_COOL, ws_profile_engine_phase(&s_eng));
    TEST_ASSERT_EQUAL(WS_OVEN_CONTROL_RUN_STATE_CONFLICT, s_override(15000, 12000, 136000u));
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_segments_ramp_hold_and_advance);
    RUN_TEST(test_cool_phase_ends_the_run);
    RUN_TEST(test_cooling_that_takes_too_long_ends_the_run);
    RUN_TEST(test_a_lagging_oven_is_waited_for);
    RUN_TEST(test_an_oven_that_never_arrives_ends_the_run);
    RUN_TEST(test_starting_hotter_than_the_first_target);
    RUN_TEST(test_the_millisecond_clock_may_wrap_during_a_run);
    RUN_TEST(test_start_and_abort_rules);
    RUN_TEST(test_profile_validation_at_every_edge);
    RUN_TEST(test_limits_validation);
    RUN_TEST(test_builtin_profiles);
    RUN_TEST(test_an_override_lasts_for_one_segment);
    RUN_TEST(test_clearing_an_override_restores_the_profile);
    RUN_TEST(test_overrides_cannot_extend_a_segment_forever);
    RUN_TEST(test_the_segment_limit_beats_a_fresh_override);
    RUN_TEST(test_the_next_segment_holds_in_full);
    RUN_TEST(test_clearing_does_not_reset_the_time_limit);
    RUN_TEST(test_a_segment_never_ramps_from_below_the_oven);
    RUN_TEST(test_an_override_stays_inside_the_limits);
    return UNITY_END();
}
