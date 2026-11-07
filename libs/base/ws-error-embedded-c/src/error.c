/**
 * @file error.c
 * @brief Implementation of the ws-error value constructors.
 *
 * Deliberately trivial: constructing an error value is a struct fill and a
 * return by value — no allocation, no copying of strings, no global state.
 * Public contracts and doc comments live in <ws/error/error.h>.
 */
#include <ws/error/error.h>

#include <stddef.h> /* NULL */

ws_error_t ws_error_make(int32_t code, ws_severity_t severity,
                         const char *message, const char *source)
{
    ws_error_t err;
    err.code = code;
    err.message = message; /* stored verbatim: static storage only, never copied */
    err.source = source;   /* stored verbatim: static storage only, never copied */
    err.severity = severity;
    return err;
}

ws_error_t ws_error_ok(void)
{
    return ws_error_make(0, WS_SEVERITY_RECOVERABLE, NULL, NULL);
}
