/**
 * @file board_sim.c
 * @brief A board without a board: the real application on a simulated oven, behind a serial port.
 *
 * Usage: reflow_board_sim [speed] [uptime_ms]
 * Prints the name of a pseudo-terminal; open it like /dev/ttyACM0, for example with reflow_link.
 * Time runs @p speed times faster than real (default 1). The board's clock starts at @p uptime_ms
 * (default 0), for example shortly before its 32 bits wrap; below 2^31, that jump makes the first
 * reading stale, which is a fault. Reads from stdin, one per line: "open" (break the thermocouple
 * wire), "restore", "button" (press B1), "reset" (the RESET button), "noise" (from now on, damage
 * every event on the line) and "quit". When this process is stopped for longer than the watchdog
 * allows, the board restarts, as the real one would. Host only.
 */
#include <fcntl.h>
#include <poll.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <termios.h>
#include <time.h>
#include <unistd.h>

#include <app_test_hooks.h>

#include "app_on_oven.h"

static app_on_oven_t s_sim;
static uint32_t s_button_turns;
static bool s_noise;
static uint64_t s_uptime_ms; /* only for the first start */

static bool s_power_up(ws_reset_cause_t cause)
{
    if (ws_app_status().running) {
        (void)ws_app_stop();
    }
    const oven_plant_t oven = s_sim.oven;
    const bool open = s_sim.probe_open;
    const bool was_on = s_sim.oven.power_w > 0.0f;
    app_on_oven_reset(&s_sim);
    if (was_on) { /* RESET restarts the board, not the oven */
        s_sim.oven = oven;
        s_sim.probe_open = open;
    }
    ws_rcc_fake_set_reset_cause(cause);
    ws_app_test_keep_running(true);
    const bool ok = WS_OK(ws_app_start());
    ws_timebase_fake_advance_us(s_uptime_ms * UINT64_C(1000)); /* the start sets it to 0 */
    s_uptime_ms = 0u;
    return ok;
}

static uint64_t s_wall_ms(void)
{
    struct timespec t;
    (void)clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint64_t)t.tv_sec * 1000u + (uint64_t)t.tv_nsec / 1000000u;
}

/** False when it is time to end. */
static bool s_on_line(const char *line)
{
    if (strcmp(line, "open\n") == 0) {
        s_sim.probe_open = true;
    } else if (strcmp(line, "restore\n") == 0) {
        s_sim.probe_open = false;
    } else if (strcmp(line, "button\n") == 0) {
        s_button_turns = 2u;
    } else if (strcmp(line, "reset\n") == 0) {
        return s_power_up(WS_RESET_CAUSE_PIN);
    } else if (strcmp(line, "noise\n") == 0) {
        s_noise = true;
    } else if (strcmp(line, "quit\n") == 0) {
        return false;
    }
    return true;
}

/** Flip a bit in every event: the type follows the zero, a COBS code and the version. */
static void s_damage_events(uint8_t *buf, size_t len)
{
    for (size_t i = 0u; i + 3u < len; ++i) {
        if (buf[i] == 0u && buf[i + 2u] == WS_PROTO_VERSION &&
            buf[i + 3u] >= WS_PROTO_RUN_STARTED) {
            buf[i + 3u] ^= 1u;
        }
    }
}

static int s_open_port(void)
{
    const int fd = posix_openpt(O_RDWR | O_NOCTTY | O_NONBLOCK);
    struct termios tio;
    if (fd < 0 || grantpt(fd) != 0 || unlockpt(fd) != 0 || tcgetattr(fd, &tio) != 0) {
        return -1;
    }
    cfmakeraw(&tio);
    (void)tcsetattr(fd, TCSANOW, &tio);
    const char *name = ptsname(fd);
    /* Keep the other end open, so the port survives when a program closes it. */
    if (name == NULL || open(name, O_RDWR | O_NOCTTY) < 0) {
        return -1;
    }
    puts(name);
    (void)fflush(stdout);
    return fd;
}

int main(int argc, char **argv)
{
    const long speed = (argc > 1) ? strtol(argv[1], NULL, 10) : 1;
    s_uptime_ms = (argc > 2) ? strtoull(argv[2], NULL, 10) : 0u;
    /* The application prints its boot text as well; the port gets it from the UART. */
    const int port = s_open_port();
    if (port < 0 || speed < 1 || speed > 100 || freopen("/dev/null", "w", stdout) == NULL ||
        !s_power_up(WS_RESET_CAUSE_POWER)) {
        (void)fputs("reflow_board_sim: cannot start\n", stderr);
        return 1;
    }
    const long turn_ns = (long)WS_CFG_TEMP_SAMPLE_PERIOD_MS * 1000000L / speed;
    uint64_t fed_at = s_wall_ms();
    for (;;) {
        const uint64_t now = s_wall_ms();
        if (now - fed_at > WS_CFG_WATCHDOG_TIMEOUT_MS && !s_power_up(WS_RESET_CAUSE_IWDG)) {
            break;
        }
        fed_at = now;
        struct pollfd in = { .fd = STDIN_FILENO, .events = POLLIN };
        char line[64];
        if (poll(&in, 1u, 0) > 0 &&
            (fgets(line, (int)sizeof(line), stdin) == NULL || !s_on_line(line))) {
            break;
        }
        uint8_t buf[1024];
        const ssize_t got = read(port, buf, sizeof(buf));
        if (got > 0) {
            ws_uart_fake_inject_rx(WS_BOARD_CONSOLE_UART, buf, (size_t)got);
        }
        app_on_oven_press_button(s_button_turns > 0u);
        s_button_turns -= (s_button_turns > 0u) ? 1u : 0u;
        app_on_oven_turn(&s_sim);
        const size_t len = ws_uart_fake_take_output(WS_BOARD_CONSOLE_UART, buf, sizeof(buf));
        if (s_noise) {
            s_damage_events(buf, len);
        }
        /* Nobody listening: like a real line, what does not fit is gone. */
        if (len > 0u && write(port, buf, len) < 0) {
            (void)tcflush(port, TCOFLUSH);
        }
        const struct timespec pause = { .tv_nsec = turn_ns };
        (void)nanosleep(&pause, NULL);
    }
    (void)ws_app_stop();
    return 0;
}
