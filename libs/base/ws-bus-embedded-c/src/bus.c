/**
 * @file bus.c
 * @brief Implementation of the ws-bus pub/sub message bus (see <ws/bus/bus.h>).
 *
 * Heap-free, zero-dependency (C17 core + <string.h> memcpy/strcmp only).
 * All storage lives in caller-owned ws_bus_t / ws_queue_t objects; this file
 * only manipulates that storage. See the header for the concurrency contract.
 */
#include <string.h>

#include <ws/bus/bus.h>

/* ---------------------------------------------------------------------------
 * Internal helpers.
 * --------------------------------------------------------------------------- */

/** True when the bus has been through ws_bus_init(). */
static bool ws_bus_ready(const ws_bus_t *bus)
{
    return (bus != NULL) && bus->initialized && (bus->cfg != NULL);
}

/** True when the queue is attached to a bus (subscribed). */
static bool ws_queue_ready(const ws_queue_t *queue)
{
    return (queue != NULL) && queue->attached;
}

/** True when the subscription's filter matches the message type by content. */
static bool ws_queue_matches(const ws_queue_t *queue, const char *type)
{
    if (queue->filter_type == NULL) {
        return true; /* wildcard subscription */
    }
    if (type == NULL) {
        return false;
    }
    return strcmp(queue->filter_type, type) == 0;
}

/**
 * @brief Enqueue one message copy into a queue, applying the overflow policy.
 *
 * @param dispatched False for ISR-deferred messages (invisible until
 *                   ws_bus_dispatch()), true for immediate delivery.
 */
static ws_bus_error_t ws_queue_push(ws_queue_t *queue, const ws_msg_header_t *header,
                                    const void *payload, bool dispatched)
{
    uint16_t tail;
    ws_bus_queue_entry_t *entry;

    WS_BUS_ENTER_CRITICAL();

    if (queue->count == queue->depth) {
        switch (queue->overflow) {
        case WS_OVERFLOW_DROP_OLDEST:
            /* Evict the oldest message to make room for the newest. */
            queue->head = (uint16_t)((queue->head + 1u) % queue->depth);
            queue->count = (uint16_t)(queue->count - 1u);
            break;
        case WS_OVERFLOW_DROP_NEWEST:
            /* Declared drop: not a failure. */
            WS_BUS_EXIT_CRITICAL();
            return WS_BUS_OK;
        case WS_OVERFLOW_REJECT:
        default:
            WS_BUS_EXIT_CRITICAL();
            return WS_BUS_REJECTED;
        }
    }

    tail = (uint16_t)((queue->head + queue->count) % queue->depth);
    entry = &queue->entries[tail];

    entry->slot.header = *header;
    if (payload != NULL) {
        (void)memcpy(entry->slot.payload, payload, queue->payload_size);
        entry->slot.payload_len = queue->payload_size;
    } else {
        entry->slot.payload_len = 0u;
    }
    entry->dispatched = dispatched;
    queue->count = (uint16_t)(queue->count + 1u);

    if (!dispatched) {
        queue->pending_work = true;
    }

    WS_BUS_EXIT_CRITICAL();
    return WS_BUS_OK;
}

/**
 * @brief Shared publish core for the thread-context and ISR entry points.
 */
static ws_bus_error_t ws_bus_publish_impl(ws_bus_t *bus, const ws_msg_header_t *header,
                                          const void *payload, bool dispatched)
{
    ws_msg_header_t stamped;
    ws_bus_error_t worst = WS_BUS_OK;
    uint16_t i;

    if (!ws_bus_ready(bus) || (header == NULL) || (header->type == NULL)) {
        return WS_BUS_BAD_CONFIG;
    }

    /* Copy-by-value header; the bus stamps the timestamp at publish time. */
    stamped = *header;
    stamped.timestamp_us = (uint64_t)bus->cfg->now_us();

    for (i = 0u; i < bus->subscriber_count; i++) {
        ws_queue_t *sub = bus->subscribers[i];
        if (ws_queue_matches(sub, stamped.type)) {
            ws_bus_error_t err = ws_queue_push(sub, &stamped, payload, dispatched);
            if (err == WS_BUS_REJECTED) {
                /* Per-queue policy: that queue refused, the rest still get it. */
                worst = WS_BUS_REJECTED;
            }
        }
    }

    return worst;
}

