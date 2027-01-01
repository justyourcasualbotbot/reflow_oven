/**
 * @file link_tool.c
 * @brief Watch and command a real board over its serial port (reflow_link). Host only.
 *
 * Usage: reflow_link [--json] [--view] [device]      (default device: /dev/ttyACM0)
 *   --json  JSON lines for tests/sim/ui/bridge.py instead of text for a terminal
 *   --view  send no commands
 *
 * Reads the same text commands as the simulator (ui_front.c), one per line, and "quit". Every value
 * it prints comes from the board; it decides nothing. While it runs it tells the board once a
 * second that it is here; when it ends, the board notices after 3 s.
 *
 * One command is sent at a time, and repeated until the board acknowledges it. The next one waits
 * for its result. If one fails, those behind it are dropped as well, because they may build on it.
 * AbortRun goes first, drops whatever still waits, and is sent even when the board does not answer.
 */
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <termios.h>
#include <time.h>
#include <unistd.h>

#include <app_cfg.h>

#include "ui_front.h"

#define KEEP_ALIVE_MS 1000u
#define ACK_TIMEOUT_MS 400u
#define MAX_TRIES 5u
#define SILENT_MS 1500u /* the board sends ten times a second */
#define WAITING_MAX 8u
#define RESULT_MS 1000u /* the board's systems answer within 200 ms of the Ack */
#define CLEAR_MS 300u /* a refused ClearFault or ResetFault gets no answer */
#define MAX_SKIPPED 1024u /* frames lost in a row; the board falls silent long before */

typedef struct {
    uint32_t id;
    ui_command_t cmd;
} waiting_t;

static int s_fd = -1;
static bool s_json;
static bool s_view;
static volatile sig_atomic_t s_stop;

static ws_proto_rx_t s_rx;
static uint16_t s_sequence;
static uint32_t s_last_id;

static waiting_t s_waiting[WAITING_MAX]; /* [0] is the one on its way */
static size_t s_waiting_count;
static unsigned s_tries;
static uint64_t s_sent_at;
static uint64_t s_acked_at; /* 0 = not yet */

static bool s_connected; /* telemetry arrives: the board's clock and values are current */
static bool s_told_silent;
static uint64_t s_heard_at;
static uint64_t s_keep_alive_at;

static ws_proto_telemetry_t s_telemetry;
static ws_proto_settings_t s_settings;
static bool s_have_settings;
static uint32_t s_board_ms;
static bool s_heard_before;
static bool s_have_board_ms;
static uint16_t s_heard_sequence; /* of the newest frame from the board */
static uint32_t s_last_point_s;
static uint32_t s_ssr_on_ms;
static uint8_t s_link_health;
static ui_result_t s_result = { .outcome = "IDLE" };
static ui_slope_t s_slope;
static ws_actor_t s_actor = { .role = WS_ROLE_OPERATOR, .account_id = 1u };

static uint64_t s_check_at; /* 0 = no fault command to follow up */
static uint16_t s_check_mask;

/* Text on the line: the boot messages, or a board whose firmware has no host link. */
static char s_text[600];
static size_t s_text_len;
static uint64_t s_text_at;

static uint64_t s_now(void)
{
    struct timespec t;
    (void)clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint64_t)t.tv_sec * 1000u + (uint64_t)t.tv_nsec / 1000000u;
}

static uint32_t s_board_clock(void)
{
    return s_board_ms;
}

static void s_on_signal(int sig)
{
    (void)sig;
    s_stop = 1;
}

static void s_print_link(void)
{
    if (s_json) {
        printf("{\"type\":\"link\",\"up\":%s}\n", s_connected ? "true" : "false");
    }
}

/* ---------------------------------------------------------------------------
 * To the board.
 * --------------------------------------------------------------------------- */

static void s_write(uint8_t type, uint32_t id, const void *message)
{
    const ws_proto_header_t header = {
        .type = type,
        .source = WS_PROTO_HOST,
        .flags = ws_proto_is_command(type) ? WS_PROTO_FLAG_EXPECTS_RESPONSE : 0u,
        .sequence = s_sequence,
        .correlation_id = id,
        .time_ms = s_board_ms, /* so the board can tell how long this was on its way */
    };
    s_sequence += 1u;
    uint8_t out[WS_PROTO_MAX_FRAME];
    const size_t len = ws_proto_encode(&header, message, out, sizeof(out));
    size_t done = 0u;
    while (done < len) {
        const ssize_t n = write(s_fd, &out[done], len - done);
        if (n < 0 && errno != EAGAIN && errno != EINTR) {
            s_stop = 2;
            return;
        }
        if (n < 0) {
            struct pollfd p = { .fd = s_fd, .events = POLLOUT };
            if (poll(&p, 1u, 100) <= 0) {
                return; /* an unfinished frame is noticed by its checksum, and sent again */
            }
            continue;
        }
        done += (size_t)n;
    }
}

