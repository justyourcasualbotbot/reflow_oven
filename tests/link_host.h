/**
 * @file link_host.h
 * @brief The computer's end of the host link, for tests: send commands, collect what comes back.
 */
#ifndef WS_LINK_HOST_H
#define WS_LINK_HOST_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include <reflow_proto.h>

#define LINK_HOST_LOG 256u

typedef struct {
    ws_proto_header_t header;
    ws_proto_message_t message;
} link_host_item_t;

typedef struct {
    ws_proto_rx_t rx;
    uint16_t sequence;
    uint32_t next_id;
    link_host_item_t log[LINK_HOST_LOG]; /**< Everything except telemetry and settings. */
    size_t count;
    size_t read; /**< Next one for link_host_next(). */
    ws_proto_telemetry_t telemetry; /**< The newest. */
    ws_time_ms_t board_ms; /**< The oven's clock, from that telemetry. */
    ws_proto_settings_t settings;
    uint32_t telemetry_count;
    uint32_t settings_count;
    uint32_t not_frames; /**< Chunks that were text or damaged. */
    uint32_t undecodable;
} link_host_t;

/** Feed bytes from the oven. */
static inline void link_host_receive(link_host_t *h, const uint8_t *bytes, size_t len)
{
    ws_proto_frame_t frame;
    for (size_t i = 0u; i < len; ++i) {
        const ws_proto_rx_result_t r = ws_proto_rx_push(&h->rx, bytes[i], &frame);
        ws_proto_message_t m;
        if (r == WS_PROTO_RX_NOTHING) {
            continue;
        }
        if (r != WS_PROTO_RX_FRAME) {
            h->not_frames += 1u;
        } else if (!ws_proto_decode(&frame, &m)) {
            h->undecodable += 1u;
        } else if (frame.header.type == WS_PROTO_TELEMETRY) {
            h->telemetry = m.telemetry;
            h->board_ms = frame.header.time_ms;
            h->telemetry_count += 1u;
        } else if (frame.header.type == WS_PROTO_SETTINGS) {
            h->settings = m.settings;
            h->settings_count += 1u;
        } else if (h->count < LINK_HOST_LOG) {
            h->log[h->count] = (link_host_item_t){ .header = frame.header, .message = m };
            h->count += 1u;
        }
    }
}

/** Skip to the next message of @p type; NULL if there is none. */
static inline const link_host_item_t *link_host_next(link_host_t *h, uint8_t type)
{
    while (h->read < h->count) {
        const link_host_item_t *item = &h->log[h->read];
        h->read += 1u;
        if (item->header.type == type) {
            return item;
        }
    }
    return NULL;
}

/** Build a frame from the computer. Commands get a new id, which is returned in h->next_id. */
static inline size_t link_host_frame(link_host_t *h, uint8_t type, const void *message,
                                     uint8_t out[WS_PROTO_MAX_FRAME])
{
    if (ws_proto_is_command(type)) {
        h->next_id += 1u;
    }
    const ws_proto_header_t header = {
        .type = type,
        .source = WS_PROTO_HOST,
        .flags = WS_PROTO_FLAG_EXPECTS_RESPONSE,
        .sequence = h->sequence,
        .correlation_id = ws_proto_is_command(type) ? h->next_id : 0u,
        .time_ms = h->board_ms,
    };
    h->sequence += 1u;
    return ws_proto_encode(&header, message, out, WS_PROTO_MAX_FRAME);
}

/**
 * Frame bytes the encoder would refuse to build. @p raw is header and payload, with room for the
 * checksum behind it. Returns the length of the frame in @p out, which needs 5 bytes more.
 */
static inline size_t link_host_raw_frame(uint8_t *raw, size_t len, uint8_t *out)
{
    const uint16_t crc = ws_proto_crc16(raw, len);
    raw[len] = (uint8_t)crc;
    raw[len + 1u] = (uint8_t)(crc >> 8);
    out[0] = 0u;
    size_t n = 2u;
    size_t code_at = 1u;
    uint8_t code = 1u;
    for (size_t i = 0u; i < len + 2u; ++i) {
        if (raw[i] == 0u) {
            out[code_at] = code;
            code_at = n;
            code = 1u;
        } else {
            out[n] = raw[i];
            code += 1u;
        }
        n += 1u;
    }
    out[code_at] = code;
    out[n] = 0u;
    return n + 1u;
}

#endif /* WS_LINK_HOST_H */
