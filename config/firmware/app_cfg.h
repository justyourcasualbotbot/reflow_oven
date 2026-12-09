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

/* Phase 2 sensing & safety defaults (overridable via Tier-2 settings in later phases). */
#define WS_CFG_TEMP_SAMPLE_PERIOD_MS 100u
#define WS_CFG_TEMP_FILTER_WINDOW 4u
#define WS_CFG_TEMP_MAX_STEP_CENTI_C 5000 /* 50.00 C / 100 ms noise spike ceiling */
#define WS_CFG_SAFETY_MAX_TEMP_CENTI_C 28000 /* 280.00 C overtemp trip */
#define WS_CFG_SAFETY_RUNAWAY_CENTI_C_PER_MIN 24000 /* 240.00 C/min (4.0 C/s) runaway trip */
#define WS_CFG_SAFETY_RUNAWAY_WINDOW_MS 1000u
#define WS_CFG_SAFETY_STALE_TIMEOUT_MS 1000u
#define WS_CFG_SAFETY_OUTPUT_TIMEOUT_MS 5000u

/* Phase 3 heater output defaults (50 Hz NZ mains -> 20 ms full cycle, 2 s control window). */
#define WS_CFG_HEATER_WINDOW_MS 2000u
#define WS_CFG_HEATER_TICK_MS 20u
#define WS_CFG_HEATER_MIN_OFF_MS 200u
#define WS_CFG_HEATER_MIN_ON_MS 100u

#endif /* WS_APP_CFG_H */
