/**
 * @file error.h
 * @brief Typed error values for embedded C — the ws-error base library.
 *
 * Failures in this firmware family are VALUES, never exceptions and never
 * crashes: a fallible operation returns a small struct carrying (a) a numeric
 * code, (b) an optional static message, (c) an optional static source string
 * naming the origin, and (d) a severity. Callers branch on failure and route
 * (retry, degrade, or halt) — the library never aborts, never throws, and
 * never writes to errno.
 *
 * The library is heap-free and zero-dependency (C17 core only): message and
 * source are pointers to STATIC storage (string literals in flash/rodata);
 * the library never copies, allocates, or frees them. Each system defines its
 * own numeric code catalog with WS_<NAME>_OK = 0 first; ws_error_t is the
 * shared value type those catalogs map into.
 *
 * Consumers include this header as <ws/error/error.h>.
 */
#ifndef WS_ERROR_H
#define WS_ERROR_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Severity classes of an error value (fixed set).
 *
 * - WS_SEVERITY_RECOVERABLE — the caller may retry or fall back; the
 *   operation can still succeed on a later attempt.
 * - WS_SEVERITY_DEGRADED — continue with reduced capability; the system is
 *   up but impaired (health reporting reflects it).
 * - WS_SEVERITY_FATAL — the system cannot continue.
 */
typedef enum {
    WS_SEVERITY_RECOVERABLE = 0, /**< Retry or fall back. */
    WS_SEVERITY_DEGRADED = 1,    /**< Continue with reduced capability. */
    WS_SEVERITY_FATAL = 2        /**< Cannot continue. */
} ws_severity_t;

/**
 * @brief A typed error value: code + optional message + optional source + severity.
 *
 * Returned BY VALUE from fallible operations (the operation's result, when
 * there is one, travels in an out-parameter). Copying the struct is cheap and
 * safe: message and source are pointers to static storage owned by nobody.
 */
typedef struct {
    int32_t code;           /**< Per-system numeric code; 0 means success. */
    const char *message;    /**< Optional message (static string literal only), NULL when absent. */
    const char *source;     /**< Optional origin name (static string literal only), NULL when absent. */
    ws_severity_t severity; /**< Severity class; meaningful for failures. */
} ws_error_t;

/*
 * Success convention: code 0 means success. Every per-system code catalog
 * declares its OK enumerator as 0 (e.g. WS_GPIO_OK = 0), so WS_OK/WS_FAILED
 * work generically on any ws_error_t regardless of which system produced it.
 */

/**
 * @brief True (non-zero) when the error value @p x represents success (code 0).
 *
 * Takes the error VALUE, not a pointer. Usable in `if (!WS_OK(err))` style.
 * Evaluates @p x exactly once.
 */
#define WS_OK(x) ((x).code == 0)

/**
 * @brief True (non-zero) when the error value @p x represents failure (code != 0).
 *
 * Complement of WS_OK(). Takes the error VALUE, not a pointer. Usable in
 * `if (WS_FAILED(err))` style. Evaluates @p x exactly once.
 */
#define WS_FAILED(x) ((x).code != 0)

/**
 * @brief Construct an error value from its parts.
 *
 * @param code     Per-system numeric code (0 = success); cast from a per-system
 *                 enumerator when starting from one.
 * @param severity Severity class of the failure (ignored for success values).
 * @param message  Optional static message string literal, or NULL when absent.
 *                 MUST have static storage duration — the library stores the
 *                 pointer verbatim and never copies.
 * @param source   Optional static source string literal naming the origin
 *                 (e.g. "ws_gpio"), or NULL when absent. Same static-storage
 *                 rule as @p message.
 * @return The error value by value.
 */
ws_error_t ws_error_make(int32_t code, ws_severity_t severity,
                         const char *message, const char *source);

/**
 * @brief The canonical success value: code 0, no message, no source.
 *
 * The severity of a success value is WS_SEVERITY_RECOVERABLE (the neutral
 * class); WS_OK/WS_FAILED look at the code only. Equivalent to
 * `ws_error_make(0, WS_SEVERITY_RECOVERABLE, NULL, NULL)`.
 */
ws_error_t ws_error_ok(void);

/**
 * @brief Declare a per-system error-code enum that maps into ws_error_t.
 *
 * Convenience macro (header-only, no linkage cost): expands to a typedef'd
 * enum whose first member is the OK enumerator forced to 0 — the family's
 * WS_<NAME>_OK = 0 convention — followed by the failure codes. The enum maps
 * into ws_error_t through ws_error_make((int32_t)code, ...) and reads back
 * from ws_error_t::code, which is exactly the round trip the success
 * convention relies on.
 *
 * Example:
 * @code
 * WS_ERROR_DECLARE(ws_gpio_err_t, WS_GPIO_OK,
 *                  WS_GPIO_BAD_PIN, WS_GPIO_BAD_CONFIG);
 *
 * ws_error_t err = ws_error_make((int32_t)WS_GPIO_BAD_PIN,
 *                                WS_SEVERITY_RECOVERABLE,
 *                                "pin out of range", "ws_gpio");
 * if (WS_FAILED(err)) { ... }
 * @endcode
 *
 * @param enum_type     The enum type name to declare (e.g. ws_gpio_err_t).
 * @param ok_enumerator The OK enumerator name (e.g. WS_GPIO_OK); forced to 0.
 * @param ...           One or more failure-code enumerators
 *                      (e.g. WS_GPIO_BAD_PIN, WS_GPIO_BAD_CONFIG).
 */
#define WS_ERROR_DECLARE(enum_type, ok_enumerator, ...) \
    typedef enum {                                      \
        ok_enumerator = 0,                              \
        __VA_ARGS__                                     \
    } enum_type

#ifdef __cplusplus
}
#endif

#endif /* WS_ERROR_H */
