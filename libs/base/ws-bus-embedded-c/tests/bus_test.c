/**
 * @file bus_test.c
 * @brief Standalone assert-style tests for ws-bus-embedded-c (zero deps).
 *
 * Plain C17 + <stdio.h>/<string.h> only: no test framework, no allocation.
 * A deterministic injected fake time source makes timestamps checkable.
 * Prints ONE summary line on stdout; failures are detailed on stderr and the
 * process exits non-zero when any check failed.
 */
#include <stdio.h>
#include <string.h>

#include <ws/bus/bus.h>

/* ---------------------------------------------------------------------------
 * Minimal check harness.
 * --------------------------------------------------------------------------- */
static int g_checks;
static int g_failures;

#define CHECK(cond)                                                          \
    do {                                                                     \
        g_checks++;                                                          \
        if (!(cond)) {                                                       \
            g_failures++;                                                    \
            (void)fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__,    \
                          #cond);                                            \
        }                                                                    \
    } while (0)

#define CHECK_ERR(expr, want)                                                \
    do {                                                                     \
        ws_bus_error_t got_ = (expr);                                        \
        g_checks++;                                                          \
        if (got_ != (want)) {                                                \
            g_failures++;                                                    \
            (void)fprintf(stderr,                                            \
                          "FAIL %s:%d: %s -> got %d (%s), want %d (%s)\n",   \
                          __FILE__, __LINE__, #expr, (int)got_,              \
                          ws_bus_err_str(got_), (int)(want),                 \
                          ws_bus_err_str(want));                             \
        }                                                                    \
    } while (0)

/* ---------------------------------------------------------------------------
 * Deterministic fake time source (the injected now_us seam).
 * Each call advances by 10 us, so stamped timestamps are predictable.
 * --------------------------------------------------------------------------- */
static uint32_t g_fake_now_us;

static uint32_t fake_time_source(void)
{
    g_fake_now_us += 10u;
    return g_fake_now_us;
}

/* ---------------------------------------------------------------------------
 * Config tables — const, designated initializers, k_<name>_cfg naming.
 * --------------------------------------------------------------------------- */
static const ws_bus_cfg_t k_basic_cfg = {
    .max_subscribers = 4u,
    .queue_depth = 4u,
    .payload_size = 8u,
    .overflow = WS_OVERFLOW_DROP_OLDEST,
    .now_us = fake_time_source,
};

static const ws_bus_cfg_t k_small_cfg = {
    .max_subscribers = 2u,
    .queue_depth = 2u,
    .payload_size = 4u,
    .overflow = WS_OVERFLOW_DROP_OLDEST,
    .now_us = fake_time_source,
};

static const ws_bus_cfg_t k_drop_newest_cfg = {
    .max_subscribers = 2u,
    .queue_depth = 2u,
    .payload_size = 4u,
    .overflow = WS_OVERFLOW_DROP_NEWEST,
    .now_us = fake_time_source,
};

static const ws_bus_cfg_t k_reject_cfg = {
    .max_subscribers = 2u,
    .queue_depth = 2u,
    .payload_size = 4u,
    .overflow = WS_OVERFLOW_REJECT,
    .now_us = fake_time_source,
};

static const ws_bus_cfg_t k_two_subs_cfg = {
    .max_subscribers = 2u,
    .queue_depth = 4u,
    .payload_size = 4u,
    .overflow = WS_OVERFLOW_DROP_OLDEST,
    .now_us = fake_time_source,
};

static const ws_bus_cfg_t k_no_time_cfg = {
    .max_subscribers = 4u,
    .queue_depth = 4u,
    .payload_size = 8u,
    .overflow = WS_OVERFLOW_DROP_OLDEST,
    .now_us = NULL,
};

static const ws_bus_cfg_t k_depth0_cfg = {
    .max_subscribers = 4u,
    .queue_depth = 0u,
    .payload_size = 8u,
    .overflow = WS_OVERFLOW_DROP_OLDEST,
    .now_us = fake_time_source,
};