static void s_ask_for_status(void)
{
    const ws_proto_get_status_t ask = { .actor = s_actor };
    s_write(WS_PROTO_GET_STATUS, 0u, &ask);
}

static void s_send_first(void)
{
    if (s_waiting_count > 0u) {
        s_write(s_waiting[0].cmd.type, s_waiting[0].id, &s_waiting[0].cmd.message);
        s_tries += 1u;
        s_acked_at = 0u;
        s_sent_at = s_now();
    }
}

static void s_drop_first(void)
{
    for (size_t i = 1u; i < s_waiting_count; ++i) {
        s_waiting[i - 1u] = s_waiting[i];
    }
    s_waiting_count -= (s_waiting_count > 0u) ? 1u : 0u;
    s_tries = 0u;
    s_send_first();
}

/** What waits behind the first one may build on it, so when that fails, it is not sent. */
static void s_drop_others(void)
{
    for (size_t i = 1u; i < s_waiting_count; ++i) {
        ui_log("sim", "err", "Link", "%s was not sent either.",
               ws_proto_type_name(s_waiting[i].cmd.type));
    }
    s_waiting_count = (s_waiting_count > 0u) ? 1u : 0u;
}

static void s_drop_all(void)
{
    s_drop_others();
    s_waiting_count = 0u;
    s_tries = 0u;
}

static void s_queue(const ui_command_t *cmd)
{
    if (cmd->type == WS_PROTO_ABORT_RUN) {
        /* Always sent, even blind: perhaps only the way back is broken. */
        s_waiting_count = 0u;
        s_tries = 0u;
        if (!s_connected) {
            ui_log("sim", "err", "Link",
                   "The board does not answer. AbortRun is sent anyway; press B1 on the board.");
        }
    } else if (!s_connected) {
        ui_log("sim", "err", "Link", "The board does not answer; %s was not sent.",
               ws_proto_type_name(cmd->type));
        return;
    } else if (s_waiting_count == WAITING_MAX) {
        ui_log("sim", "err", "Link", "Too many commands at once; %s was not sent.",
               ws_proto_type_name(cmd->type));
        return;
    }
    s_last_id += (s_last_id == UINT32_MAX) ? 2u : 1u; /* 0 means "no command" */
    s_waiting[s_waiting_count] = (waiting_t){ .id = s_last_id, .cmd = *cmd };
    s_waiting_count += 1u;
    if (s_waiting_count == 1u) {
        s_send_first();
    }
}

static bool s_is_clear(const ui_command_t *cmd)
{
    return cmd->type == WS_PROTO_CLEAR_FAULT || cmd->type == WS_PROTO_RESET_FAULT;
}

static const char *s_abort_hint(void)
{
    return (s_waiting[0].cmd.type == WS_PROTO_ABORT_RUN) ? " Press B1 on the board." : "";
}

static bool s_is_first(uint32_t id)
{
    return s_waiting_count > 0u && s_waiting[0].id == id;
}

/** It reached its system's queue. Whether that system accepts it shows a moment later. */
static void s_on_ack(uint32_t id)
{
    if (!s_is_first(id) || s_acked_at != 0u) {
        return;
    }
    s_acked_at = s_now();
    if (s_is_clear(&s_waiting[0].cmd)) {
        s_check_mask = s_telemetry.fault_mask;
        s_check_at = s_acked_at + CLEAR_MS;
    }
}

/** An event that answers a command: the Ack may have been lost, but this says it all. */
static void s_on_result(uint32_t id, bool accepted)
{
    if (!s_is_first(id)) {
        return;
    }
    if (accepted) {
        s_drop_first();
    } else {
        s_drop_all();
    }
}

/* ---------------------------------------------------------------------------
 * From the board.
 * --------------------------------------------------------------------------- */

