/**
 * @file error_test.c
 * @brief Standalone host tests for ws-error-embedded-c (zero test-framework deps).
 *
 * Plain assert-style checks via the local CHECK() macro; any failed check is
 * reported on stderr and makes the process exit non-zero. A one-line summary
 * is printed at the end. Build and run through CTest, or compile directly:
 *   cc -std=c17 -Wall -Wextra -Werror -Iinclude tests/error_test.c src/error.c
 */
#include <ws/error/error.h>

#include <stdio.h>
#include <string.h>

static int s_checks = 0;
static int s_failures = 0;

/** Assert-style check: records failure, keeps going, exits non-zero at the end. */
#define CHECK(cond)                                                             \
    do {                                                                        \
        ++s_checks;                                                             \
        if (!(cond)) {                                                          \
            ++s_failures;                                                       \
            (void)fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__,       \
                          #cond);                                               \
        }                                                                       \
    } while (0)

/* Per-system code enum example: OK = 0 first, failure codes follow.
 * This is exactly how an owning system declares its catalog (README idiom). */
WS_ERROR_DECLARE(ws_widget_err_t, WS_WIDGET_OK,
                 WS_WIDGET_BAD_CONFIG, WS_WIDGET_TIMEOUT);

static void test_severity_classes(void)
{
    /* Three fixed, distinct classes, in the documented order. */
    CHECK(WS_SEVERITY_RECOVERABLE != WS_SEVERITY_DEGRADED);
    CHECK(WS_SEVERITY_DEGRADED != WS_SEVERITY_FATAL);
    CHECK(WS_SEVERITY_RECOVERABLE != WS_SEVERITY_FATAL);
    CHECK(WS_SEVERITY_RECOVERABLE == 0);
    CHECK(WS_SEVERITY_DEGRADED == 1);
    CHECK(WS_SEVERITY_FATAL == 2);
}

static void test_construction_all_severities(void)
{
    const ws_error_t rec = ws_error_make(1, WS_SEVERITY_RECOVERABLE, "m", "src");
    CHECK(rec.code == 1);
    CHECK(rec.severity == WS_SEVERITY_RECOVERABLE);
    CHECK(rec.message != NULL && strcmp(rec.message, "m") == 0);
    CHECK(rec.source != NULL && strcmp(rec.source, "src") == 0);

    const ws_error_t deg = ws_error_make(2, WS_SEVERITY_DEGRADED, "m", "src");
    CHECK(deg.code == 2);
    CHECK(deg.severity == WS_SEVERITY_DEGRADED);
    CHECK(deg.message != NULL && strcmp(deg.message, "m") == 0);
    CHECK(deg.source != NULL && strcmp(deg.source, "src") == 0);

    const ws_error_t fat = ws_error_make(3, WS_SEVERITY_FATAL, "m", "src");
    CHECK(fat.code == 3);
    CHECK(fat.severity == WS_SEVERITY_FATAL);
    CHECK(fat.message != NULL && strcmp(fat.message, "m") == 0);
    CHECK(fat.source != NULL && strcmp(fat.source, "src") == 0);
}

