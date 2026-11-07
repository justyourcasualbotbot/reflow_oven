# ws-bus-embedded-c

Pub/sub message bus for embedded C firmware — the `ws-bus` base library
(standalone workshop copy). C17, zero dependencies, no dynamic allocation.

The systems in this firmware family never call each other directly; they
communicate over this bus with two message flavours riding the same
primitive:

- **EVENTS** — broadcast, past-tense, informational (`"temp.updated"`).
- **COMMANDS** — directed, imperative, exactly one handler (`"fan.set_rpm"`).

Request/response is a pattern over the bus: a response event carries the
request's **correlation id** and the caller matches it.

## Design rules (load-bearing)

| Rule | Consequence |
| --- | --- |
| **No dynamic allocation, ever** | Queues, slots, subscriber tables and bus instances are caller-allocated static storage at planned sizes; the library never grows anything. |
| **ISR-safe publish** | `ws_bus_publish_from_isr()` enqueues and defers; it never runs subscriber-side work in interrupt context. |
| **Bounded queues, declared overflow policy** | Every queue says what happens when it is full — no surprises at runtime. |
| **Copy by value** | Header + payload bytes are memcpy'd into the queue slot; the library never retains a pointer to caller memory. |
| **Injected time source** | `ws_bus_cfg_t::now_us` supplies timestamps; the timebase library lands later. Nothing here reads a hardware clock. |
| **Typed errors** | `ws_bus_err_t` / `ws_bus_error_t`, `WS_BUS_OK = 0`, static string literals only (`ws_bus_err_str()`). |

## Quick start

```c
#include <ws/bus/bus.h>

static uint32_t my_now_us(void);           /* your timebase (ISR-safe) */

/* 1. Configure + initialise the bus (const table, designated initializers). */
static const ws_bus_cfg_t k_app_cfg = {
    .max_subscribers = 4,
    .queue_depth     = 8,
    .payload_size    = sizeof(int32_t),
    .overflow        = WS_OVERFLOW_DROP_OLDEST,
    .now_us          = my_now_us,
};

static ws_bus_t g_bus;

void app_bus_init(void)
{
    (void)ws_bus_init(&g_bus, &k_app_cfg);
}

/* 2. Subscribe: a static inbound queue per subscriber ("temperature" system,
      wants only "temp.updated"; NULL = all types). */
static ws_queue_t g_temp_queue;            /* zero-initialised static storage */

void temp_system_init(void)
{
    (void)ws_bus_subscribe(&g_bus, "temp.updated", &g_temp_queue);
}

/* 3. Publish: header + payload copied by value; timestamp is stamped. */
void heater_publish_temp(int32_t temp_millidegC)
{
    const ws_msg_header_t hdr = {
        .type             = "temp.updated",
        .source           = "heater",
        .timestamp_us     = 0,             /* stamped by the bus at publish */
        .correlation_id   = 0,
        .expects_response = false,
    };
    (void)ws_bus_publish(&g_bus, &hdr, &temp_millidegC);
}

/* 4. Receive: pop the next message (header + payload copy) and act on it. */
void temp_system_poll(void)
{
    ws_msg_slot_t msg;
    while (ws_bus_receive(&g_temp_queue, &msg) == WS_BUS_OK) {
        int32_t temp_millidegC;
        if (msg.payload_len == sizeof temp_millidegC) {
            (void)memcpy(&temp_millidegC, msg.payload, sizeof temp_millidegC);
            /* ... use it ... */
        }
    }
}
```

### ISR publishing

```c
void ADC_IRQHandler(void)
{
    int32_t sample = read_sample();
    (void)ws_bus_publish_from_isr(&g_bus, &hdr, &sample);
    /* Nothing else: the message is ENQUEUED AND DEFERRED. No handler,
       no dispatch, no subscriber code runs in interrupt context. */
}

void temp_system_poll(void)               /* thread/task context */
{
    ws_msg_slot_t msg;
    (void)ws_bus_dispatch(&g_bus);        /* drain ISR deferrals (bookkeeping) */
    while (ws_bus_receive(&g_temp_queue, &msg) == WS_BUS_OK) {
        /* ... do the actual work here ... */
    }
}
```

### Request/response (correlation)

```c
uint32_t id = ws_bus_next_correlation(&g_bus);   /* non-zero, monotonic */

ws_msg_header_t req = {
    .type = "fan.set_rpm", .source = "control", .correlation_id = id,
    .expects_response = true,
};
ws_bus_publish(&g_bus, &req, &rpm);

/* Later, on the response event: */
if (ws_bus_correlation_matches(&response_msg.header, id)) {
    /* this is OUR response */
}
```

