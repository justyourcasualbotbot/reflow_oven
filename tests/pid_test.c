/**
 * @file pid_test.c
 * @brief Unity suite for the PID controller, alone and on a simulated oven (P3.S2.T2).
 */
#include <stdbool.h>
#include <stdint.h>

#include <unity.h>

#include <app_cfg.h>
#include <pid.h>

#include "sim/oven_plant.h"

static ws_pid_t s_pid;

void setUp(void)
{
    ws_pid_reset(&s_pid);
}

void tearDown(void)
{
}

static uint16_t s_step(const ws_pid_gains_t *g, ws_temp_centi_c_t set, ws_temp_centi_c_t temp)
{
    return ws_pid_step(&s_pid, g, set, temp, 1000u);
}

static void test_each_term_alone(void)
{
    const ws_pid_gains_t p = { .kp_milli = 10000u };
    TEST_ASSERT_EQUAL_UINT16(200u, s_step(&p, 12000, 10000)); /* 20 C x 10 permille */
    TEST_ASSERT_EQUAL_UINT16(200u, s_step(&p, 12000, 10000)); /* nothing accumulates */
    TEST_ASSERT_EQUAL_UINT16(0u, s_step(&p, 10000, 12000)); /* an oven cannot cool */

    ws_pid_reset(&s_pid);
    const ws_pid_gains_t pi = { .kp_milli = 1u, .ki_milli = 2000u };
    TEST_ASSERT_EQUAL_UINT16(20u, s_step(&pi, 11000, 10000)); /* 10 C x 2 permille x 1 s */
    TEST_ASSERT_EQUAL_UINT16(40u, s_step(&pi, 11000, 10000));
    TEST_ASSERT_EQUAL_UINT16(50u, ws_pid_step(&s_pid, &pi, 11000, 10000, 500u)); /* half a second */

    ws_pid_reset(&s_pid);
    const ws_pid_gains_t pd = { .kp_milli = 10000u, .kd_milli = 50000u };
    TEST_ASSERT_EQUAL_UINT16(200u, s_step(&pd, 12000, 10000)); /* no rate known yet */
    TEST_ASSERT_EQUAL_UINT16(140u, s_step(&pd, 12000, 10100)); /* 19 C x 10, less 1 C/s x 50 */
}

static void test_a_setpoint_jump_gives_no_derivative_kick(void)
{
    const ws_pid_gains_t pd = { .kp_milli = 1000u, .kd_milli = 500000u };
    TEST_ASSERT_EQUAL_UINT16(0u, s_step(&pd, 10000, 10000));
    TEST_ASSERT_EQUAL_UINT16(50u, s_step(&pd, 15000, 10000)); /* only the P term answers */
}

static void test_the_integral_stops_at_the_limit(void)
{
    const ws_pid_gains_t pi = { .kp_milli = 20000u, .ki_milli = 1000u };
    /* An hour at full power, 100 C below the setpoint. */
    for (uint32_t i = 0u; i < 3600u; ++i) {
        TEST_ASSERT_EQUAL_UINT16(1000u, s_step(&pi, 20000, 10000));
    }
    /* Arrived: the duty falls at once, instead of paying back an hour of stored error. */
    TEST_ASSERT_LESS_THAN_UINT16(20u, s_step(&pi, 20000, 20000));

    /* The same on the cold side: an hour too hot must not delay the next heating. */
    for (uint32_t i = 0u; i < 3600u; ++i) {
        TEST_ASSERT_EQUAL_UINT16(0u, s_step(&pi, 10000, 20000));
    }
    TEST_ASSERT_GREATER_OR_EQUAL_UINT16(100u, s_step(&pi, 20000, 19500));
}

/* Too hot but cooling fast: the D term asks for full power, and the integral must still shrink. */
static void test_the_integral_shrinks_while_too_hot(void)
{
    const ws_pid_gains_t pid = { .kp_milli = 1u, .ki_milli = 100000u, .kd_milli = 200000u };
    (void)s_step(&pid, 22000, 21000); /* 10 C behind: the integral is at its maximum, 1000 */
    TEST_ASSERT_EQUAL_UINT16(1000u, s_step(&pid, 20000, 20050)); /* 0.5 C over: 950 */
    TEST_ASSERT_EQUAL_UINT16(900u, s_step(&pid, 20000, 20050));
}

static void test_new_gains_do_not_jump(void)
{
    ws_pid_gains_t pi = { .kp_milli = 1u, .ki_milli = 1000u };
    for (uint32_t i = 0u; i < 40u; ++i) {
        (void)s_step(&pi, 11000, 10000);
    }
    const uint16_t before = s_step(&pi, 10000, 10000);
    TEST_ASSERT_EQUAL_UINT16(400u, before);
    pi.ki_milli = 5000u;
    TEST_ASSERT_EQUAL_UINT16(before, s_step(&pi, 10000, 10000));
}