static const ws_bus_cfg_t k_depth_big_cfg = {
    .max_subscribers = 4u,
    .queue_depth = (uint16_t)(WS_BUS_MAX_QUEUE_DEPTH + 1u),
    .payload_size = 8u,
    .overflow = WS_OVERFLOW_DROP_OLDEST,
    .now_us = fake_time_source,
};

static const ws_bus_cfg_t k_payload0_cfg = {
    .max_subscribers = 4u,
    .queue_depth = 4u,
    .payload_size = 0u,
    .overflow = WS_OVERFLOW_DROP_OLDEST,
    .now_us = fake_time_source,
};

static const ws_bus_cfg_t k_payload_big_cfg = {
    .max_subscribers = 4u,
    .queue_depth = 4u,
    .payload_size = (uint16_t)(WS_BUS_MAX_PAYLOAD + 1u),
    .overflow = WS_OVERFLOW_DROP_OLDEST,
    .now_us = fake_time_source,
};

static const ws_bus_cfg_t k_subs0_cfg = {
    .max_subscribers = 0u,
    .queue_depth = 4u,
    .payload_size = 8u,
    .overflow = WS_OVERFLOW_DROP_OLDEST,
    .now_us = fake_time_source,
};

static const ws_bus_cfg_t k_subs_big_cfg = {
    .max_subscribers = (uint16_t)(WS_BUS_MAX_SUBSCRIBERS + 1u),
    .queue_depth = 4u,
    .payload_size = 8u,
    .overflow = WS_OVERFLOW_DROP_OLDEST,
    .now_us = fake_time_source,
};

static const ws_bus_cfg_t k_bad_overflow_cfg = {
    .max_subscribers = 4u,
    .queue_depth = 4u,
    .payload_size = 8u,
    .overflow = (ws_overflow_t)99,
    .now_us = fake_time_source,
};

/* ---------------------------------------------------------------------------
 * Helpers.
 * --------------------------------------------------------------------------- */

/** Build a test header (caller keeps it in a named variable before publishing). */
static ws_msg_header_t make_header(const char *type, uint32_t correlation_id,
                                   bool expects_response)
{
    ws_msg_header_t header;
    header.type = type;
    header.source = "test.src";
    header.timestamp_us = 0u;
    header.correlation_id = correlation_id;
    header.expects_response = expects_response;
    return header;
}

/** Zero a caller-allocated queue before subscribing (API contract). */
static void queue_reset(ws_queue_t *queue)
{
    (void)memset(queue, 0, sizeof(*queue));
}

/** Fill a payload buffer with a recognisable pattern in byte 0. */
static void payload_mark(uint8_t *payload, uint16_t size, uint8_t marker)
{
    (void)memset(payload, 0, size);
    payload[0] = marker;
}

/* ---------------------------------------------------------------------------
 * Tests.
 * --------------------------------------------------------------------------- */

static void test_bad_config(void)
{
    ws_bus_t bus;

    CHECK_ERR(ws_bus_init(NULL, &k_basic_cfg), WS_BUS_BAD_CONFIG);
    CHECK_ERR(ws_bus_init(&bus, NULL), WS_BUS_BAD_CONFIG);
    CHECK_ERR(ws_bus_init(&bus, &k_no_time_cfg), WS_BUS_BAD_CONFIG);
    CHECK_ERR(ws_bus_init(&bus, &k_depth0_cfg), WS_BUS_BAD_CONFIG);
    CHECK_ERR(ws_bus_init(&bus, &k_depth_big_cfg), WS_BUS_BAD_CONFIG);
    CHECK_ERR(ws_bus_init(&bus, &k_payload0_cfg), WS_BUS_BAD_CONFIG);
    CHECK_ERR(ws_bus_init(&bus, &k_payload_big_cfg), WS_BUS_BAD_CONFIG);
    CHECK_ERR(ws_bus_init(&bus, &k_subs0_cfg), WS_BUS_BAD_CONFIG);
    CHECK_ERR(ws_bus_init(&bus, &k_subs_big_cfg), WS_BUS_BAD_CONFIG);
    CHECK_ERR(ws_bus_init(&bus, &k_bad_overflow_cfg), WS_BUS_BAD_CONFIG);
    CHECK(!bus.initialized); /* failed init leaves the bus unusable */

    CHECK_ERR(ws_bus_init(&bus, &k_basic_cfg), WS_BUS_OK);
    CHECK(bus.initialized);
}