static void test_ok_and_failed_macros(void)
{
    /* Success macro behavior: code 0 is success at EVERY severity. */
    const ws_error_t ok_rec = ws_error_make(0, WS_SEVERITY_RECOVERABLE, NULL, NULL);
    const ws_error_t ok_deg = ws_error_make(0, WS_SEVERITY_DEGRADED, NULL, NULL);
    const ws_error_t ok_fat = ws_error_make(0, WS_SEVERITY_FATAL, NULL, NULL);
    CHECK(WS_OK(ok_rec));
    CHECK(WS_OK(ok_deg));
    CHECK(WS_OK(ok_fat));
    CHECK(!WS_FAILED(ok_rec));
    CHECK(!WS_FAILED(ok_deg));
    CHECK(!WS_FAILED(ok_fat));

    /* Failure macro behavior: non-zero code is failure at EVERY severity. */
    const ws_error_t bad_rec = ws_error_make(1, WS_SEVERITY_RECOVERABLE, NULL, NULL);
    const ws_error_t bad_deg = ws_error_make(1, WS_SEVERITY_DEGRADED, NULL, NULL);
    const ws_error_t bad_fat = ws_error_make(1, WS_SEVERITY_FATAL, NULL, NULL);
    CHECK(WS_FAILED(bad_rec));
    CHECK(WS_FAILED(bad_deg));
    CHECK(WS_FAILED(bad_fat));
    CHECK(!WS_OK(bad_rec));
    CHECK(!WS_OK(bad_deg));
    CHECK(!WS_OK(bad_fat));

    /* Complement property on both an OK value and a failed value. */
    CHECK(WS_OK(ok_rec) != WS_FAILED(ok_rec));
    CHECK(WS_OK(bad_fat) != WS_FAILED(bad_fat));

    /* Negative codes round-trip and are failures (catalogs may use them). */
    const ws_error_t neg = ws_error_make(-5, WS_SEVERITY_FATAL, NULL, NULL);
    CHECK(neg.code == -5);
    CHECK(WS_FAILED(neg));
}

static void test_null_message_and_source(void)
{
    const ws_error_t e = ws_error_make(9, WS_SEVERITY_DEGRADED, NULL, NULL);
    CHECK(e.code == 9);
    CHECK(e.severity == WS_SEVERITY_DEGRADED);
    CHECK(e.message == NULL);
    CHECK(e.source == NULL);
    CHECK(WS_FAILED(e));
}

static void test_ws_error_ok_value(void)
{
    const ws_error_t ok = ws_error_ok();
    CHECK(WS_OK(ok));
    CHECK(!WS_FAILED(ok));
    CHECK(ok.code == 0);
    CHECK(ok.message == NULL);
    CHECK(ok.source == NULL);
}

static void test_caller_routing_idiom(void)
{
    /* The documented caller shape: branch on WS_OK and route. */
    int routed = 0;

    ws_error_t err = ws_error_make(42, WS_SEVERITY_FATAL, "boom", "unit_test");
    if (!WS_OK(err)) {
        routed = 1; /* caller takes the failure path */
    }
    CHECK(routed == 1);

    ws_error_t good = ws_error_ok();
    if (!WS_OK(good)) {
        routed = 2; /* must not be taken */
    }
    CHECK(routed == 1);
}

static void test_per_system_enum_roundtrip(void)
{
    /* Codes travel into ws_error_t and read back unchanged. */
    const ws_error_t timeout = ws_error_make((int32_t)WS_WIDGET_TIMEOUT,
                                             WS_SEVERITY_DEGRADED,
                                             "widget timed out", "widget");
    CHECK(timeout.code == (int32_t)WS_WIDGET_TIMEOUT);
    CHECK(WS_FAILED(timeout));
    CHECK(timeout.severity == WS_SEVERITY_DEGRADED);

    const ws_error_t bad_cfg = ws_error_make((int32_t)WS_WIDGET_BAD_CONFIG,
                                             WS_SEVERITY_RECOVERABLE,
                                             "bad config", "widget");
    CHECK(bad_cfg.code == (int32_t)WS_WIDGET_BAD_CONFIG);
    CHECK(WS_FAILED(bad_cfg));

    /* The OK enumerator maps to success. */
    const ws_error_t ok = ws_error_make((int32_t)WS_WIDGET_OK,
                                        WS_SEVERITY_RECOVERABLE, NULL, NULL);
    CHECK(ok.code == (int32_t)WS_WIDGET_OK);
    CHECK(WS_OK(ok));
}

int main(void)
{
    test_severity_classes();
    test_construction_all_severities();
    test_ok_and_failed_macros();
    test_null_message_and_source();
    test_ws_error_ok_value();
    test_caller_routing_idiom();
    test_per_system_enum_roundtrip();

    (void)printf("error_test: %d checks, %d failures\n", s_checks, s_failures);
    return (s_failures == 0) ? 0 : 1;
}