## API reference

All declarations live in `<ws/bus/bus.h>`. All functions return
`ws_bus_error_t` unless noted.

| Function | Summary |
| --- | --- |
| `ws_bus_error_t ws_bus_init(ws_bus_t *bus, const ws_bus_cfg_t *cfg)` | Initialise a static bus from a const config (validated; config retained by pointer, must outlive the bus). |
| `ws_bus_error_t ws_bus_subscribe(ws_bus_t *bus, const char *type, ws_queue_t *out_queue)` | Attach a caller-allocated static inbound queue. `type == NULL` subscribes to ALL types (string match by content). The queue inherits the bus's depth / payload_size / overflow policy. |
| `ws_bus_error_t ws_bus_publish(ws_bus_t *bus, const ws_msg_header_t *header, const void *payload)` | Broadcast to every matching subscription (thread context). Stamps `timestamp_us`; copies `payload_size` bytes (or none when `payload == NULL`) by value into each matching queue, applying each queue's overflow policy. |
| `ws_bus_error_t ws_bus_publish_from_isr(ws_bus_t *bus, const ws_msg_header_t *header, const void *payload)` | ISR-safe variant: same copy semantics, but the message is enqueued **deferred** — invisible to `ws_bus_receive()` until `ws_bus_dispatch()`. |
| `ws_bus_error_t ws_bus_dispatch(ws_bus_t *bus)` | Promote deferred (ISR-enqueued) messages to visible. Bookkeeping only — no handlers run. `WS_BUS_OK` when something was promoted, `WS_BUS_EMPTY` otherwise. |
| `ws_bus_error_t ws_bus_receive(ws_queue_t *queue, ws_msg_slot_t *out)` | Pop the next message copy (header + payload). Strict FIFO: a deferred oldest message blocks delivery (`WS_BUS_EMPTY`) until dispatched. |
| `uint32_t ws_bus_next_correlation(ws_bus_t *bus)` | Next correlation id — monotonic, never 0 (wraps, skipping 0). `0` only for a NULL bus. |
| `bool ws_bus_correlation_matches(const ws_msg_header_t *response, uint32_t request_correlation_id)` | True when the ids are equal **and** non-zero (0 means "none" and never matches). |
| `const ws_msg_header_t *ws_msg_slot_header(const ws_msg_slot_t *slot)` | Const header view of a received slot. |
| `const void *ws_msg_slot_payload(const ws_msg_slot_t *slot, uint16_t *out_len)` | Const payload view (+ optional length); NULL when the message carries no payload. |
| `const char *ws_bus_err_str(ws_bus_error_t err)` | Static, human-readable error string (never NULL). |

### Types

```c
typedef struct {
    const char *type;           /* message type name, static string       */
    const char *source;         /* publishing system, static string / NULL*/
    uint64_t timestamp_us;      /* µs since boot; stamped at publish      */
    uint32_t correlation_id;    /* 0 = none                               */
    bool expects_response;      /* publisher asks for a correlated reply  */
} ws_msg_header_t;

typedef struct {
    ws_msg_header_t header;
    uint16_t payload_len;                   /* meaningful payload bytes   */
    uint8_t  payload[WS_BUS_MAX_PAYLOAD];   /* opaque bytes, copied       */
} ws_msg_slot_t;

typedef enum {
    WS_OVERFLOW_DROP_OLDEST,   /* full queue evicts its oldest message    */
    WS_OVERFLOW_DROP_NEWEST,   /* full queue discards the arrival         */
    WS_OVERFLOW_REJECT,        /* full queue refuses; publish -> REJECTED */
} ws_overflow_t;

typedef struct {
    uint16_t max_subscribers;              /* 1 .. WS_BUS_MAX_SUBSCRIBERS */
    uint16_t queue_depth;                  /* 1 .. WS_BUS_MAX_QUEUE_DEPTH */
    uint16_t payload_size;                 /* 1 .. WS_BUS_MAX_PAYLOAD     */
    ws_overflow_t overflow;                /* declared policy, all queues */
    uint32_t (*now_us)(void);              /* injected, ISR-safe timebase */
} ws_bus_cfg_t;
```

`ws_bus_t` and `ws_queue_t` are caller-allocated instances whose members are
library-internal: allocate them statically, zero-initialise `ws_queue_t`
before subscribing, and never touch their fields.

### Errors