static void s_on_telemetry(const ws_proto_telemetry_t *t, uint32_t t_ms)
{
    const uint32_t passed = t_ms - s_board_ms;
    if ((t->flags & WS_PROTO_TLM_SSR_ON) != 0u && passed < 1000u) {
        s_ssr_on_ms += passed;
    }
    s_telemetry = *t;
    s_board_ms = t_ms;
    ui_slope_add(&s_slope, t_ms, t->validity, t->temp_centi_c);
    if (!s_have_settings) {
        return;
    }
    const uint32_t second = t_ms / 1000u;
    const ui_frame_t frame = {
        .t_ms = t_ms,
        .point = second != s_last_point_s,
        .telemetry = &s_telemetry,
        .settings = &s_settings,
        .slope = &s_slope,
        .result = &s_result,
        .ssr_on_ms = s_ssr_on_ms,
        .link_health = (s_link_health == 0u) ? "HEALTHY" : "DEGRADED",
        .actor = s_actor,
    };
    s_last_point_s = second;
    ui_print_frame(&frame);
}

/** A board that restarted knows nothing of before: neither its run nor our commands. */
static void s_on_restart(uint32_t t_ms)
{
    s_waiting_count = 0u;
    s_tries = 0u;
    s_check_at = 0u;
    s_have_settings = false;
    s_result = (ui_result_t){ .outcome = "IDLE" };
    s_slope.count = 0u;
    s_ssr_on_ms = 0u;
    s_link_health = 0u;
    s_board_ms = t_ms;
    if (s_json) {
        puts("{\"type\":\"reset\"}");
    }
    ui_log("sim", "warn", "Board", "The board restarted.");
    if (s_connected) { /* otherwise when it is */
        s_ask_for_status();
    }
}

static void s_on_device_info(const ws_proto_device_info_t *info)
{
    ui_log("sim", "info", "Board", "%s, firmware %s, last reset: %s", info->board, info->firmware,
           info->reset_cause);
    if (strcmp(info->firmware, WS_CFG_FIRMWARE_VERSION) != 0) {
        ui_log("sim", "warn", "Board",
               "This program was built for firmware %s. Names and limits may differ.",
               WS_CFG_FIRMWARE_VERSION);
    }
}

static void s_on_frame(const ws_proto_frame_t *frame)
{
    const ws_proto_header_t *h = &frame->header;
    ws_proto_message_t m;
    if (h->target != WS_PROTO_HOST || !ws_proto_decode(frame, &m)) {
        return;
    }
    /* A restart sets back the numbers of the frames and the clock. Both wrap, but hardly at the
     * same time. Only telemetry tells the clock: an event may have waited. */
    const uint16_t step = (uint16_t)(h->sequence - s_heard_sequence);
    const bool set_back = s_heard_before && (step == 0u || step > MAX_SKIPPED);
    s_heard_before = true;
    s_heard_sequence = h->sequence;
    if (set_back || (h->type == WS_PROTO_TELEMETRY && s_have_board_ms &&
                     (int32_t)(h->time_ms - s_board_ms) < 0)) {
        s_on_restart(h->time_ms);
    }
    if (h->type == WS_PROTO_TELEMETRY) {
        s_have_board_ms = true;
        s_heard_at = s_now();
        s_told_silent = false;
        if (!s_connected) {
            s_connected = true;
            s_print_link();
            ui_log("sim", "ok", "Link", "Connected to the board.");
            s_ask_for_status();
        }
        s_on_telemetry(&m.telemetry, h->time_ms);
    } else if (h->type == WS_PROTO_SETTINGS) {
        s_settings = m.settings;
        s_have_settings = true;
    } else if (h->type == WS_PROTO_ACK) {
        s_on_ack(h->correlation_id);
    } else if (h->type == WS_PROTO_PROFILE) {
        if (m.profile.id == WS_PROFILE_ID_RAM) {
            ui_print_custom_profile(&m.profile);
        }
    } else if (h->type == WS_PROTO_DEVICE_INFO) {
        s_on_device_info(&m.device_info);
    } else {
        if (h->type == WS_PROTO_HEALTH_CHANGED &&
            strcmp(m.health_changed.system_name, "host_link") == 0) {
            s_link_health = m.health_changed.state;
        }
        (void)ui_log_event(h->time_ms, h->type, ws_proto_endpoint_name(h->source), &m, &s_result);
        s_on_result(h->correlation_id, h->type != WS_PROTO_COMMAND_REJECTED);
    }
}

