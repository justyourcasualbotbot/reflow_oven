/**
 * @file bus.h
 * @brief Pub/sub message bus for embedded C — the ws-bus base library.
 *
 * The systems in this firmware family never call each other directly; they
 * talk over this bus. Two message flavours ride on the same primitive:
 *
 *   - EVENTS   — broadcast, past-tense, informational ("temp.updated").
 *   - COMMANDS — directed, imperative, exactly one handler ("fan.set_rpm").
 *
 * The carrier for both is a message HEADER (type, source, timestamp,
 * correlation id, expects-response flag) plus an opaque fixed-size payload
 * that is COPIED BY VALUE into a queue slot — never a pointer to memory that
 * can die.
 *
 * Design rules (all of them load-bearing):
 *
 *   - NO dynamic allocation anywhere. Queues, slots, subscriber tables and
 *     bus instances are statically allocated at planned sizes; the library
 *     never calls malloc/free and never grows anything.
 *   - ISR-aware publishing. ws_bus_publish_from_isr() only enqueues and sets
 *     a pending-work flag; it NEVER runs any subscriber-side work in
 *     interrupt context. The subscriber drains the deferral with
 *     ws_bus_dispatch() from thread/task context and then receives.
 *   - Bounded queues with a DECLARED overflow policy (see ws_overflow_t).
 *   - Correlation ids make request/response a pattern over the bus: a
 *     response event carries the request's correlation id and the caller
 *     matches it with ws_bus_correlation_matches().
 *   - The time source is INJECTED (ws_bus_cfg_t::now_us); the timebase
 *     library lands later. Nothing in this library reads a hardware clock.
 *
 * Errors are typed values (ws_bus_err_t / ws_bus_error_t), WS_BUS_OK = 0,
 * with static string literals only (ws_bus_err_str()).
 *
 * Concurrency contract: each ws_queue_t is single-producer/single-consumer
 * disciplined. Publishing to one queue from several contexts at once (e.g.
 * an ISR and a task both publishing to the same subscriber) requires the
 * integrator to define WS_BUS_ENTER_CRITICAL()/WS_BUS_EXIT_CRITICAL() (they
 * default to no-ops). ws_bus_receive()/ws_bus_dispatch() are thread-context
 * calls; ws_bus_publish_from_isr() is the only ISR-context entry point.
 *
 * Consumers include this header as <ws/bus/bus.h>.
 */
#ifndef WS_BUS_H
#define WS_BUS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ---------------------------------------------------------------------------
 * Compile-time capacity maxima.
 *
 * Everything is statically allocated, so the worst case must be known at
 * compile time. The runtime config (ws_bus_cfg_t) selects sizes UP TO these
 * maxima; override them with -D on the compiler command line to shrink RAM.
 * --------------------------------------------------------------------------- */
#ifndef WS_BUS_MAX_SUBSCRIBERS
#define WS_BUS_MAX_SUBSCRIBERS 8u
#endif

#ifndef WS_BUS_MAX_QUEUE_DEPTH
#define WS_BUS_MAX_QUEUE_DEPTH 16u
#endif

#ifndef WS_BUS_MAX_PAYLOAD
#define WS_BUS_MAX_PAYLOAD 64u
#endif

/* ---------------------------------------------------------------------------
 * Optional critical-section hooks (no-ops by default).
 *
 * Define these to your platform's brief interrupt-mask pair if more than one
 * context may enqueue into the SAME queue concurrently.
 * --------------------------------------------------------------------------- */
#ifndef WS_BUS_ENTER_CRITICAL
#define WS_BUS_ENTER_CRITICAL() ((void)0)
#endif

#ifndef WS_BUS_EXIT_CRITICAL
#define WS_BUS_EXIT_CRITICAL() ((void)0)
#endif

/* ---------------------------------------------------------------------------
 * Errors — typed values, never errno, never exceptions.
 * --------------------------------------------------------------------------- */

