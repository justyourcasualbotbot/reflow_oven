/**
 * @file pid.h
 * @brief PID controller that turns a temperature error into heater duty (P3.S2.T2).
 *
 * Pure logic: no clock, no bus, no heater. Three choices suit a slow oven that can only heat:
 *   - The integral is stored as duty and stops growing while the output is already at its limit
 *     (anti-windup). Otherwise a long ramp at full power would store so much of it that the oven
 *     keeps heating well past the target.
 *   - The derivative acts on the measured temperature, so a jump in the setpoint gives no kick.
 *   - Because the integral is duty and not a sum of errors, Ki can change mid-run without a jump.
 */
#ifndef WS_PID_H
#define WS_PID_H

#include <stdbool.h>
#include <stdint.h>

#include <reflow_events.h>

#ifdef __cplusplus
extern "C" {
#endif

#define WS_PID_OUT_MAX_PERMILLE 1000u

/** @brief Upper bound of each gain. They only keep typing errors and float overflow out. */
#define WS_PID_GAIN_MAX_MILLI 1000000u

/** @brief Zero-initialize, or call ws_pid_reset(), before the first step of a run. */
typedef struct {
    float integral_permille;
    ws_temp_centi_c_t last_temp_centi_c;
    bool has_last;
} ws_pid_t;

/** @brief Kp must be above zero; Ki and Kd may be zero. */
bool ws_pid_gains_valid(const ws_pid_gains_t *gains);

void ws_pid_reset(ws_pid_t *pid);

/**
 * @brief One control update. Returns the duty in permille (0..1000).
 *
 * @p dt_ms is the time since the previous update. Returns 0 (heater off) for a NULL argument,
 * invalid gains, or a @p dt_ms of 0.
 */
uint16_t ws_pid_step(ws_pid_t *pid, const ws_pid_gains_t *gains, ws_temp_centi_c_t setpoint_centi_c,
                     ws_temp_centi_c_t temp_centi_c, uint32_t dt_ms);

#ifdef __cplusplus
}
#endif

#endif /* WS_PID_H */