| Code | Meaning |
| --- | --- |
| `WS_BUS_OK = 0` | Success — also when a `DROP_*` policy dropped a message (declared behaviour, not a failure). |
| `WS_BUS_BAD_CONFIG` | NULL argument, uninitialised bus/queue, or a config value out of range (e.g. `queue_depth == 0`). |
| `WS_BUS_FULL` | The bus subscriber table is full (`max_subscribers` reached). |
| `WS_BUS_REJECTED` | At least one matching `WS_OVERFLOW_REJECT` queue was full; that queue did not receive the message (other queues still did). |
| `WS_BUS_EMPTY` | Nothing to receive / nothing to dispatch. |
| `WS_BUS_NO_SLOT` | The queue handle cannot be used: already subscribed, or its config exceeds the compile-time maxima. |

## Configuration reference

Config tables are `const` with designated initializers, conventionally named
`k_<name>_cfg` (see `tests/bus_test.c`). The config is **retained by
pointer** — keep it in static storage.

Compile-time maxima (override with `-D` to shrink RAM):

| Macro | Default | Bounds |
| --- | --- | --- |
| `WS_BUS_MAX_SUBSCRIBERS` | `8` | `max_subscribers` |
| `WS_BUS_MAX_QUEUE_DEPTH` | `16` | `queue_depth` (per queue) |
| `WS_BUS_MAX_PAYLOAD` | `64` | `payload_size` (bytes per message) |

Optional critical-section hooks (no-ops by default; define to your
platform's brief interrupt-mask pair if a queue has several producers):

```c
-DWS_BUS_ENTER_CRITICAL()='__disable_irq()'
-DWS_BUS_EXIT_CRITICAL()='__enable_irq()'
```

(or `#define` them before including `<ws/bus/bus.h>`).

## Quirks — read these

- **Static-only allocation.** No `malloc`, ever. The queue depth and payload
  size are fixed at subscribe time from the bus config and bounded at compile
  time by the `WS_BUS_MAX_*` macros. A `ws_queue_t` is roughly
  `WS_BUS_MAX_QUEUE_DEPTH * (header + WS_BUS_MAX_PAYLOAD)` bytes — size your
  maxima for the MCU's RAM.
- **ISR rule: `ws_bus_publish_from_isr` never runs handlers.** It copies the
  message into queue slots and sets a pending-work flag — that is all.
  `ws_bus_dispatch()` (thread/task context) only promotes deferred messages
  to visible; the real work happens where you call `ws_bus_receive()`. There
  are no callbacks in this library at all.
- **Deferral is strict FIFO.** An ISR-enqueued message at the head of a queue
  blocks delivery of everything behind it until `ws_bus_dispatch()` runs —
  messages are never reordered across a deferral.
- **Payload is copied by value.** `ws_bus_publish()` reads exactly
  `cfg->payload_size` bytes from `payload` (pass `NULL` for a header-only
  message) and memcpy's them into each matching queue. The caller's buffer is
  never retained and may die right after the call. Receivers memcpy the bytes
  out into their own structs — treat the payload as opaque.
- **Timestamps come from the injected time source.** `header.timestamp_us` is
  always overwritten at publish time with `(uint64_t)cfg->now_us()`. The
  injected function is called from ISR context by
  `ws_bus_publish_from_isr()`, so it must be ISR-safe. Note it returns
  `uint32_t` µs (~71 min wrap) widened to `uint64_t` — unwrapping across the
  wrap is the timebase lib's job.
- **Type strings are static and matched by content** (`strcmp`), never by
  pointer identity — the type name lives in flash/rodata, is never copied,
  and must outlive the bus.
- **Overflow policy is declared once** in `ws_bus_cfg_t` and inherited by
  every queue at subscribe; per-queue policies are applied independently at
  publish (one full REJECT queue does not stop delivery to the others).
- **Concurrency contract.** Each queue is single-producer/single-consumer
  disciplined. If an ISR and a task may both publish to the *same* queue,
  define the critical-section hooks. `ws_bus_receive()`/`ws_bus_dispatch()`
  are thread-context calls.

## Building and testing

Standalone CMake project (C17, `-Wall -Wextra -Werror`):

```sh
cmake -S . -B build && cmake --build build && ctest --test-dir build --output-on-failure
```

`bus_test` is a plain assert-style standalone test (no framework, no
allocation) covering subscribe/receive round-trips, type filtering, all three
overflow policies, ISR deferral semantics, correlation ids, and config
validation. It prints one summary line:

```
bus_test: 158 checks, 0 failures: PASS
```

## Status

Workshop copy under `libs/base/`. Promotion to the shared `ws-base-libs`
repository is a separate follow-up — currently **blocked on org creation**.