/**
 * @brief Error/return codes of the ws-bus library.
 *
 * - WS_BUS_OK         — success (also returned when an overflow policy
 *                       silently dropped a message: drops are declared
 *                       behaviour, not failures).
 * - WS_BUS_BAD_CONFIG — NULL argument, uninitialised bus/queue, or a config
 *                       value outside its allowed range.
 * - WS_BUS_FULL       — the bus subscriber table is full.
 * - WS_BUS_REJECTED   — a WS_OVERFLOW_REJECT queue was full; the message was
 *                       not delivered to that queue.
 * - WS_BUS_EMPTY      — nothing to receive / nothing to dispatch.
 * - WS_BUS_NO_SLOT    — the caller-provided queue cannot be used: it is
 *                       already subscribed, or its configured depth/payload
 *                       exceeds the compile-time maxima.
 */
typedef enum {
    WS_BUS_OK = 0,
    WS_BUS_BAD_CONFIG = 1,
    WS_BUS_FULL = 2,
    WS_BUS_REJECTED = 3,
    WS_BUS_EMPTY = 4,
    WS_BUS_NO_SLOT = 5
} ws_bus_err_t;

/** Alias of ws_bus_err_t (error-value convention shared across ws libs). */
typedef ws_bus_err_t ws_bus_error_t;

/**
 * @brief Static, human-readable string for an error code (never NULL).
 */
const char *ws_bus_err_str(ws_bus_error_t err);

/* ---------------------------------------------------------------------------
 * Messages.
 * --------------------------------------------------------------------------- */

/**
 * @brief Message header — copied by value into every matching queue slot.
 *
 * @c type and @c source point at STATIC storage (string literals in flash /
 * rodata); the library never copies, allocates, or frees them. A publish
 * STAMPS @c timestamp_us from the injected time source (the caller-supplied
 * value is overwritten).
 */
typedef struct {
    const char *type;           /**< Message type name, static string. */
    const char *source;         /**< Publishing system, static string (may be NULL). */
    uint64_t timestamp_us;      /**< Microseconds since boot; stamped at publish. */
    uint32_t correlation_id;    /**< 0 = none; else links response to request. */
    bool expects_response;      /**< Publisher asks for a correlated response. */
} ws_msg_header_t;

/**
 * @brief A message as it lives in a queue slot / is received: header plus a
 *        fixed-size opaque payload copied by value.
 *
 * The payload bytes are only meaningful for the first @c payload_len bytes;
 * the library copies exactly the configured payload_size bytes at publish
 * (or zero for a NULL payload) and never interprets them.
 */
typedef struct {
    ws_msg_header_t header;                    /**< Copied header. */
    uint16_t payload_len;                      /**< Bytes of payload in use. */
    uint8_t payload[WS_BUS_MAX_PAYLOAD];       /**< Opaque payload bytes. */
} ws_msg_slot_t;

/**
 * @brief Const view of a slot's header.
 */
const ws_msg_header_t *ws_msg_slot_header(const ws_msg_slot_t *slot);

/**
 * @brief Const view of a slot's payload bytes.
 *
 * @param slot    Slot to read (non-NULL).
 * @param out_len Optional: receives the number of meaningful payload bytes.
 * @return Pointer to the payload bytes, or NULL when the slot is NULL or
 *         carries no payload.
 */
const void *ws_msg_slot_payload(const ws_msg_slot_t *slot, uint16_t *out_len);

/* ---------------------------------------------------------------------------
 * Overflow policy — declared per bus, inherited by every queue at subscribe.
 * --------------------------------------------------------------------------- */

/**
 * @brief What a bounded queue does when a message arrives and it is full.
 *
 * - WS_OVERFLOW_DROP_OLDEST — evict the oldest message, keep the newest.
 * - WS_OVERFLOW_DROP_NEWEST — keep the queued messages, discard the arrival.
 * - WS_OVERFLOW_REJECT      — refuse the arrival; the publish returns
 *                             WS_BUS_REJECTED for that queue.
 *
 * The DROP_* policies never fail a publish (drops are declared behaviour).
 */
typedef enum {
    WS_OVERFLOW_DROP_OLDEST = 0,
    WS_OVERFLOW_DROP_NEWEST = 1,
    WS_OVERFLOW_REJECT = 2
} ws_overflow_t;

/* ---------------------------------------------------------------------------
 * Inbound queue (subscriber side).
 *
 * The caller allocates one statically and hands it to ws_bus_subscribe();
 * the library provisions and owns its internals afterwards. ZERO-INITIALISE
 * it (static/ file-scope storage is fine) before subscribing.
 * --------------------------------------------------------------------------- */

