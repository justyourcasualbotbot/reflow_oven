/*
 * tests/smoke_test.c — scaffold smoke test (task P0.S2.T1).
 *
 * Plain C executable (the Unity test framework arrives in a later task).
 * Returns non-zero if any check fails.
 */

#include <stdint.h>
#include <stdio.h>

#include "user_types.h"
#include "app_cfg.h"

static int g_failures = 0;

static void check(int condition, const char *name)
{
    if (condition) {
        printf("smoke_test: PASS %s\n", name);
    } else {
        printf("smoke_test: FAIL %s\n", name);
        g_failures++;
    }
}

int main(void)
{
    /* Placeholder types are the expected width. */
    check(sizeof(user_temp_mdeg_t) == 4u, "user_temp_mdeg_t is 32-bit");
    check(sizeof(user_time_ms_t) == 4u, "user_time_ms_t is 32-bit");

    /* Configuration stub is usable at compile time. */
    check(APP_CFG_CONSOLE_ENABLE == 1, "APP_CFG_CONSOLE_ENABLE is set");

    /* Trivial arithmetic sanity (catches miscompilation early). */
    user_temp_mdeg_t t = 25000;
    check(t + 500 == 25500, "temperature arithmetic sane");

    if (g_failures == 0) {
        printf("smoke_test: PASS (all checks)\n");
        return 0;
    }
    printf("smoke_test: FAIL (%d check(s))\n", g_failures);
    return 1;
}