static void test_bad_input_means_heater_off(void)
{
    const ws_pid_gains_t ok = { .kp_milli = 10000u };
    TEST_ASSERT_EQUAL_UINT16(0u, ws_pid_step(NULL, &ok, 20000, 10000, 1000u));
    TEST_ASSERT_EQUAL_UINT16(0u, ws_pid_step(&s_pid, NULL, 20000, 10000, 1000u));
    TEST_ASSERT_EQUAL_UINT16(0u, ws_pid_step(&s_pid, &ok, 20000, 10000, 0u));
    ws_pid_reset(NULL);

    ws_pid_gains_t g = { 0 };
    TEST_ASSERT_FALSE(ws_pid_gains_valid(NULL));
    TEST_ASSERT_FALSE(ws_pid_gains_valid(&g)); /* no Kp: it would never react */
    TEST_ASSERT_EQUAL_UINT16(0u, ws_pid_step(&s_pid, &g, 20000, 10000, 1000u));
    g = (ws_pid_gains_t){ WS_PID_GAIN_MAX_MILLI, WS_PID_GAIN_MAX_MILLI, WS_PID_GAIN_MAX_MILLI };
    TEST_ASSERT_TRUE(ws_pid_gains_valid(&g));
    /* The largest gains and temperatures still give a sane duty. */
    TEST_ASSERT_EQUAL_UINT16(1000u, ws_pid_step(&s_pid, &g, INT32_MAX, INT32_MIN, UINT32_MAX));
    TEST_ASSERT_EQUAL_UINT16(0u, ws_pid_step(&s_pid, &g, INT32_MIN, INT32_MAX, 1u));
    ws_pid_gains_t bad = ok;
    bad.kp_milli = WS_PID_GAIN_MAX_MILLI + 1u;
    TEST_ASSERT_FALSE(ws_pid_gains_valid(&bad));
    bad = ok;
    bad.ki_milli = WS_PID_GAIN_MAX_MILLI + 1u;
    TEST_ASSERT_FALSE(ws_pid_gains_valid(&bad));
    bad = ok;
    bad.kd_milli = WS_PID_GAIN_MAX_MILLI + 1u;
    TEST_ASSERT_FALSE(ws_pid_gains_valid(&bad));
}

/** Step the setpoint to 150 C on a cold oven, and check overshoot and where it settles. */
static void s_check_oven(oven_plant_t oven)
{
    const ws_pid_gains_t gains = {
        .kp_milli = WS_CFG_PID_KP_MILLI,
        .ki_milli = WS_CFG_PID_KI_MILLI,
        .kd_milli = WS_CFG_PID_KD_MILLI,
    };
    ws_pid_reset(&s_pid);
    float peak = 0.0f;
    for (uint32_t s = 0u; s < 900u; ++s) {
        const uint16_t duty = s_step(&gains, 15000, oven_plant_reading_centi_c(&oven));
        for (uint32_t i = 0u; i < 10u; ++i) {
            oven_plant_step(&oven, (float)duty / 1000.0f, 0.1f);
        }
        peak = (oven.chamber_c > peak) ? oven.chamber_c : peak;
        if (s >= 600u) {
            TEST_ASSERT_FLOAT_WITHIN(3.0f, 150.0f, oven.chamber_c);
        }
    }
    TEST_ASSERT_LESS_THAN_FLOAT(155.0f, peak);
}

static void test_the_default_gains_settle_on_three_different_ovens(void)
{
    oven_plant_t oven = oven_plant_typical();
    s_check_oven(oven);

    oven = oven_plant_typical(); /* small and strong */
    oven.power_w = 1500.0f;
    oven.chamber_j_per_k = 500.0f;
    oven.element_j_per_k = 150.0f;
    s_check_oven(oven);

    oven = oven_plant_typical(); /* heavy and weak */
    oven.power_w = 1000.0f;
    oven.chamber_j_per_k = 700.0f;
    oven.element_j_per_k = 300.0f;
    oven.loss_w_per_k = 2.5f;
    s_check_oven(oven);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_each_term_alone);
    RUN_TEST(test_a_setpoint_jump_gives_no_derivative_kick);
    RUN_TEST(test_the_integral_stops_at_the_limit);
    RUN_TEST(test_the_integral_shrinks_while_too_hot);
    RUN_TEST(test_new_gains_do_not_jump);
    RUN_TEST(test_bad_input_means_heater_off);
    RUN_TEST(test_the_default_gains_settle_on_three_different_ovens);
    return UNITY_END();
}