/**
 * @brief Internal ring entry (library-private).
 */
typedef struct {
    ws_msg_slot_t slot; /**< Message copy (header + payload bytes). */
    bool dispatched;    /**< False while ISR-deferred; promoted by ws_bus_dispatch(). */
} ws_bus_queue_entry_t;

/**
 * @brief Caller-allocated, statically-allocated inbound queue handle.
 *
 * All members are LIBRARY-INTERNAL: allocate the struct, zero-initialise it,
 * pass it to ws_bus_subscribe()/ws_bus_receive() — never touch its fields.
 * Its size is fixed at compile time by WS_BUS_MAX_QUEUE_DEPTH/WS_BUS_MAX_PAYLOAD.
 */
typedef struct {
    const char *filter_type;                  /**< Subscription filter (NULL = all types). */
    uint16_t depth;                           /**< Configured ring depth. */
    uint16_t payload_size;                    /**< Configured payload bytes per slot. */
    ws_overflow_t overflow;                   /**< Declared overflow policy. */
    bool attached;                            /**< True once subscribed. */
    uint16_t head;                            /**< Ring head index. */
    uint16_t count;                           /**< Messages currently queued. */
    volatile bool pending_work;               /**< True while ISR-deferred work waits. */
    ws_bus_queue_entry_t entries[WS_BUS_MAX_QUEUE_DEPTH]; /**< Static slot storage. */
} ws_queue_t;

/* ---------------------------------------------------------------------------
 * Bus instance and configuration.
 * --------------------------------------------------------------------------- */

/**
 * @brief Immutable bus configuration (define as const with designated
 *        initializers; conventionally named k_<name>_cfg).
 */
typedef struct {
    uint16_t max_subscribers;       /**< 1 .. WS_BUS_MAX_SUBSCRIBERS. */
    uint16_t queue_depth;           /**< 1 .. WS_BUS_MAX_QUEUE_DEPTH (per queue). */
    uint16_t payload_size;          /**< 1 .. WS_BUS_MAX_PAYLOAD (bytes copied per message). */
    ws_overflow_t overflow;         /**< Declared overflow policy for every queue. */
    uint32_t (*now_us)(void);       /**< Injected time source, ISR-safe, µs since boot. */
} ws_bus_cfg_t;

/**
 * @brief Caller-allocated, statically-allocated bus instance.
 *
 * All members are LIBRARY-INTERNAL; initialise with ws_bus_init() first.
 */
typedef struct {
    const ws_bus_cfg_t *cfg;                          /**< Config in force (not copied). */
    uint32_t next_correlation_id;                     /**< Next id from ws_bus_next_correlation(). */
    uint16_t subscriber_count;                        /**< Subscribed queues. */
    bool initialized;                                 /**< True after ws_bus_init(). */
    ws_queue_t *subscribers[WS_BUS_MAX_SUBSCRIBERS];  /**< Static subscriber table. */
} ws_bus_t;

/* ---------------------------------------------------------------------------
 * Lifecycle.
 * --------------------------------------------------------------------------- */

/**
 * @brief Initialise a statically-allocated bus from a const config.
 *
 * The config is validated (ranges above, non-NULL time source, known overflow
 * policy) and retained by pointer — it must outlive the bus (static storage).
 *
 * @return WS_BUS_OK or WS_BUS_BAD_CONFIG.
 */
ws_bus_error_t ws_bus_init(ws_bus_t *bus, const ws_bus_cfg_t *cfg);

/**
 * @brief Attach a caller-allocated inbound queue as a subscription.
 *
 * @param bus       Initialised bus.
 * @param type      Message type to receive, or NULL to receive ALL types.
 *                  Type matching compares the static strings by content.
 * @param out_queue Zero-initialised, statically-allocated queue handle;
 *                  provisioned from the bus config (depth, payload_size,
 *                  overflow policy) and owned by the caller's storage.
 *
 * @return WS_BUS_OK, WS_BUS_BAD_CONFIG (NULL/uninitialised arguments),
 *         WS_BUS_FULL (subscriber table full), or WS_BUS_NO_SLOT (queue
 *         already subscribed).
 */