static void test_subscribe_receive_roundtrip(void)
{
    ws_bus_t bus;
    ws_queue_t queue;
    ws_msg_slot_t slot;
    ws_msg_header_t header;
    uint8_t payload[8] = { 0x10, 0x11, 0x12, 0x13, 0x14, 0x15, 0x16, 0x17 };
    const void *view;
    uint16_t len;
    uint64_t expected_ts;

    queue_reset(&queue);
    CHECK_ERR(ws_bus_init(&bus, &k_basic_cfg), WS_BUS_OK);
    CHECK_ERR(ws_bus_subscribe(&bus, "temp.updated", &queue), WS_BUS_OK);

    /* Nothing pending yet. */
    CHECK_ERR(ws_bus_receive(&queue, &slot), WS_BUS_EMPTY);

    header = make_header("temp.updated", 7u, true);
    CHECK_ERR(ws_bus_publish(&bus, &header, payload), WS_BUS_OK);
    expected_ts = (uint64_t)g_fake_now_us; /* fake time stamped at publish */

    CHECK_ERR(ws_bus_receive(&queue, &slot), WS_BUS_OK);
    CHECK(slot.header.type != NULL &&
          strcmp(slot.header.type, "temp.updated") == 0);
    CHECK(slot.header.source != NULL &&
          strcmp(slot.header.source, "test.src") == 0);
    CHECK(slot.header.timestamp_us == expected_ts);
    CHECK(slot.header.correlation_id == 7u);
    CHECK(slot.header.expects_response);
    CHECK(slot.payload_len == k_basic_cfg.payload_size);
    CHECK(memcmp(slot.payload, payload, k_basic_cfg.payload_size) == 0);

    /* Const views. */
    CHECK(ws_msg_slot_header(&slot) == &slot.header);
    view = ws_msg_slot_payload(&slot, &len);
    CHECK(view == (const void *)slot.payload);
    CHECK(len == k_basic_cfg.payload_size);
    len = 999u;
    CHECK(ws_msg_slot_payload(&slot, &len) != NULL); /* out_len optional */
    CHECK(len == k_basic_cfg.payload_size);
    CHECK(ws_msg_slot_header(NULL) == NULL);
    CHECK(ws_msg_slot_payload(NULL, &len) == NULL);
    CHECK(len == 0u);

    CHECK_ERR(ws_bus_receive(&queue, &slot), WS_BUS_EMPTY); /* drained */

    /* NULL payload: header-only message, zero payload length. */
    header = make_header("temp.updated", 0u, false);
    CHECK_ERR(ws_bus_publish(&bus, &header, NULL), WS_BUS_OK);
    CHECK_ERR(ws_bus_receive(&queue, &slot), WS_BUS_OK);
    CHECK(slot.payload_len == 0u);
    CHECK(ws_msg_slot_payload(&slot, &len) == NULL);
    CHECK(len == 0u);
    CHECK(!slot.header.expects_response);
}

