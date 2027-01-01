/**
 * @file reflow_proto.h
 * @brief Send the oven's messages over a serial link, and read them back
 * (docs/protocol_host_link.md).
 *
 * Plain C17 without heap, hardware or operating system, for the STM32, the ESP32 and the computer.
 * A frame is COBS( header, payload, CRC-16 ) between two zero bytes. Encoded data and text contain
 * no zero byte, so a receiver finds the next frame after any damage, and console text may share the
 * line. Numbers are little-endian. Structs are never copied as they lie in memory: a table in
 * reflow_proto.c names every field that is sent.
 */
#ifndef WS_REFLOW_PROTO_H
#define WS_REFLOW_PROTO_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <reflow_messages.h>

#ifdef __cplusplus
extern "C" {
#endif

#define WS_PROTO_VERSION 1u
#define WS_PROTO_HEADER_SIZE 16u
#define WS_PROTO_MAX_PAYLOAD 128u
/** COBS adds one byte per 254, and a zero byte stands on either side. */
#define WS_PROTO_MAX_FRAME (WS_PROTO_HEADER_SIZE + WS_PROTO_MAX_PAYLOAD + 2u + 1u + 2u)

/** @brief Message numbers on the wire. Never reuse or renumber one. */
typedef enum {
    WS_PROTO_NONE = 0,

    /* The link itself. */
    WS_PROTO_KEEP_ALIVE = 0x01, /**< Computer to oven, once a second. No payload. */
    WS_PROTO_ACK = 0x02, /**< Oven to computer: the command reached its system. ws_proto_ack_t */
    WS_PROTO_GET_STATUS = 0x03, /**< Answered with info, settings and every profile. */
    WS_PROTO_DEVICE_INFO = 0x04, /**< ws_proto_device_info_t */
    WS_PROTO_TELEMETRY = 0x05, /**< ws_proto_telemetry_t, ten times a second. */
    WS_PROTO_SETTINGS = 0x06, /**< ws_proto_settings_t, once a second. */
    WS_PROTO_PROFILE = 0x07, /**< ws_profile_t */

    /* Commands: the payload is the bus command of the same name. */
    WS_PROTO_START_RUN = 0x20,
    WS_PROTO_ABORT_RUN = 0x21,
    WS_PROTO_SELECT_PROFILE = 0x22,
    WS_PROTO_SAVE_PROFILE = 0x23,
    WS_PROTO_OVERRIDE_SETPOINT = 0x24,
    WS_PROTO_CLEAR_FAULT = 0x25,
    WS_PROTO_RESET_FAULT = 0x26,
    WS_PROTO_SET_CONTROL_SETTINGS = 0x27,
    WS_PROTO_SET_SAFETY_LIMITS = 0x28,
    WS_PROTO_SET_TEMP_CAL = 0x29,

    /* Events: the payload is the bus event of the same name. */
    WS_PROTO_RUN_STARTED = 0x40,
    WS_PROTO_PHASE_CHANGED = 0x41,
    WS_PROTO_RUN_COMPLETED = 0x42,
    WS_PROTO_RUN_ABORTED = 0x43,
    WS_PROTO_SETPOINT_OVERRIDDEN = 0x44,
    WS_PROTO_PROFILE_SELECTED = 0x45,
    WS_PROTO_PROFILE_SAVED = 0x46,
    WS_PROTO_FAULT_RAISED = 0x47,
    WS_PROTO_FAULT_CLEARED = 0x48,
    WS_PROTO_COMMAND_REJECTED = 0x49,
    WS_PROTO_CONTROL_SETTINGS_CHANGED = 0x4A,
    WS_PROTO_SAFETY_LIMITS_CHANGED = 0x4B,
    WS_PROTO_TEMP_CAL_CHANGED = 0x4C,
    WS_PROTO_HEALTH_CHANGED = 0x4D,
    WS_PROTO_LINK_STATUS_CHANGED = 0x4E,
} ws_proto_type_t;

/** @brief Who sends or receives. Never reuse or renumber one. */
typedef enum {
    WS_PROTO_ANYONE = 0, /**< Unknown sender, or a message for everyone. */
    WS_PROTO_HOST = 1, /**< The computer. */
    WS_PROTO_TEMP_SAMPLING = 2,
    WS_PROTO_SAFETY_MONITOR = 3,
    WS_PROTO_OVEN_CONTROL = 4,
    WS_PROTO_HOST_LINK = 5,
} ws_proto_endpoint_t;

#define WS_PROTO_FLAG_EXPECTS_RESPONSE 0x01u

typedef struct {
    uint8_t type; /**< ws_proto_type_t */
    uint8_t source; /**< ws_proto_endpoint_t */
    uint8_t target; /**< ws_proto_endpoint_t */
    uint8_t flags; /**< WS_PROTO_FLAG_... */
    uint16_t sequence; /**< Counts the sender's frames, so a gap shows a lost one. */
    uint32_t correlation_id; /**< Chosen by the sender of a command; every answer repeats it. */
    /** The oven's clock: when this happened. In a command: the newest time seen from the oven. */
    ws_time_ms_t time_ms;
} ws_proto_header_t;

/* --- Payloads that exist only on the link --- */

typedef struct {
    uint8_t type; /**< The command that arrived. */
} ws_proto_ack_t;

typedef struct {
    ws_actor_t actor;
} ws_proto_get_status_t;

typedef struct {
    uint8_t protocol; /**< WS_PROTO_VERSION of the firmware. */
    char firmware[16];
    char board[20];
    char reset_cause[40];
} ws_proto_device_info_t;

#define WS_PROTO_TLM_RUN_ACTIVE 0x01u
#define WS_PROTO_TLM_WANTS_HEAT 0x02u
#define WS_PROTO_TLM_SSR_ON 0x04u /**< Read back from the pin. */
#define WS_PROTO_TLM_OVERRIDDEN 0x08u
#define WS_PROTO_TLM_TUNING 0x10u
#define WS_PROTO_NO_SAMPLE 0xFFu /**< validity before the first reading. */

typedef struct {
    ws_temp_centi_c_t temp_centi_c;
    ws_temp_centi_c_t raw_centi_c; /**< Without the calibration offset. */
    ws_temp_centi_c_t internal_centi_c; /**< Cold junction. */
    ws_temp_centi_c_t setpoint_centi_c;
    ws_temp_centi_c_t target_centi_c; /**< Of the current segment. */
    ws_temp_centi_c_t peak_centi_c;
    uint32_t run_ms;
    uint16_t fault_mask; /**< Bit n is ws_fault_code_t n. */
    uint16_t latched_mask; /**< The ones that need ResetFault. */
    uint16_t duty_permille;
    uint16_t bad_frames; /**< Damaged or malformed frames the oven received; wraps. */
    uint16_t rx_lost; /**< Received data the oven had to drop; wraps. */
    uint8_t validity; /**< ws_temp_sample_validity_t, or WS_PROTO_NO_SAMPLE. */
    uint8_t flags; /**< WS_PROTO_TLM_... */
    uint8_t phase; /**< ws_profile_phase_t */
    uint8_t profile_id;
    uint8_t selected_id;
    uint8_t segment_index;
    uint8_t temp_health; /**< ws_health_t, also the next two. */
    uint8_t safety_health;
    uint8_t oven_health;
} ws_proto_telemetry_t;

typedef struct {
    ws_pid_gains_t gains;
    ws_safety_limits_t limits;
    ws_temp_centi_c_t cal_offset_centi_c;
    ws_temp_centi_c_t max_target_centi_c; /**< A profile may not ask for more now. */
    uint16_t max_ramp_centi_c_per_s;
    uint16_t window_ms;
    uint8_t usable_profiles; /**< Bit n: profile id n can be started. */
} ws_proto_settings_t;

/** @brief Any decoded message: use the member that belongs to the type of the frame. */
typedef union {
    ws_proto_ack_t ack;
    ws_proto_get_status_t get_status;
    ws_proto_device_info_t device_info;
    ws_proto_telemetry_t telemetry;
    ws_proto_settings_t settings;
    ws_profile_t profile;
    ws_profile_cmd_t profile_cmd; /**< StartRun, SelectProfile */
    ws_abort_run_cmd_t abort_run;
    ws_save_profile_cmd_t save_profile;
    ws_override_setpoint_cmd_t override_setpoint;
    ws_fault_cmd_t fault_cmd; /**< ClearFault, ResetFault */
    ws_set_control_settings_cmd_t set_control_settings;
    ws_set_safety_limits_cmd_t set_safety_limits;
    ws_set_temp_cal_cmd_t set_temp_cal;
    ws_run_started_msg_t run_started;
    ws_phase_changed_msg_t phase_changed;
    ws_run_completed_msg_t run_completed;
    ws_run_aborted_msg_t run_aborted;
    ws_setpoint_overridden_msg_t setpoint_overridden;
    ws_profile_event_t profile_event; /**< ProfileSelected, ProfileSaved */
    ws_fault_event_t fault_event; /**< FaultRaised, FaultCleared */
    ws_command_rejected_msg_t command_rejected;
    ws_control_settings_changed_msg_t control_settings_changed;
    ws_safety_limits_changed_msg_t safety_limits_changed;
    ws_temp_cal_changed_msg_t temp_cal_changed;
    ws_health_changed_msg_t health_changed;
    ws_link_status_msg_t link_status;
} ws_proto_message_t;

/* --- Message table --- */

/** @brief Name of a message, for example "StartRun". Never NULL. */
const char *ws_proto_type_name(uint8_t type);
/** @brief Number of a bus message name, or WS_PROTO_NONE if it is not sent over the link. */
uint8_t ws_proto_type_id(const char *name);
/** @brief Name of a system, for example "oven_control". Never NULL. */
const char *ws_proto_endpoint_name(uint8_t endpoint);
uint8_t ws_proto_endpoint_id(const char *name);
/** @brief Is this one of the commands that are meant for the oven's systems? */
bool ws_proto_is_command(uint8_t type);
/** @brief Size of the struct that belongs to @p type; 0 if there is none or it is unknown. */
size_t ws_proto_message_size(uint8_t type);
/** @brief The actor inside a decoded message, or NULL if that type carries none. */
const ws_actor_t *ws_proto_actor(uint8_t type, const ws_proto_message_t *message);

/* --- Sending --- */

/**
 * @brief Build a whole frame, ready to send. WS_PROTO_MAX_FRAME bytes are always enough.
 * @param message The struct that belongs to header->type, or NULL if it has none.
 * @return Number of bytes, or 0 for an unknown type, a missing message or too little room.
 */
size_t ws_proto_encode(const ws_proto_header_t *header, const void *message, uint8_t *out,
                       size_t cap);

/* --- Receiving --- */

typedef enum {
    WS_PROTO_RX_NOTHING = 0, /**< Keep going. */
    WS_PROTO_RX_FRAME, /**< A frame that arrived intact. */
    WS_PROTO_RX_MALFORMED, /**< Not a frame: text, another version, or cut off. */
    WS_PROTO_RX_CRC_MISMATCH, /**< A frame that was damaged on the way. */
} ws_proto_rx_result_t;

typedef struct {
    ws_proto_header_t header;
    uint8_t length;
    uint8_t payload[WS_PROTO_MAX_PAYLOAD]; /**< As sent; see ws_proto_decode(). */
} ws_proto_frame_t;

/** @brief Zero-initialize before use. */
typedef struct {
    uint8_t buf[WS_PROTO_MAX_FRAME];
    size_t len;
    bool too_long;
} ws_proto_rx_t;

/** @brief Feed one received byte. @p out is only written for WS_PROTO_RX_FRAME. */
ws_proto_rx_result_t ws_proto_rx_push(ws_proto_rx_t *rx, uint8_t byte, ws_proto_frame_t *out);

/**
 * @brief Turn the payload of a frame into its struct.
 *
 * Names inside the struct (the command of CommandRejected, the system of HealthChanged) point to
 * static strings. Does not judge values: that is up to the system that handles the message.
 * @return false if the type is unknown, the length is wrong, or a text is not printable.
 */
bool ws_proto_decode(const ws_proto_frame_t *frame, ws_proto_message_t *message);

/** @brief CRC-16/CCITT-FALSE: polynomial 0x1021, start 0xFFFF. */
uint16_t ws_proto_crc16(const uint8_t *data, size_t len);

#ifdef __cplusplus
}
#endif

#endif /* WS_REFLOW_PROTO_H */
