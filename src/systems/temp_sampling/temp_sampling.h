/**
 * @file temp_sampling.h
 * @brief Temperature sampling system (P2.S2.T2).
 *
 * Implements ws_isystem_t, runs at 100 ms cadence, filters valid MAX31855
 * readings into °C x 100, classifies sensor/SPI faults, owns its 8 x 16 B
 * DropOldest inbound queue, and publishes TemperatureSampled on ws-bus. Answers SetTempCalOffset
 * with TempCalChanged or CommandRejected.
 *
 * Physically HAL-free: sensor reads enter through the injected ws_temp_reader_fn_t
 * callback (ws_temp_read_max31855 in the application, or a scripted one in host tests).
 */
#ifndef WS_TEMP_SAMPLING_H
#define WS_TEMP_SAMPLING_H

#include <stdbool.h>
#include <stdint.h>

#include <isystem.h>
#include <reflow_events.h>
#include <ws/bus/bus.h>
#include <ws/drivers/max31855/max31855.h>

#ifdef __cplusplus
extern "C" {
#endif

#define WS_TEMP_FILTER_MAX 8u
/* +/- 10.00 C (lead decision, 2026-12-30): enough for normal thermocouple error, too little to
 * hide a badly placed probe. */
#define WS_TEMP_CAL_LIMIT_CENTI_C 1000
#define WS_TEMP_SPIKE_REBASE_COUNT                                                                 \
    3u /* consecutive AGREEING out-of-step readings re-anchor baseline */

typedef ws_max31855_error_t (*ws_temp_reader_fn_t)(void *ctx, ws_max31855_reading_t *out);

/** @brief Ready-made reader: @p ctx is an initialized ws_max31855_t. */
ws_max31855_error_t ws_temp_read_max31855(void *ctx, ws_max31855_reading_t *out);

typedef enum {
    WS_TEMP_SAMPLING_OK = 0,
    WS_TEMP_SAMPLING_BAD_CONFIG,
    WS_TEMP_SAMPLING_NOT_RUNNING,
    WS_TEMP_SAMPLING_BUS_FAILED,
    WS_TEMP_SAMPLING_BAD_COMMAND, /**< Payload has the wrong size. */
    WS_TEMP_SAMPLING_CAL_OUT_OF_RANGE, /**< Offset beyond WS_TEMP_CAL_LIMIT_CENTI_C. */
    WS_TEMP_SAMPLING_SETTINGS_LOCKED, /**< A run is active. */
} ws_temp_sampling_err_t;
WS_ERROR_TYPE(ws_temp_sampling_err_t, ws_temp_sampling_error_t);

typedef struct {
    ws_bus_t *bus;
    uint64_t (*now_us)(void);
    ws_temp_reader_fn_t reader;
    void *reader_ctx;
    uint32_t sample_period_ms; /**< Sampling cadence in ms (default 100 ms). */
    uint8_t filter_window; /**< Moving-average window 1..WS_TEMP_FILTER_MAX. */
    ws_temp_centi_c_t cal_offset_centi_c; /**< Signed thermocouple offset in C * 100. */
    ws_temp_centi_c_t
        max_step_centi_c; /**< 0 = disabled; else max delta per sample before NOISE. */
    /** While this returns true, SetTempCalOffset is refused. Optional: NULL never locks. */
    bool (*settings_locked)(void *ctx);
    void *settings_locked_ctx;
} ws_temp_sampling_cfg_t;

typedef struct {
    const ws_isystem_t *vtable;
    ws_temp_sampling_cfg_t cfg;
    bool initialized;
    bool running;

    /* Per-system inbound queue (8 x 16 B, DropOldest per project_understanding.md §3.3). */
    ws_msg_header_t q_headers[WS_TEMP_SAMPLING_QUEUE_DEPTH];
    uint16_t q_lens[WS_TEMP_SAMPLING_QUEUE_DEPTH];
    bool q_dispatched[WS_TEMP_SAMPLING_QUEUE_DEPTH];
    uint8_t q_payloads[WS_TEMP_SAMPLING_QUEUE_DEPTH * WS_TEMP_SAMPLING_QUEUE_PAYLOAD];
    ws_queue_storage_t q_storage;
    ws_queue_t inbound_queue;

    /* Moving-average filter ring buffer (zero heap). */
    ws_temp_centi_c_t filter_ring[WS_TEMP_FILTER_MAX];
    uint8_t filter_head;
    uint8_t filter_count;

    /* Cadence & latest sample telemetry. */
    bool has_sampled;
    bool has_valid_sample;
    uint8_t consecutive_spikes; /**< Out-of-step readings that agree with each other. */
    ws_temp_centi_c_t spike_candidate_centi_c; /**< Latest out-of-step reading. */
    ws_time_ms_t last_sample_ms;
    ws_temp_centi_c_t last_valid_raw_centi_c;
    ws_temp_sample_msg_t last_sample;
    ws_health_status_t health;
} ws_temp_sampling_t;

/**
 * @brief Bind config and vtable prior to calling ws_isystem_t::initialize().
 *
 * @p sys must be zero-initialized before its first setup, because later calls keep its place on the
 * bus. Fails while the system is running, or attached to a different bus.
 */
ws_temp_sampling_error_t ws_temp_sampling_setup(ws_temp_sampling_t *sys,
                                                const ws_temp_sampling_cfg_t *cfg);

/** @brief Return the ws_isystem_t vtable for temp_sampling. */
const ws_isystem_t *ws_temp_sampling_vtable(void);

/**
 * @brief Execute one cooperative/task step of temp_sampling.
 *
 * Drains inbound commands (e.g. SetTempCalOffset) immediately and performs a
 * sensor read + TemperatureSampled broadcast whenever sample_period_ms has elapsed.
 * Sets *out_sampled (if non-NULL) to true when a new sample was published.
 */
ws_temp_sampling_error_t ws_temp_sampling_step(ws_temp_sampling_t *sys, bool *out_sampled);

/** @brief Read the most recently published sample snapshot. */
bool ws_temp_sampling_last_sample(const ws_temp_sampling_t *sys, ws_temp_sample_msg_t *out);

/** @brief Read the active calibration offset in centi-degrees Celsius. */
ws_temp_centi_c_t ws_temp_sampling_cal_offset(const ws_temp_sampling_t *sys);

#ifdef __cplusplus
}
#endif

#endif /* WS_TEMP_SAMPLING_H */