static void test_type_filtering(void)
{
    ws_bus_t bus;
    ws_queue_t q_all;
    ws_queue_t q_temp;
    ws_msg_slot_t slot;
    ws_msg_header_t header;

    queue_reset(&q_all);
    queue_reset(&q_temp);
    CHECK_ERR(ws_bus_init(&bus, &k_basic_cfg), WS_BUS_OK);
    CHECK_ERR(ws_bus_subscribe(&bus, NULL, &q_all), WS_BUS_OK);        /* all */
    CHECK_ERR(ws_bus_subscribe(&bus, "temp.updated", &q_temp), WS_BUS_OK);

    /* Matching type: both subscribers receive. */
    header = make_header("temp.updated", 0u, false);
    CHECK_ERR(ws_bus_publish(&bus, &header, NULL), WS_BUS_OK);
    CHECK_ERR(ws_bus_receive(&q_temp, &slot), WS_BUS_OK);
    CHECK(strcmp(slot.header.type, "temp.updated") == 0);
    CHECK_ERR(ws_bus_receive(&q_all, &slot), WS_BUS_OK);
    CHECK(strcmp(slot.header.type, "temp.updated") == 0);

    /* Non-matching type: only the wildcard subscriber receives. */
    header = make_header("fan.tach", 0u, false);
    CHECK_ERR(ws_bus_publish(&bus, &header, NULL), WS_BUS_OK);
    CHECK_ERR(ws_bus_receive(&q_temp, &slot), WS_BUS_EMPTY);
    CHECK_ERR(ws_bus_receive(&q_all, &slot), WS_BUS_OK);
    CHECK(strcmp(slot.header.type, "fan.tach") == 0);
    CHECK_ERR(ws_bus_receive(&q_all, &slot), WS_BUS_EMPTY);
}

static void test_overflow_drop_oldest(void)
{
    ws_bus_t bus;
    ws_queue_t queue;
    ws_msg_slot_t slot;
    ws_msg_header_t header;
    uint8_t payload[4];

    queue_reset(&queue);
    CHECK_ERR(ws_bus_init(&bus, &k_small_cfg), WS_BUS_OK); /* depth 2 */
    CHECK_ERR(ws_bus_subscribe(&bus, NULL, &queue), WS_BUS_OK);

    header = make_header("evt", 0u, false);
    payload_mark(payload, sizeof(payload), 1u);
    CHECK_ERR(ws_bus_publish(&bus, &header, payload), WS_BUS_OK);
    payload_mark(payload, sizeof(payload), 2u);
    CHECK_ERR(ws_bus_publish(&bus, &header, payload), WS_BUS_OK);
    /* Queue full: the OLDEST (1) is dropped; a drop is not an error. */
    payload_mark(payload, sizeof(payload), 3u);
    CHECK_ERR(ws_bus_publish(&bus, &header, payload), WS_BUS_OK);

    CHECK_ERR(ws_bus_receive(&queue, &slot), WS_BUS_OK);
    CHECK(slot.payload[0] == 2u);
    CHECK_ERR(ws_bus_receive(&queue, &slot), WS_BUS_OK);
    CHECK(slot.payload[0] == 3u);
    CHECK_ERR(ws_bus_receive(&queue, &slot), WS_BUS_EMPTY);
}

static void test_overflow_drop_newest(void)
{
    ws_bus_t bus;
    ws_queue_t queue;
    ws_msg_slot_t slot;
    ws_msg_header_t header;
    uint8_t payload[4];

    queue_reset(&queue);
    CHECK_ERR(ws_bus_init(&bus, &k_drop_newest_cfg), WS_BUS_OK); /* depth 2 */
    CHECK_ERR(ws_bus_subscribe(&bus, NULL, &queue), WS_BUS_OK);

    header = make_header("evt", 0u, false);
    payload_mark(payload, sizeof(payload), 1u);
    CHECK_ERR(ws_bus_publish(&bus, &header, payload), WS_BUS_OK);
    payload_mark(payload, sizeof(payload), 2u);
    CHECK_ERR(ws_bus_publish(&bus, &header, payload), WS_BUS_OK);
    /* Queue full: the NEWEST (3) is dropped; a drop is not an error. */
    payload_mark(payload, sizeof(payload), 3u);
    CHECK_ERR(ws_bus_publish(&bus, &header, payload), WS_BUS_OK);

    CHECK_ERR(ws_bus_receive(&queue, &slot), WS_BUS_OK);
    CHECK(slot.payload[0] == 1u);
    CHECK_ERR(ws_bus_receive(&queue, &slot), WS_BUS_OK);
    CHECK(slot.payload[0] == 2u);
    CHECK_ERR(ws_bus_receive(&queue, &slot), WS_BUS_EMPTY);
}

