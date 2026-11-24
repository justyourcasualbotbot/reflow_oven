/**
 * @file smoke_test.c
 * @brief Phase 0 host smoke tests using Unity (testing_spec.md §1).
 */
#include <unity.h>

#include <user_api.h>

void setUp(void)
{
    if (ws_app_status().running) {
        (void)ws_app_stop();
    }
}

void tearDown(void)
{
    if (ws_app_status().running) {
        (void)ws_app_stop();
    }
}

static void test_user_types_widths(void)
{
    TEST_ASSERT_EQUAL_UINT32(4u, (uint32_t)sizeof(ws_temp_centi_c_t));
    TEST_ASSERT_EQUAL_UINT32(4u, (uint32_t)sizeof(ws_time_ms_t));
}

static void test_app_start_rejects_empty_config(void)
{
    ws_app_error_t err = ws_app_start(NULL);
    TEST_ASSERT_TRUE(WS_FAILED(err));
    TEST_ASSERT_EQUAL_INT(WS_APP_CONFIG_NOT_FOUND, err.code);
    TEST_ASSERT_EQUAL_INT(WS_SEVERITY_FATAL, err.severity);
}

static void test_app_lifecycle_and_step(void)
{
    ws_app_error_t err = ws_app_start("config/firmware/app_cfg.h");
    TEST_ASSERT_TRUE(WS_OK(err));
    TEST_ASSERT_TRUE(ws_app_status().running);

    /* Double start fails loudly. */
    ws_app_error_t dup = ws_app_start("config/firmware/app_cfg.h");
    TEST_ASSERT_TRUE(WS_FAILED(dup));
    TEST_ASSERT_EQUAL_INT(WS_APP_ALREADY_RUNNING, dup.code);

    /* Host step drains cleanly after hello. */
    ws_app_step();
    TEST_ASSERT_FALSE(ws_app_status().running);

    /* Stopping while stopped fails loudly. */
    ws_app_error_t stop_err = ws_app_stop();
    TEST_ASSERT_TRUE(WS_FAILED(stop_err));
    TEST_ASSERT_EQUAL_INT(WS_APP_NOT_RUNNING, stop_err.code);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_user_types_widths);
    RUN_TEST(test_app_start_rejects_empty_config);
    RUN_TEST(test_app_lifecycle_and_step);
    return UNITY_END();
}
