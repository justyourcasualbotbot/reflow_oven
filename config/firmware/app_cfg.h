/*
 * config/firmware/app_cfg.h — firmware configuration stub (task P0.S2.T1).
 *
 * Compile-time configuration for the application layer. One stub for now;
 * real configuration (profile selection, limits, timings) lands with the
 * systems layer.
 */

#ifndef APP_CFG_H
#define APP_CFG_H

/* Console output: 1 = application prints to the console (host stdout;
 * on-target UART console lands in a later task). */
#define APP_CFG_CONSOLE_ENABLE 1

#endif /* APP_CFG_H */