static void test_overflow_reject(void)
{
    ws_bus_t bus;
    ws_queue_t q_all;
    ws_queue_t q_temp;
    ws_msg_slot_t slot;
    ws_msg_header_t header;
    uint8_t payload[4];

    queue_reset(&q_all);
    queue_reset(&q_temp);
    CHECK_ERR(ws_bus_init(&bus, &k_reject_cfg), WS_BUS_OK); /* depth 2 */
    CHECK_ERR(ws_bus_subscribe(&bus, NULL, &q_all), WS_BUS_OK);
    CHECK_ERR(ws_bus_subscribe(&bus, "temp.updated", &q_temp), WS_BUS_OK);

    header = make_header("temp.updated", 0u, false);
    payload_mark(payload, sizeof(payload), 1u);
    CHECK_ERR(ws_bus_publish(&bus, &header, payload), WS_BUS_OK);
    payload_mark(payload, sizeof(payload), 2u);
    CHECK_ERR(ws_bus_publish(&bus, &header, payload), WS_BUS_OK);

    /* Free exactly one slot in q_temp so only q_all is full. */
    CHECK_ERR(ws_bus_receive(&q_temp, &slot), WS_BUS_OK);
    CHECK(slot.payload[0] == 1u);

    /* q_all full -> REJECTED; q_temp still accepts (per-queue policy). */
    payload_mark(payload, sizeof(payload), 3u);
    CHECK_ERR(ws_bus_publish(&bus, &header, payload), WS_BUS_REJECTED);

    /* q_all kept its two oldest and refused the third. */
    CHECK_ERR(ws_bus_receive(&q_all, &slot), WS_BUS_OK);
    CHECK(slot.payload[0] == 1u);
    CHECK_ERR(ws_bus_receive(&q_all, &slot), WS_BUS_OK);
    CHECK(slot.payload[0] == 2u);
    CHECK_ERR(ws_bus_receive(&q_all, &slot), WS_BUS_EMPTY);

    /* q_temp saw 2 and the rejected-for-q_all-but-delivered 3. */
    CHECK_ERR(ws_bus_receive(&q_temp, &slot), WS_BUS_OK);
    CHECK(slot.payload[0] == 2u);
    CHECK_ERR(ws_bus_receive(&q_temp, &slot), WS_BUS_OK);
    CHECK(slot.payload[0] == 3u);
    CHECK_ERR(ws_bus_receive(&q_temp, &slot), WS_BUS_EMPTY);
}

static void test_isr_defers_until_dispatch(void)
{
    ws_bus_t bus;
    ws_queue_t queue;
    ws_msg_slot_t slot;
    ws_msg_header_t header;
    uint8_t payload[8];
    uint64_t expected_ts;

    queue_reset(&queue);
    CHECK_ERR(ws_bus_init(&bus, &k_basic_cfg), WS_BUS_OK);
    CHECK_ERR(ws_bus_subscribe(&bus, NULL, &queue), WS_BUS_OK);

    /* ISR publish: enqueued and stamped, but NOT delivered. */
    header = make_header("adc.sample", 42u, true);
    payload_mark(payload, sizeof(payload), 0xA5u);
    CHECK_ERR(ws_bus_publish_from_isr(&bus, &header, payload), WS_BUS_OK);
    expected_ts = (uint64_t)g_fake_now_us;
    CHECK_ERR(ws_bus_receive(&queue, &slot), WS_BUS_EMPTY); /* still deferred */

    /* Dispatch promotes the deferral (bookkeeping only). */
    CHECK_ERR(ws_bus_dispatch(&bus), WS_BUS_OK);
    CHECK_ERR(ws_bus_dispatch(&bus), WS_BUS_EMPTY); /* nothing pending now */

    CHECK_ERR(ws_bus_receive(&queue, &slot), WS_BUS_OK);
    CHECK(strcmp(slot.header.type, "adc.sample") == 0);
    CHECK(slot.header.correlation_id == 42u);
    CHECK(slot.header.expects_response);
    CHECK(slot.header.timestamp_us == expected_ts);
    CHECK(slot.payload_len == k_basic_cfg.payload_size);
    CHECK(slot.payload[0] == 0xA5u);
    CHECK_ERR(ws_bus_receive(&queue, &slot), WS_BUS_EMPTY);
}

