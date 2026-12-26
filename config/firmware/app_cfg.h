/**
 * @file app_cfg.h
 * @brief Tier-1 compile-time application configuration (embedded_system_spec.md §8).
 */
#ifndef WS_APP_CFG_H
#define WS_APP_CFG_H

#define WS_CFG_CONSOLE_ENABLE 1
#define WS_CFG_CONSOLE_TIMEOUT_MS 100u
#define WS_CFG_SPI_TIMEOUT_MS 10u
#define WS_CFG_MAX31855_MAX_HZ 5000000u
#define WS_CFG_MAX31855_POWER_UP_MS 200u /* datasheet tCONV_PU: earlier readings may be wrong */

/* Phase 2 sensing & safety defaults (overridable via Tier-2 settings in later phases). */
#define WS_CFG_TEMP_SAMPLE_PERIOD_MS 100u
#define WS_CFG_TEMP_FILTER_WINDOW 4u
#define WS_CFG_TEMP_MAX_STEP_CENTI_C 5000 /* 50.00 C / 100 ms noise spike ceiling */
#define WS_CFG_SAFETY_MAX_TEMP_CENTI_C 28000 /* 280.00 C overtemp trip */
#define WS_CFG_SAFETY_RUNAWAY_CENTI_C_PER_MIN 24000 /* 240.00 C/min (4.0 C/s) runaway trip */
#define WS_CFG_SAFETY_RUNAWAY_WINDOW_MS 1000u
#define WS_CFG_SAFETY_STALE_TIMEOUT_MS 1000u
#define WS_CFG_SAFETY_OUTPUT_TIMEOUT_MS 5000u

/* Plausibility checks (F15 no temperature rise, F16 heating while commanded OFF).
 * PROVISIONAL: tune on the dummy load (P3.S4.T1) and again in the real oven (P5.S4.T2). */
#define WS_CFG_SAFETY_NO_RISE_WINDOW_MS 60000u
#define WS_CFG_SAFETY_NO_RISE_MIN_CENTI_C 300 /* 3.00 C expected per minute at high duty */
#define WS_CFG_SAFETY_NO_RISE_DUTY_PERCENT 80u
#define WS_CFG_SAFETY_IDLE_RISE_GRACE_MS 60000u /* residual element heat after switching OFF */
#define WS_CFG_SAFETY_IDLE_RISE_WINDOW_MS 120000u /* sliding: catches 0.25 C/s and faster */
#define WS_CFG_SAFETY_IDLE_RISE_MAX_CENTI_C 3000 /* 30.00 C: above a warm-hand pinch test */

/* Hardware watchdog, nominal. The LSI clock makes the real value about 680..1890 ms, and one
 * loop turn must stay below the short end (100 ms delay + 100 ms console + 10 ms SPI). */
#define WS_CFG_WATCHDOG_TIMEOUT_MS 1000u

/* Phase 3 heater output defaults (50 Hz NZ mains -> 20 ms full cycle, 2 s control window). */
#define WS_CFG_HEATER_WINDOW_MS 2000u
#define WS_CFG_HEATER_TICK_MS 20u
#define WS_CFG_HEATER_MIN_OFF_MS 200u
#define WS_CFG_HEATER_MIN_ON_MS 100u
#define WS_CFG_HEATER_COMMAND_TIMEOUT_MS 3000u /* 3 missed 1 Hz control updates */

/* Reflow profile limits (lead decision, 2026-12-27). */
#define WS_CFG_PROFILE_MAX_TARGET_CENTI_C 25000
#define WS_CFG_PROFILE_MIN_RAMP_CENTI_C_PER_S 10u /* bounds how long a run can take */
#define WS_CFG_PROFILE_MAX_RAMP_CENTI_C_PER_S 300u
#define WS_CFG_PROFILE_MAX_HOLD_S 600u
#define WS_CFG_PROFILE_ARRIVE_TOL_CENTI_C 500 /* a hold starts this close to the target */
#define WS_CFG_PROFILE_ARRIVE_TIMEOUT_MS 120000u /* lateness that aborts the run */
#define WS_CFG_PROFILE_COOL_DONE_CENTI_C 5000
#define WS_CFG_PROFILE_COOL_TIMEOUT_MS 3600000u

/* A valid profile must not ask for something that trips the safety monitor. This holds for an
 * uncalibrated sensor: F4 also checks the raw reading, so with a calibration offset below -30 C a
 * 250 C target trips it and the run aborts. */
#if WS_CFG_PROFILE_MAX_TARGET_CENTI_C >= WS_CFG_SAFETY_MAX_TEMP_CENTI_C
#error "profile target limit must stay below the F4 overtemp trip"
#endif
#if (WS_CFG_PROFILE_MAX_RAMP_CENTI_C_PER_S * 60) >= WS_CFG_SAFETY_RUNAWAY_CENTI_C_PER_MIN
#error "profile ramp limit must stay below the F3 runaway trip"
#endif

#endif /* WS_APP_CFG_H */
