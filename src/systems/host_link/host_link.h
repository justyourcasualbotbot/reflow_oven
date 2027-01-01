/**
 * @file host_link.h
 * @brief Host link system: a computer watches and commands the oven over a serial line (P3.S3.T1).
 *
 * Implements ws_isystem_t. It translates, and decides nothing about the oven: commands from the
 * computer go onto the bus, where the owning system accepts or refuses them, and that system's
 * answer goes back with the same correlation id. It has no way to reach the heater or
 * safety_monitor other than those commands. Wire format: docs/protocol_host_link.md.
 *
 * The link is UP while frames from a computer arrive, and nothing is sent otherwise, so a plain
 * text console keeps working. When the computer goes silent, the link is DOWN, or LOST if a run is
 * active. LOST is only an alert: the run continues under safety_monitor and the abort button (lead
 * decision, 2026-12-09). It ends when the computer is back or the run is over.
 *
 * While no computer is connected, the last 16 events wait and are sent first when one connects, so
 * it learns how a run ended. Nothing here ever waits: when the line is full, telemetry is skipped
 * and the oldest events are dropped.
 *
 * Every command that reaches its system's queue is answered with Ack; one that does not, with
 * CommandRejected from host_link. A command that repeats the previous one is only acknowledged
 * again, so a computer may safely resend after a lost Ack.
 *
 * Three rules keep a broken computer or line from doing harm. Only a few commands pass per step, so
 * the abort button and safety_monitor's own messages always find room in their queues. A command
 * that was long on its way is refused, so heat cannot start by surprise. AbortRun is exempt from
 * every rule that could stop it while a run is active.
 */
#ifndef WS_HOST_LINK_H
#define WS_HOST_LINK_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <isystem.h>
#include <reflow_events.h>
#include <reflow_proto.h>
#include <ws/bus/bus.h>

#ifdef __cplusplus
extern "C" {
#endif

WS_ERROR_TYPE(ws_host_link_err_t, ws_host_link_error_t);

/** @brief The serial line. Every function is required and must return at once. */
typedef struct {
    size_t (*read)(uint8_t *buf, size_t cap);
    bool (*send)(const uint8_t *buf, size_t len); /**< All or nothing. */
    uint32_t (*take_lost)(void); /**< How often input was lost since the last call. */
} ws_host_link_line_t;

/** @brief Where the values come from. Every function is required. */
typedef struct {
    bool (*run_active)(void);
    /** Fill everything except bad_frames and rx_lost. */
    void (*telemetry)(ws_proto_telemetry_t *out);
    void (*settings)(ws_proto_settings_t *out);
    bool (*profile)(uint8_t id, ws_profile_t *out); /**< False if that slot is empty. */
} ws_host_link_source_t;

typedef struct {
    ws_bus_t *bus;
    uint64_t (*now_us)(void);
    ws_host_link_line_t line;
    ws_host_link_source_t source;
    ws_proto_device_info_t info;
    uint32_t timeout_ms; /**< Silence after which the computer counts as gone. */
    uint32_t command_max_age_ms; /**< A command that was longer on its way is refused. */
    uint32_t telemetry_period_ms;
    uint32_t settings_period_ms;
} ws_host_link_cfg_t;

typedef struct {
    const ws_isystem_t *vtable;
    ws_host_link_cfg_t cfg;
    bool initialized;
    bool running;

    /* Events for the computer (16 x 64 B), dropping the oldest. */
    ws_msg_header_t q_headers[WS_HOST_LINK_QUEUE_DEPTH];
    uint16_t q_lens[WS_HOST_LINK_QUEUE_DEPTH];
    bool q_dispatched[WS_HOST_LINK_QUEUE_DEPTH];
    uint8_t q_payloads[WS_HOST_LINK_QUEUE_DEPTH * WS_HOST_LINK_QUEUE_PAYLOAD];
    ws_queue_storage_t q_storage;
    ws_queue_t event_queue;

    ws_proto_rx_t rx;
    ws_link_state_t state;
    ws_time_ms_t last_heard_ms;
    uint32_t last_command_id; /**< 0 = none since the start. A lost link does not reset it. */
    uint8_t last_command_type;
    uint8_t step_commands; /**< Passed on in this step, without AbortRun. */
    bool step_abort; /**< AbortRun was passed on in this step. */
    uint16_t bad_frames;
    uint16_t rx_lost;

    bool waiting; /**< An event was taken from the queue but not sent yet. */
    ws_proto_header_t waiting_header;
    ws_proto_message_t waiting_event;
    ws_time_ms_t waiting_since_ms;
    uint16_t sequence; /**< Of the next frame; counts from 0 after every start. */
    uint8_t status_todo; /**< What is left of the answer to GetStatus. */
    ws_time_ms_t last_telemetry_ms;
    bool told_time; /**< Telemetry was sent since the start, so a computer can know our clock. */
    ws_time_ms_t oldest_time_ms; /**< A command that carries an older time is refused. */
    ws_time_ms_t last_settings_ms;

    ws_health_status_t health;
} ws_host_link_t;

/**
 * @brief Bind config and vtable prior to calling ws_isystem_t::initialize().
 *
 * @p sys must be zero-initialized before its first setup, because later calls keep its place on the
 * bus. Fails while the system is running, or attached to a different bus.
 */
ws_host_link_error_t ws_host_link_setup(ws_host_link_t *sys, const ws_host_link_cfg_t *cfg);

/** @brief Return the ws_isystem_t vtable for host_link. */
const ws_isystem_t *ws_host_link_vtable(void);

/** @brief Read what arrived, then send what is due. Call at least every 100 ms. */
ws_host_link_error_t ws_host_link_step(ws_host_link_t *sys);

/** @brief Is a computer connected? WS_LINK_DOWN while the system is stopped. */
ws_link_state_t ws_host_link_state(const ws_host_link_t *sys);

#ifdef __cplusplus
}
#endif

#endif /* WS_HOST_LINK_H */