static void test_isr_strict_fifo_across_deferral(void)
{
    ws_bus_t bus;
    ws_queue_t queue;
    ws_msg_slot_t slot;
    ws_msg_header_t header;
    uint8_t payload[8];

    queue_reset(&queue);
    CHECK_ERR(ws_bus_init(&bus, &k_basic_cfg), WS_BUS_OK);
    CHECK_ERR(ws_bus_subscribe(&bus, NULL, &queue), WS_BUS_OK);

    /* T1 (thread) -> I1 (ISR, deferred) -> T2 (thread). */
    header = make_header("evt", 0u, false);
    payload_mark(payload, sizeof(payload), 0x11u);
    CHECK_ERR(ws_bus_publish(&bus, &header, payload), WS_BUS_OK);
    payload_mark(payload, sizeof(payload), 0x22u);
    CHECK_ERR(ws_bus_publish_from_isr(&bus, &header, payload), WS_BUS_OK);
    payload_mark(payload, sizeof(payload), 0x33u);
    CHECK_ERR(ws_bus_publish(&bus, &header, payload), WS_BUS_OK);

    /* T1 is at the head and visible; I1 blocks T2 (strict FIFO). */
    CHECK_ERR(ws_bus_receive(&queue, &slot), WS_BUS_OK);
    CHECK(slot.payload[0] == 0x11u);
    CHECK_ERR(ws_bus_receive(&queue, &slot), WS_BUS_EMPTY);

    CHECK_ERR(ws_bus_dispatch(&bus), WS_BUS_OK);
    CHECK_ERR(ws_bus_receive(&queue, &slot), WS_BUS_OK);
    CHECK(slot.payload[0] == 0x22u);
    CHECK_ERR(ws_bus_receive(&queue, &slot), WS_BUS_OK);
    CHECK(slot.payload[0] == 0x33u);
    CHECK_ERR(ws_bus_receive(&queue, &slot), WS_BUS_EMPTY);
}

static void test_correlation(void)
{
    ws_bus_t bus;
    ws_queue_t queue;
    ws_msg_slot_t slot;
    ws_msg_header_t request;
    ws_msg_header_t response;
    ws_msg_header_t zero_hdr;
    uint32_t id1;
    uint32_t id2;

    queue_reset(&queue);
    CHECK_ERR(ws_bus_init(&bus, &k_basic_cfg), WS_BUS_OK);
    CHECK_ERR(ws_bus_subscribe(&bus, NULL, &queue), WS_BUS_OK);

    /* Stamping: monotonic, non-zero. */
    id1 = ws_bus_next_correlation(&bus);
    id2 = ws_bus_next_correlation(&bus);
    CHECK(id1 != 0u);
    CHECK(id2 != 0u);
    CHECK(id2 == id1 + 1u);
    CHECK(ws_bus_next_correlation(NULL) == 0u);

    /* Request/response pattern over the bus. */
    request = make_header("fan.set_rpm", id1, true);
    CHECK_ERR(ws_bus_publish(&bus, &request, NULL), WS_BUS_OK);
    CHECK_ERR(ws_bus_receive(&queue, &slot), WS_BUS_OK);

    response = make_header("fan.set_rpm.result", slot.header.correlation_id, false);
    CHECK_ERR(ws_bus_publish(&bus, &response, NULL), WS_BUS_OK);
    CHECK_ERR(ws_bus_receive(&queue, &slot), WS_BUS_OK);

    /* Matching: ids equal AND non-zero. */
    CHECK(ws_bus_correlation_matches(&slot.header, id1));
    CHECK(!ws_bus_correlation_matches(&slot.header, id2));
    CHECK(!ws_bus_correlation_matches(&slot.header, 0u));
    CHECK(!ws_bus_correlation_matches(NULL, id1));

    zero_hdr = make_header("evt", 0u, false);
    CHECK(!ws_bus_correlation_matches(&zero_hdr, 0u)); /* 0 = none, never matches */
}

