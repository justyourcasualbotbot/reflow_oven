/**
 * @file main.c
 * @brief User entry point (embedded_c_tech_spec.md §8.3).
 *
 * Includes ONLY <user_api.h> — physically enforced by CMake (§8.6).
 */
#include <user_api.h>

int main(void)
{
    ws_app_error_t err = ws_app_start("config/firmware/app_cfg.h");
    if (WS_FAILED(err)) {
        ws_app_panic(err.message != NULL ? err.message : "start failed");
        return 1;
    }

    while (ws_app_status().running) {
        ws_app_step();
    }
    return 0;
}
