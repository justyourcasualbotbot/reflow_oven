/**
 * @file pid.c
 * @brief PID controller that turns a temperature error into heater duty (P3.S2.T2).
 */
#include <stddef.h>

#include <pid.h>

static const float k_out_max = (float)WS_PID_OUT_MAX_PERMILLE;

bool ws_pid_gains_valid(const ws_pid_gains_t *gains)
{
    return gains != NULL && gains->kp_milli != 0u && gains->kp_milli <= WS_PID_GAIN_MAX_MILLI &&
           gains->ki_milli <= WS_PID_GAIN_MAX_MILLI && gains->kd_milli <= WS_PID_GAIN_MAX_MILLI;
}

void ws_pid_reset(ws_pid_t *pid)
{
    if (pid != NULL) {
        *pid = (ws_pid_t){ 0 };
    }
}

static float s_clamp_duty(float duty)
{
    if (duty < 0.0f) {
        return 0.0f;
    }
    return (duty > k_out_max) ? k_out_max : duty;
}

uint16_t ws_pid_step(ws_pid_t *pid, const ws_pid_gains_t *gains, ws_temp_centi_c_t setpoint_centi_c,
                     ws_temp_centi_c_t temp_centi_c, uint32_t dt_ms)
{
    if (pid == NULL || !ws_pid_gains_valid(gains) || dt_ms == 0u) {
        return 0u;
    }
    const float kp = (float)gains->kp_milli / 1000.0f;
    const float ki = (float)gains->ki_milli / 1000.0f;
    const float kd = (float)gains->kd_milli / 1000.0f;
    const float dt_s = (float)dt_ms / 1000.0f;
    /* Through float before subtracting, so extreme inputs cannot overflow an int32. */
    const float error_c = ((float)setpoint_centi_c - (float)temp_centi_c) / 100.0f;
    const float rate_c_per_s =
        pid->has_last ? (((float)temp_centi_c - (float)pid->last_temp_centi_c) / 100.0f) / dt_s
                      : 0.0f;
    pid->last_temp_centi_c = temp_centi_c;
    pid->has_last = true;

    const float rest = (kp * error_c) - (kd * rate_c_per_s);
    const bool full_power = (rest + pid->integral_permille) >= k_out_max;
    if (!full_power || error_c < 0.0f) {
        pid->integral_permille = s_clamp_duty(pid->integral_permille + (ki * error_c * dt_s));
    }
    return (uint16_t)(s_clamp_duty(rest + pid->integral_permille) + 0.5f);
}