ws_bus_error_t ws_bus_subscribe(ws_bus_t *bus, const char *type, ws_queue_t *out_queue);

/* ---------------------------------------------------------------------------
 * Publishing.
 * --------------------------------------------------------------------------- */

/**
 * @brief Broadcast a message to every matching subscription (thread context).
 *
 * The header is copied by value and its timestamp_us is STAMPED from the
 * injected time source. The payload is copied by value: exactly
 * cfg->payload_size bytes are read from @p payload (pass NULL for a
 * payload-free message) and memcpy'd into each matching queue slot — the
 * caller's buffer is never retained.
 *
 * Per-queue overflow policy applies independently: DROP_* queues drop
 * silently, a full WS_OVERFLOW_REJECT queue refuses the message.
 *
 * @return WS_BUS_OK (also when DROP_* queues dropped the message), or
 *         WS_BUS_REJECTED when at least one matching WS_OVERFLOW_REJECT
 *         queue was full (that queue did not receive the message; other
 *         queues still did). WS_BUS_BAD_CONFIG for NULL/uninitialised input.
 */
ws_bus_error_t ws_bus_publish(ws_bus_t *bus, const ws_msg_header_t *header,
                              const void *payload);

/**
 * @brief Enqueue-only publish from interrupt context (ISR-safe entry point).
 *
 * Identical copy semantics to ws_bus_publish(), but the message is enqueued
 * as DEFERRED: it is physically in the queue yet NOT visible to
 * ws_bus_receive() until ws_bus_dispatch() runs. This models "enqueue and
 * defer" — no subscriber-side work of any kind runs in interrupt context
 * (the library invokes no handlers at all; dispatch performs bookkeeping
 * only). The injected time source is called from ISR context here, so it
 * must be ISR-safe.
 *
 * @return Same codes as ws_bus_publish().
 */
ws_bus_error_t ws_bus_publish_from_isr(ws_bus_t *bus, const ws_msg_header_t *header,
                                       const void *payload);

/**
 * @brief Drain ISR deferrals: promote every deferred message to visible.
 *
 * Call from thread/task context (e.g. the start of the subscriber loop),
 * before ws_bus_receive(). Bookkeeping only — no handlers run here either;
 * the caller does the work when it receives the messages.
 *
 * @return WS_BUS_OK when at least one deferred message was promoted,
 *         WS_BUS_EMPTY when there was no pending work,
 *         WS_BUS_BAD_CONFIG for NULL/uninitialised input.
 */
ws_bus_error_t ws_bus_dispatch(ws_bus_t *bus);

/* ---------------------------------------------------------------------------
 * Receiving.
 * --------------------------------------------------------------------------- */

/**
 * @brief Pop the next message (header + payload copy) from a caller queue.
 *
 * Delivery is strict FIFO: when the OLDEST queued message is still
 * ISR-deferred (not yet promoted by ws_bus_dispatch()) this returns
 * WS_BUS_EMPTY rather than skipping it — nothing is delivered across a
 * deferral.
 *
 * @param out Receives a by-value copy of the header and payload bytes.
 * @return WS_BUS_OK, WS_BUS_EMPTY (nothing pending), or WS_BUS_BAD_CONFIG.
 */
ws_bus_error_t ws_bus_receive(ws_queue_t *queue, ws_msg_slot_t *out);

/* ---------------------------------------------------------------------------
 * Correlation (request/response over the bus).
 * --------------------------------------------------------------------------- */

/**
 * @brief Allocate the next correlation id (monotonic, never 0; wraps and
 *        skips 0). Stamp it into a response header's correlation_id to link
 *        the response to its request.
 *
 * @return A non-zero correlation id (0 only for a NULL bus).
 */
uint32_t ws_bus_next_correlation(ws_bus_t *bus);

/**
 * @brief True when @p response carries the given request correlation id.
 *
 * Both ids must be equal AND non-zero (0 means "none" and never matches).
 */
bool ws_bus_correlation_matches(const ws_msg_header_t *response,
                                uint32_t request_correlation_id);

#ifdef __cplusplus
}
#endif

#endif /* WS_BUS_H */
