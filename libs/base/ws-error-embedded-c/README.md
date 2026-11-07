# ws-error-embedded-c

Typed error values for embedded C — the ws-error base library.

> **Workshop copy.** This library lives under `libs/base/` for authoring and
> standalone testing only; the reflow_oven project build never consumes it
> directly. Promotion (push to the `ws-base-libs` org, tag, `deps.json` entry,
> fetch to `third_party/`, remove this workshop copy) is a separate follow-up
> task, currently **blocked on org creation**.

## Purpose

Failures in this firmware family are **values**, never exceptions and never
crashes. A fallible operation returns a small struct carrying:

1. a numeric **code** (per-system catalog, `WS_<NAME>_OK = 0` for success),
2. an optional static **message**,
3. an optional static **source** string naming the origin,
4. a **severity** class.

Callers branch on failure and route. The library is:

- **Heap-free** — message/source are pointers to static storage (string
  literals); nothing is allocated, copied, or freed.
- **Zero-dependency** — C17 core only (`stdint.h`; the implementation uses
  `stddef.h` for `NULL`).
- **No thread assumptions, no global state, no `errno`** — every value is
  self-contained and freely copyable.

Severity classes (fixed):

| Class | Meaning |
|---|---|
| `WS_SEVERITY_RECOVERABLE` | Retry or fall back; the operation can still succeed later. |
| `WS_SEVERITY_DEGRADED` | Continue with reduced capability; system up but impaired. |
| `WS_SEVERITY_FATAL` | The system cannot continue. |

## Quick start

```c
#include <ws/error/error.h>

/* Per-system code catalog: OK = 0 first, then failure codes. */
WS_ERROR_DECLARE(ws_gpio_err_t, WS_GPIO_OK,
                 WS_GPIO_BAD_PIN, WS_GPIO_BAD_CONFIG);

/* Fallible operation: error returned by value, result via out-param. */
ws_error_t ws_gpio_write(int pin, int level, int *out_actual);

ws_error_t err = ws_gpio_write(13, 1, &actual);
if (!WS_OK(err)) {
    if (err.severity == WS_SEVERITY_FATAL) {
        halt(err.message ? err.message : "gpio fatal");
    }
    return err; /* route upward: retry/fallback decides at the caller */
}
```

Build and test standalone:

```sh
cmake -S . -B build
cmake --build build
ctest --test-dir build --output-on-failure
```

## API reference

All public symbols are declared in `<ws/error/error.h>` (include guard
`WS_ERROR_H`). Prefixes: `ws_` for functions/types, `WS_` for macros/enums.

### `ws_severity_t`

```c
typedef enum {
    WS_SEVERITY_RECOVERABLE = 0,
    WS_SEVERITY_DEGRADED = 1,
    WS_SEVERITY_FATAL = 2
} ws_severity_t;
```

The fixed severity classes (see table above).

### `ws_error_t`

```c
typedef struct {
    int32_t code;           /* per-system numeric code; 0 means success */
    const char *message;    /* optional, static storage only, NULL when absent */
    const char *source;     /* optional, static storage only, NULL when absent */
    ws_severity_t severity; /* severity class */
} ws_error_t;
```

Returned by value. Copying the struct is cheap and safe — message/source are
static pointers owned by nobody.

### `ws_error_make`

```c
ws_error_t ws_error_make(int32_t code, ws_severity_t severity,
                         const char *message, const char *source);
```

Constructs an error value from its parts. `message`/`source` may be `NULL`
(absent). `severity` is stored verbatim; it is ignored by `WS_OK`/`WS_FAILED`
(see Quirks). Cast per-system enumerators to `int32_t` when constructing.

### `ws_error_ok`

```c
ws_error_t ws_error_ok(void);
```

The canonical success value: `code == 0`, `message == NULL`,
`source == NULL`, severity `WS_SEVERITY_RECOVERABLE` (the neutral class).
Equivalent to `ws_error_make(0, WS_SEVERITY_RECOVERABLE, NULL, NULL)`.

### `WS_OK(x)` / `WS_FAILED(x)`

```c
#define WS_OK(x)     ((x).code == 0)
#define WS_FAILED(x) ((x).code != 0)
```

True when the error value `x` represents success / failure. Take the value,
not a pointer; evaluate `x` exactly once. Usable in `if (!WS_OK(err))` style.

### `WS_ERROR_DECLARE(enum_type, ok_enumerator, ...)`

Header-only convenience macro for declaring a per-system code enum that maps
into `ws_error_t`:

```c
WS_ERROR_DECLARE(ws_sensor_err_t, WS_SENSOR_OK,
                 WS_SENSOR_TIMEOUT, WS_SENSOR_NO_DEVICE);
```

expands to

```c
typedef enum {
    WS_SENSOR_OK = 0,
    WS_SENSOR_TIMEOUT,
    WS_SENSOR_NO_DEVICE
} ws_sensor_err_t;
```

The OK enumerator is forced to `0` — the family convention that makes
`WS_OK`/`WS_FAILED` work generically. Codes map into `ws_error_t` through
`ws_error_make((int32_t)code, ...)` and read back unchanged from
`ws_error_t::code` (an `int32_t`) — that round trip is what the success
convention relies on.

## Config reference

**None.** This library has no configuration: no compile-time options, no
macros to define before including, no runtime initialization. It is
compile-and-link only.

## Quirks

- **`message` and `source` MUST be static literals.** The library stores the
  pointers verbatim — it does **not** copy the strings. Passing a stack buffer
  or any heap/temporary string yields a dangling pointer once the buffer goes
  out of scope. Use string literals (`"pin out of range"`); `NULL` means
  absent.
- **Success is `code == 0`, full stop.** `WS_OK`/`WS_FAILED` look at the code
  only; the `severity` of a success value is meaningless (the canonical
  `ws_error_ok()` sets it to `WS_SEVERITY_RECOVERABLE`). Every per-system
  catalog must declare its OK enumerator as `0`.
- **`WS_OK`/`WS_FAILED` take a struct value, not a pointer** — use `WS_OK(err)`,
  not `WS_OK(*p)` unless `p` points at a live `ws_error_t`.
- **Codes are `int32_t`; per-system codes are enums.** Cast when constructing
  (`ws_error_make((int32_t)WS_GPIO_BAD_PIN, ...)`) to stay warning-clean under
  strict conversion policies; comparisons like `err.code == (int32_t)WS_GPIO_BAD_PIN`
  round-trip exactly. Negative codes are permitted and are failures.
- **No failure channel besides the return value.** No `errno`, no `bool`
  returns from fallible operations, no asserts that abort in production. The
  caller always decides.