/** Show the readable end of each line in a chunk that was no frame. */
static void s_flush_text(void)
{
    size_t start = 0u;
    for (size_t i = 0u; i < s_text_len; ++i) {
        if (s_text[i] == '\n' || s_text[i] == '\r') {
            s_text[i] = '\0';
            if (i - start >= 4u) {
                ui_log("event", (strstr(&s_text[start], "PANIC") != NULL) ? "err" : "info",
                       "Console", "%s", &s_text[start]);
            }
            start = i + 1u;
        } else if (s_text[i] < ' ' || s_text[i] > '~') {
            start = i + 1u;
        }
    }
    s_text_len = 0u;
}

static void s_on_byte(uint8_t byte)
{
    static ws_proto_frame_t s_frame;
    const ws_proto_rx_result_t r = ws_proto_rx_push(&s_rx, byte, &s_frame);
    if (r == WS_PROTO_RX_FRAME) {
        s_text_len = 0u;
        s_on_frame(&s_frame);
    } else if (r != WS_PROTO_RX_NOTHING) {
        s_flush_text(); /* it was no frame, so it may be text */
    } else if (byte != 0u && s_text_len < sizeof(s_text)) {
        s_text[s_text_len] = (char)byte;
        s_text_len += 1u;
        s_text_at = s_now();
    }
}

/* ---------------------------------------------------------------------------
 * Main loop.
 * --------------------------------------------------------------------------- */

static void s_on_line(char *line)
{
    ui_words_t w;
    ui_command_t cmd;
    ui_split(line, &w);
    if (w.count == 0u) {
        return;
    }
    if (ui_is(&w, 0u, "quit")) {
        s_stop = 1;
    } else if (ui_parse_role(&w, &s_actor)) {
        ui_log("sim", "info", "Role", "%s", w.word[1]);
    } else if (s_view) {
        ui_log("sim", "warn", "Input", "View only: no command is sent.");
    } else if (ui_parse_command(&w, s_actor, &cmd)) {
        s_queue(&cmd);
    } else {
        ui_log("sim", "warn", "Input",
               "Unknown command, or a value that is missing or not a number.");
    }
}

static void s_read_stdin(void)
{
    static char s_line[512];
    static size_t s_len;
    char buf[256];
    const ssize_t n = read(STDIN_FILENO, buf, sizeof(buf));
    if (n <= 0) {
        s_stop = 1; /* whoever started us is gone */
        return;
    }
    for (ssize_t i = 0; i < n; ++i) {
        if (buf[i] == '\n') {
            s_line[s_len] = '\0';
            s_len = 0u;
            s_on_line(s_line);
        } else if (s_len + 1u < sizeof(s_line)) {
            s_line[s_len] = buf[i];
            s_len += 1u;
        }
    }
}

static void s_on_time(void)
{
    const uint64_t now = s_now();
    if (now >= s_keep_alive_at) {
        s_write(WS_PROTO_KEEP_ALIVE, 0u, NULL);
        s_keep_alive_at = now + KEEP_ALIVE_MS;
    }
    if (now - s_heard_at > SILENT_MS && !s_told_silent) {
        s_told_silent = true;
        if (s_connected) {
            ui_log("sim", "err", "Link", "The board stopped answering. The values shown are old.");
        } else {
            ui_log("sim", "warn", "Link",
                   "No answer yet. Is the board powered, and is its firmware up to date?");
        }
        s_connected = false;
        s_check_at = 0u; /* no news about the faults either */
        if (s_waiting_count > 0u && s_waiting[0].cmd.type == WS_PROTO_ABORT_RUN) {
            s_drop_others(); /* but keep trying to abort */
        } else if (s_waiting_count > 0u) {
            ui_log("sim", "err", "Link",
                   (s_acked_at == 0u) ? "The board did not acknowledge %s."
                                      : "The board did not say whether it accepted %s.",
                   ws_proto_type_name(s_waiting[0].cmd.type));
            s_drop_all();
        }
        s_print_link();
    }
    if (s_waiting_count > 0u && s_acked_at != 0u) {
        if (s_is_clear(&s_waiting[0].cmd)) {
            if (now - s_acked_at > CLEAR_MS) {
                s_drop_first();
            }
        } else if (now - s_acked_at > RESULT_MS) {
            ui_log("sim", "err", "Link", "The board did not say whether it accepted %s.%s",
                   ws_proto_type_name(s_waiting[0].cmd.type), s_abort_hint());
            s_drop_all();
        }
    } else if (s_waiting_count > 0u && now - s_sent_at > ACK_TIMEOUT_MS) {
        if (s_tries < MAX_TRIES) {
            s_send_first();
        } else {
            ui_log("sim", "err", "Link", "The board did not acknowledge %s.%s",
                   ws_proto_type_name(s_waiting[0].cmd.type), s_abort_hint());
            s_drop_all();
        }
    }
    if (s_check_at != 0u && now >= s_check_at) {
        s_check_at = 0u;
        ui_log_faults_left(s_check_mask, s_telemetry.fault_mask, s_telemetry.latched_mask);
    }
    if (s_text_len > 0u && now - s_text_at > 200u) {
        s_flush_text();
    }
}