/* ---------------------------------------------------------------------------
 * Public API — lifecycle.
 * --------------------------------------------------------------------------- */

ws_bus_error_t ws_bus_init(ws_bus_t *bus, const ws_bus_cfg_t *cfg)
{
    if (bus == NULL) {
        return WS_BUS_BAD_CONFIG;
    }

    /* A bus must be deterministic even if init fails: start from zeroed state. */
    (void)memset(bus, 0, sizeof(*bus));

    if (cfg == NULL) {
        return WS_BUS_BAD_CONFIG;
    }
    if (cfg->now_us == NULL) {
        return WS_BUS_BAD_CONFIG;
    }
    if ((cfg->max_subscribers == 0u) ||
        (cfg->max_subscribers > WS_BUS_MAX_SUBSCRIBERS)) {
        return WS_BUS_BAD_CONFIG;
    }
    if ((cfg->queue_depth == 0u) || (cfg->queue_depth > WS_BUS_MAX_QUEUE_DEPTH)) {
        return WS_BUS_BAD_CONFIG;
    }
    if ((cfg->payload_size == 0u) || (cfg->payload_size > WS_BUS_MAX_PAYLOAD)) {
        return WS_BUS_BAD_CONFIG;
    }
    if ((cfg->overflow != WS_OVERFLOW_DROP_OLDEST) &&
        (cfg->overflow != WS_OVERFLOW_DROP_NEWEST) &&
        (cfg->overflow != WS_OVERFLOW_REJECT)) {
        return WS_BUS_BAD_CONFIG;
    }

    bus->cfg = cfg;
    bus->next_correlation_id = 0u;
    bus->subscriber_count = 0u;
    bus->initialized = true;
    return WS_BUS_OK;
}

ws_bus_error_t ws_bus_subscribe(ws_bus_t *bus, const char *type, ws_queue_t *out_queue)
{
    uint16_t i;

    if (!ws_bus_ready(bus) || (out_queue == NULL)) {
        return WS_BUS_BAD_CONFIG;
    }
    if (out_queue->attached) {
        /* One queue handle = one subscription; re-subscription is refused. */
        return WS_BUS_NO_SLOT;
    }
    if (bus->subscriber_count >= bus->cfg->max_subscribers) {
        return WS_BUS_FULL;
    }

    /* Provision the caller's static queue from the bus config. */
    out_queue->filter_type = type;
    out_queue->depth = bus->cfg->queue_depth;
    out_queue->payload_size = bus->cfg->payload_size;
    out_queue->overflow = bus->cfg->overflow;
    out_queue->attached = true;
    out_queue->head = 0u;
    out_queue->count = 0u;
    out_queue->pending_work = false;
    for (i = 0u; i < WS_BUS_MAX_QUEUE_DEPTH; i++) {
        out_queue->entries[i].dispatched = true;
        out_queue->entries[i].slot.payload_len = 0u;
    }

    bus->subscribers[bus->subscriber_count] = out_queue;
    bus->subscriber_count = (uint16_t)(bus->subscriber_count + 1u);
    return WS_BUS_OK;
}

/* ---------------------------------------------------------------------------
 * Public API — publishing.
 * --------------------------------------------------------------------------- */

ws_bus_error_t ws_bus_publish(ws_bus_t *bus, const ws_msg_header_t *header,
                              const void *payload)
{
    return ws_bus_publish_impl(bus, header, payload, true);
}

ws_bus_error_t ws_bus_publish_from_isr(ws_bus_t *bus, const ws_msg_header_t *header,
                                       const void *payload)
{
    return ws_bus_publish_impl(bus, header, payload, false);
}

