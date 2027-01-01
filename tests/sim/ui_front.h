/**
 * @file ui_front.h
 * @brief What the simulator (ui_sim.c) and the real board's tool (link_tool.c) share: text commands
 *        in, and JSON lines for the browser page, or plain text for a terminal, out. Host only.
 *
 * It knows the messages and nothing else, so the page looks the same for both.
 */
#ifndef WS_UI_FRONT_H
#define WS_UI_FRONT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <reflow_proto.h>

#define UI_MAX_WORDS 16u

/** @brief Call first. @p clock_ms gives the time shown with each log line. */
void ui_init(uint32_t (*clock_ms)(void), bool plain_text);

/* --- Commands --- */

typedef struct {
    char *word[UI_MAX_WORDS];
    size_t count;
} ui_words_t;

/** @brief Cut @p line at its spaces. The words point into it. */
void ui_split(char *line, ui_words_t *w);
bool ui_is(const ui_words_t *w, size_t index, const char *text);
/** @brief Read a number that fits the field it goes to. The firmware judges whether it is sensible.
 */
bool ui_number(const char *text, double min, double max, double *out);

typedef struct {
    uint8_t type; /**< ws_proto_type_t; its name is the name on the bus. */
    ws_proto_message_t message;
} ui_command_t;

/** @brief Build the command that the words describe and log it. False if they describe none. */
bool ui_parse_command(const ui_words_t *w, ws_actor_t actor, ui_command_t *out);
/** @brief "role guest|operator|admin". */
bool ui_parse_role(const ui_words_t *w, ws_actor_t *actor);

/* --- Output --- */

/** @brief snprintf() for everything here: cuts what does not fit, and always ends the text. */
void ui_format(char *out, size_t size, const char *format, ...)
    __attribute__((format(printf, 3, 4)));

/** @brief One log line. kind: cmd, event, tick (once a second), or sim. level: ok, info, warn, err.
 */
void ui_log_text(uint32_t t_ms, const char *kind, const char *level, const char *name,
                 const char *text);
uint32_t ui_now(void);

/** @brief Log a formatted text with the time of the event. */
#define ui_log_at(t_ms, kind, level, name, ...)                                                    \
    do {                                                                                           \
        char ui_text[320];                                                                         \
        ui_format(ui_text, sizeof(ui_text), __VA_ARGS__);                                          \
        ui_log_text((t_ms), (kind), (level), (name), ui_text);                                     \
    } while (false)
/** @brief The same with the time now. */
#define ui_log(kind, level, name, ...) ui_log_at(ui_now(), (kind), (level), (name), __VA_ARGS__)

/** @brief {"type":"profile"}: the custom profile. Nothing in plain text. */
void ui_print_custom_profile(const ws_profile_t *profile);
/** @brief One profile as a JSON object. */
void ui_print_profile(const ws_profile_t *profile);

typedef struct {
    const char *label; /**< "F1" */
    const char *text;
} ui_fault_t;
const ui_fault_t *ui_fault(ws_fault_code_t code);
const char *ui_phase_name(uint8_t phase);
const char *ui_validity_name(uint8_t validity);

/** @brief How the last run went, collected by ui_log_event(). */
typedef struct {
    const char *outcome; /**< "IDLE", "COMPLETED" or "ABORTED". */
    uint32_t run_ms;
    ws_temp_centi_c_t peak_centi_c;
} ui_result_t;

/** @brief Log one event. False if the page has no words for it. */
bool ui_log_event(uint32_t t_ms, uint8_t type, const char *source,
                  const ws_proto_message_t *message, ui_result_t *result);

/** @brief safety_monitor does not answer a refused ClearFault or ResetFault, so say what is left.
 */
void ui_log_faults_left(uint16_t before, uint16_t left, uint16_t latched);

/** @brief The slope over the last 5 s. */
typedef struct {
    ws_temp_centi_c_t temp[50];
    uint32_t t_ms[50];
    uint32_t count;
} ui_slope_t;
void ui_slope_add(ui_slope_t *slope, uint32_t t_ms, uint8_t validity, ws_temp_centi_c_t temp);

typedef struct {
    uint32_t t_ms;
    bool point; /**< Goes into the chart; once a second. */
    const ws_proto_telemetry_t *telemetry;
    const ws_proto_settings_t *settings;
    const ui_slope_t *slope;
    ui_result_t *result; /**< Kept up to date while a run is active. */
    uint32_t ssr_on_ms; /**< How long the SSR has been ON in total. */
    const char *link_health;
    ws_actor_t actor;
    void (*print_more)(void); /**< Adds ,"name":value pairs. May be NULL. */
} ui_frame_t;
void ui_print_frame(const ui_frame_t *frame);

#endif /* WS_UI_FRONT_H */
