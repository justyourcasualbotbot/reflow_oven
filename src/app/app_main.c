/*
 * src/app/app_main.c — hidden implementation of the application entry.
 *
 * Hello-world skeleton: prints one line on the host. On the target the
 * console is stubbed for now (UART console lands in a later task).
 */

#include "app_cfg.h"

#if defined(REFLOW_PLATFORM_HOST)
#include <stdio.h>
#endif

void app_main(void)
{
#if defined(REFLOW_PLATFORM_HOST) && APP_CFG_CONSOLE_ENABLE
    printf("reflow_oven: hello world\n");
#else
    /* Target build: console stub — nothing to print yet. */
#endif
}