ws_bus_error_t ws_bus_dispatch(ws_bus_t *bus)
{
    bool promoted = false;
    uint16_t s;

    if (!ws_bus_ready(bus)) {
        return WS_BUS_BAD_CONFIG;
    }

    for (s = 0u; s < bus->subscriber_count; s++) {
        ws_queue_t *sub = bus->subscribers[s];

        if (sub->pending_work) {
            uint16_t i;

            WS_BUS_ENTER_CRITICAL();
            for (i = 0u; i < sub->count; i++) {
                uint16_t idx = (uint16_t)((sub->head + i) % sub->depth);
                if (!sub->entries[idx].dispatched) {
                    sub->entries[idx].dispatched = true;
                    promoted = true;
                }
            }
            sub->pending_work = false;
            WS_BUS_EXIT_CRITICAL();
        }
    }

    return promoted ? WS_BUS_OK : WS_BUS_EMPTY;
}

/* ---------------------------------------------------------------------------
 * Public API — receiving.
 * --------------------------------------------------------------------------- */

ws_bus_error_t ws_bus_receive(ws_queue_t *queue, ws_msg_slot_t *out)
{
    ws_bus_queue_entry_t *head_entry;

    if (!ws_queue_ready(queue) || (out == NULL)) {
        return WS_BUS_BAD_CONFIG;
    }

    WS_BUS_ENTER_CRITICAL();

    if (queue->count == 0u) {
        WS_BUS_EXIT_CRITICAL();
        return WS_BUS_EMPTY;
    }

    head_entry = &queue->entries[queue->head];
    if (!head_entry->dispatched) {
        /* Strict FIFO: a deferred oldest message blocks delivery until
         * ws_bus_dispatch() promotes it. */
        WS_BUS_EXIT_CRITICAL();
        return WS_BUS_EMPTY;
    }

    *out = head_entry->slot;
    queue->head = (uint16_t)((queue->head + 1u) % queue->depth);
    queue->count = (uint16_t)(queue->count - 1u);

    WS_BUS_EXIT_CRITICAL();
    return WS_BUS_OK;
}

/* ---------------------------------------------------------------------------
 * Public API — correlation.
 * --------------------------------------------------------------------------- */

uint32_t ws_bus_next_correlation(ws_bus_t *bus)
{
    if (bus == NULL) {
        return 0u;
    }

    bus->next_correlation_id = bus->next_correlation_id + 1u;
    if (bus->next_correlation_id == 0u) {
        /* 0 means "none"; skip it when the counter wraps. */
        bus->next_correlation_id = 1u;
    }
    return bus->next_correlation_id;
}

bool ws_bus_correlation_matches(const ws_msg_header_t *response,
                                uint32_t request_correlation_id)
{
    return (response != NULL) && (request_correlation_id != 0u) &&
           (response->correlation_id == request_correlation_id);
}

/* ---------------------------------------------------------------------------
 * Public API — message views.
 * --------------------------------------------------------------------------- */

const ws_msg_header_t *ws_msg_slot_header(const ws_msg_slot_t *slot)
{
    return (slot != NULL) ? &slot->header : NULL;
}

const void *ws_msg_slot_payload(const ws_msg_slot_t *slot, uint16_t *out_len)
{
    if (out_len != NULL) {
        *out_len = 0u;
    }
    if (slot == NULL) {
        return NULL;
    }
    if (out_len != NULL) {
        *out_len = slot->payload_len;
    }
    return (slot->payload_len > 0u) ? (const void *)slot->payload : NULL;
}

/* ---------------------------------------------------------------------------
 * Public API — error strings.
 * --------------------------------------------------------------------------- */

const char *ws_bus_err_str(ws_bus_error_t err)
{
    switch (err) {
    case WS_BUS_OK:
        return "ok";
    case WS_BUS_BAD_CONFIG:
        return "bad config";
    case WS_BUS_FULL:
        return "bus subscriber table full";
    case WS_BUS_REJECTED:
        return "message rejected by overflow policy";
    case WS_BUS_EMPTY:
        return "queue empty";
    case WS_BUS_NO_SLOT:
        return "no usable queue slot";
    default:
        return "unknown ws-bus error";
    }
}