static void test_subscribe_limits_and_bad_args(void)
{
    ws_bus_t bus;
    ws_bus_t uninit_bus;
    ws_queue_t q1;
    ws_queue_t q2;
    ws_queue_t q3;
    ws_queue_t unsubscribed;
    ws_msg_slot_t slot;
    ws_msg_header_t header;

    queue_reset(&q1);
    queue_reset(&q2);
    queue_reset(&q3);
    queue_reset(&unsubscribed);
    (void)memset(&uninit_bus, 0, sizeof(uninit_bus));

    CHECK_ERR(ws_bus_init(&bus, &k_two_subs_cfg), WS_BUS_OK);

    /* Subscriber table capacity. */
    CHECK_ERR(ws_bus_subscribe(&bus, "a", &q1), WS_BUS_OK);
    CHECK_ERR(ws_bus_subscribe(&bus, "b", &q2), WS_BUS_OK);
    CHECK_ERR(ws_bus_subscribe(&bus, "c", &q3), WS_BUS_FULL);

    /* One queue handle = one subscription slot. */
    CHECK_ERR(ws_bus_subscribe(&bus, "a", &q1), WS_BUS_NO_SLOT);

    /* NULL / uninitialised arguments. */
    CHECK_ERR(ws_bus_subscribe(&bus, "x", NULL), WS_BUS_BAD_CONFIG);
    CHECK_ERR(ws_bus_subscribe(NULL, "x", &q3), WS_BUS_BAD_CONFIG);
    CHECK_ERR(ws_bus_subscribe(&uninit_bus, "x", &q3), WS_BUS_BAD_CONFIG);
    CHECK_ERR(ws_bus_receive(&unsubscribed, &slot), WS_BUS_BAD_CONFIG);
    CHECK_ERR(ws_bus_receive(NULL, &slot), WS_BUS_BAD_CONFIG);
    CHECK_ERR(ws_bus_receive(&q1, NULL), WS_BUS_BAD_CONFIG);
    header = make_header("evt", 0u, false);
    CHECK_ERR(ws_bus_publish(NULL, &header, NULL), WS_BUS_BAD_CONFIG);
    CHECK_ERR(ws_bus_publish(&bus, NULL, NULL), WS_BUS_BAD_CONFIG);
    header = make_header(NULL, 0u, false);
    CHECK_ERR(ws_bus_publish(&bus, &header, NULL), WS_BUS_BAD_CONFIG);
    CHECK_ERR(ws_bus_publish_from_isr(NULL, &header, NULL), WS_BUS_BAD_CONFIG);
    CHECK_ERR(ws_bus_dispatch(NULL), WS_BUS_BAD_CONFIG);
    CHECK_ERR(ws_bus_dispatch(&uninit_bus), WS_BUS_BAD_CONFIG);

    /* Error strings are static and non-NULL for every code. */
    CHECK(ws_bus_err_str(WS_BUS_OK) != NULL);
    CHECK(ws_bus_err_str(WS_BUS_BAD_CONFIG) != NULL);
    CHECK(ws_bus_err_str(WS_BUS_FULL) != NULL);
    CHECK(ws_bus_err_str(WS_BUS_REJECTED) != NULL);
    CHECK(ws_bus_err_str(WS_BUS_EMPTY) != NULL);
    CHECK(ws_bus_err_str(WS_BUS_NO_SLOT) != NULL);
    CHECK(ws_bus_err_str((ws_bus_error_t)99) != NULL);
}

int main(void)
{
    test_bad_config();
    test_subscribe_receive_roundtrip();
    test_type_filtering();
    test_overflow_drop_oldest();
    test_overflow_drop_newest();
    test_overflow_reject();
    test_isr_defers_until_dispatch();
    test_isr_strict_fifo_across_deferral();
    test_correlation();
    test_subscribe_limits_and_bad_args();

    (void)printf("bus_test: %d checks, %d failures: %s\n", g_checks, g_failures,
                 (g_failures == 0) ? "PASS" : "FAIL");
    return (g_failures == 0) ? 0 : 1;
}