#define s_complain(...)                                                                            \
    do {                                                                                           \
        char complaint[200];                                                                       \
        ui_format(complaint, sizeof(complaint), __VA_ARGS__);                                      \
        (void)fputs(complaint, stderr);                                                            \
        (void)fputs("\n", stderr);                                                                 \
    } while (false)

static bool s_open(const char *device)
{
    s_fd = open(device, O_RDWR | O_NOCTTY | O_NONBLOCK);
    if (s_fd < 0) {
        s_complain("reflow_link: cannot open %s: %s", device, strerror(errno));
        return false;
    }
    /* Two readers would each get only a part of what the board sends. */
    if (flock(s_fd, LOCK_EX | LOCK_NB) != 0) {
        s_complain("reflow_link: %s is in use by another reflow_link", device);
        return false;
    }
    struct termios tio;
    if (tcgetattr(s_fd, &tio) != 0) {
        s_complain("reflow_link: %s is not a serial port", device);
        return false;
    }
    cfmakeraw(&tio);
    tio.c_cflag |= (tcflag_t)(CLOCAL | CREAD);
    (void)cfsetispeed(&tio, B115200);
    (void)cfsetospeed(&tio, B115200);
    (void)tcsetattr(s_fd, TCSANOW, &tio);
    (void)tcflush(s_fd, TCIOFLUSH);
    return true;
}

int main(int argc, char **argv)
{
    const char *device = "/dev/ttyACM0";
    for (int i = 1; i < argc; ++i) {
        if (strcmp(argv[i], "--json") == 0) {
            s_json = true;
        } else if (strcmp(argv[i], "--view") == 0) {
            s_view = true;
        } else if (argv[i][0] != '-') {
            device = argv[i];
        } else {
            (void)fputs("usage: reflow_link [--json] [--view] [device]\n", stderr);
            return 2;
        }
    }
    ui_init(s_board_clock, !s_json);
    if (!s_open(device)) {
        return 1;
    }
    (void)signal(SIGINT, s_on_signal);
    (void)signal(SIGTERM, s_on_signal);
    (void)signal(SIGHUP, s_on_signal);
    (void)signal(SIGPIPE, SIG_IGN);

    /* Start the ids somewhere else each time, so the board does not take the first command for a
     * repetition of the last one from before. */
    s_last_id = (uint32_t)(s_now() * 2654435761u);
    s_heard_at = s_now();
    s_print_link();

    while (s_stop == 0) {
        struct pollfd fds[2] = {
            { .fd = s_fd, .events = POLLIN },
            { .fd = STDIN_FILENO, .events = POLLIN },
        };
        if (poll(fds, 2u, 50) < 0 && errno != EINTR) {
            break;
        }
        if ((fds[0].revents & (POLLIN | POLLERR | POLLHUP)) != 0) {
            uint8_t buf[512];
            const ssize_t n = read(s_fd, buf, sizeof(buf));
            if (n == 0 || (n < 0 && errno != EAGAIN && errno != EINTR)) {
                s_stop = 2;
                break;
            }
            for (ssize_t i = 0; i < n; ++i) {
                s_on_byte(buf[i]);
            }
        }
        if ((fds[1].revents & (POLLIN | POLLHUP)) != 0) {
            s_read_stdin();
        }
        s_on_time();
        if (fflush(stdout) != 0) {
            break; /* nobody reads what we print */
        }
    }
    if (s_stop == 2) {
        ui_log("sim", "err", "Link", "%s closed. Is the board still plugged in?", device);
        (void)fflush(stdout);
        return 1;
    }
    return 0;
}
