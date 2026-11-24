# embedded_c_tech_spec.md — Language Specification (Embedded C / CMake)

This document specifies how a firmware project built on this family of specs is realized in **Embedded C with CMake as its build system**: the C dialect and discipline, toolchain, naming, include mechanics, error-value form, interface signatures, code generation, dependency-manifest mechanics, and concrete build and layout mechanics. It is a **language spec** of the layered set and is read **alongside** `base_tech_spec.md` and the architecture spec it pairs with — for firmware, `embedded_system_spec.md` — never instead of either. The base and the architecture spec state the rules; this spec states how Embedded C/CMake realizes them.

This document is **language-bound on purpose and domain-free**. It fixes Embedded C/CMake mechanics — the standard, the prefix model, the include roots, the CMake targets, the `deps.json` consumption path — and never a product or a domain: no system responsibility, no business type, no user-facing feature appears here. Every name a code block or tree contains (paths, symbol names, CMake targets) is normative for the mechanics it illustrates; the domain names a project fills in beside them come from `project_understanding.md`.

It applies to every project whose firmware is written in C. When a project contains no C firmware, this document is ignored in its entirety. (A product with a host-side C++ application carries `cpp23_tech_spec.md` for that side — one language spec per language, never bundled.)

Per-project answers flow in one direction: the universal mechanics are fixed here, and the toolchain decision points this spec defers (§14) are answered once at planning time and recorded in `project_understanding.md`, from which they become the project's canonical command set. Nothing downstream re-opens them.

One boundary sentence closes the set: the base and architecture specs state the rules; this spec states how Embedded C/CMake realizes them.

## 0. Document Map — How This Spec Joins the Set

Realizes base_tech_spec.md §1. The set assembles per project in three layers — **base** (always), one **language spec** per language the project is written in, then **the architecture spec** the project matches. This file is the language layer (1b) for Embedded C:

| # | Document | Path | Scope | Created |
|---|---|---|---|---|
| 1a | base_tech_spec.md | `docs/base_tech_spec.md` | Language-agnostic shared ideas — process, principles, contracts, planning | Once, reused; mandated in every set |
| 1b | embedded_c_tech_spec.md (this doc) | `docs/embedded_c_tech_spec.md` | Embedded C/CMake realization of the base — standards, toolchain, naming, include mechanics, build mechanics | Once, reused; in the set for every C firmware project |
| 1c | embedded_system_spec.md | `docs/embedded_system_spec.md` | Universal embedded architecture — components, systems, communication, RTOS policy, HAL strategy, workspaces | Once, reused |
| 1c | peer architecture specs & companions (e.g. `hardware_tech_spec.md` for custom hardware, `system_architecture_spec.md` for a host-side application, `web_ui_tech_spec.md` for a browser UI) | `docs/…` | Matched per project surface | Once, reused |

A project written in several languages carries several language specs — one per language, never bundled. A multi-language project closes the language layer only when every project language has a spec.

**What this spec does NOT create.** No new per-project doc, no new log, no parallel plan. Its only per-project trace is the toolchain answers it defers, recorded in `project_understanding.md` (§14) exactly like every other planning answer. Everything else here is written once and reused.

**Self-sufficiency.** Every accepted doc carries everything needed to use it; this spec never says "see the conversation". Cross-references of the form `embedded_system_spec.md §N` use that document's stable section numbers, `base_tech_spec.md §N` the base's; internal `§N` references are to this document. A statement that contradicts an accepted doc is context pollution and is wrong.

---

## 1. Scope & Boundaries

This spec owns the **Embedded C/CMake mechanics** of the family — the concrete realization of every rule the base and architecture specs state:

| Owned here | Realization |
|---|---|
| Language & dialect | C17, freestanding discipline, fixed-width types, forbidden constructs (§2) |
| Toolchain | CMake + toolchain files, presets, task scripts, workspace integration, size/stack reporting (§3, §14) |
| Naming | `ws_` symbol prefix, `ws-<name>-embedded-c` libs/targets, type/enum/macro naming (§4) |
| Include mechanics | The two authored roots, spellings, the include-rules table, internal headers (§5) |
| Error-type form | `ws_*_error_t` structs, `WS_ERROR_TYPE`, out-param results (§6) |
| Interface signatures | `ws_isystem_t`, `ws_app_*` — the exact C surfaces (§7, §8) |
| Code generation | `user_types.h` assembly, guards, build dependency wiring (§8) |
| Manifest mechanics | `deps.json` fields and how CMake consumes them (§10) |
| Build/test mechanics | CMake targets, link forms, standalone lib builds, host test build (§3, §11) |
| Concrete layout | The Embedded C/CMake entries of the project tree (§12) |

This spec **never** decides: which systems exist, what their contracts are, which components are on the board, how messages flow, or which RTOS/graphics/filesystem the product uses — that is architecture, fixed by `embedded_system_spec.md` and per project in `project_understanding.md`; and never how work is organised — doc creation, planning, briefs, gates, git, agents are `base_tech_spec.md`'s rules, realized for firmware in `embedded_system_spec.md` §17.

> **Good** — this spec fixes the shape of the lifecycle call: `ws_system_error_t (*initialize)(void *self, const char *config_path, const char *user_overrides)` (§7). **Bad** — this spec decides which systems implement it or what `initialize()` means for a sampling system: that is architecture and domain, and lives one layer up.

## 2. Language & Standards

Realizes embedded_system_spec.md §2–§3 and its deterministic-memory principle. The project targets **C17** (ISO/IEC 9899:2018) in its freestanding discipline:

- **Freestanding subset on target.** The headers the firmware may rely on are the freestanding set plus a small hosted allowance: `<stdint.h>`, `<stddef.h>`, `<stdbool.h>`, `<stdalign.h>`, `<string.h>`, `<assert.h>`, `<stdatomic.h>`. Anything beyond that (a `printf`, a `malloc`, a filesystem) comes from a pinned minimal libc or a base lib — never from "the toolchain happens to have it" (D9 decides which).
- **C23 features are gated on the pinned toolchain** (§14, D1). Where the pinned compiler fully supports a C23 feature (`typeof`, `auto`, attributes), a project may adopt it deliberately and record it — never as an accident of whichever compiler a developer installed.
- **Fixed-width types everywhere.** `uint8_t`, `int32_t`, `uint32_t` ticks — never bare `int`, `long`, or `char` for anything that crosses a header, a queue, or a wire. `size_t` only for sizes of in-memory objects.
- **Designated initializers** for every config struct and const table (§8 mechanics): `k_uart2_cfg = { .baud = 115200, .tx_pin = WS_PIN_A2 }` — readable, order-independent, warning-checked.
- **`static` is the default linkage.** Every function and object that is not in a public header is `static`. Public symbols carry the `ws_` prefix (§4).
- **`const` is the default mutability.** Config tables, policy values, message type names, and lookup tables live in flash as `const`. `volatile` appears only where hardware or an ISR genuinely requires it — never as a substitute for a critical section.
- **No variable-length arrays, no recursion, no dynamic allocation** (the last is `embedded_system_spec.md` §3's rule; its C spelling is: no `malloc`/`free`/`realloc` anywhere in the image — a heap is an escalation the lead approves, never a libc choice).
- **`_Static_assert` on every structural assumption**: message sizes, queue slot fit, flash region bounds, config enum ranges.
- **Header guards are named `#ifndef`/`#define`/`#endif`** — never `#pragma once`. This is what makes generated concatenated headers (§8.5) safe by construction.

> **Good** — one dialect, typed and static. **Bad** — bare types and hidden linkage:
> ```c
> ws_uart_error_t ws_uart2_send(const uint8_t *buf, size_t n);  // Good: ws_ prefix, fixed-width, error value
> static ws_uart_error_t s_uart2_flush(void);                  // Good: file-local helper keeps static + s_ prefix
> int send(char *b, int n);                                    // Bad: bare types, no prefix, no error value
> ```

## 3. Toolchain, Presets & Automation

Realizes embedded_system_spec.md §15 (canonical command set and containerized workspace). This spec mandates **CMake with a toolchain file per device family** and deliberately does **not** mandate a specific compiler version, preset layout, probe tooling, or script set — those are project decisions with project-scale consequences, answered at planning time (§14) and recorded in `project_understanding.md` as the project's **canonical command set**, used verbatim by humans, agents, CI, docs, and the workspace (embedded_system_spec.md §15):

- **Compiler & toolchain files (D2)** — one pinned compiler per family and one CMake toolchain file per family under `cmake/` (`cmake/toolchain-arm-none-eabi.cmake`, …), pinning the compiler triple and the CPU/ABI flags. No flag combination may live outside the toolchain file and the presets.
- **CMake presets (D3)** — `CMakePresets.json` with named presets for **both** host builds and target cross-builds: at minimum `host-debug` / `host-release` **and** `target-debug` / `target-release` (referencing `cmake/toolchain-<family>.cmake`), per board where the project has several. Presets are the single vocabulary for configure/build flags — neither `README.md`, `scripts/build.sh`, nor CI ever falls back to raw `cmake -DCMAKE_TOOLCHAIN_FILE=...` flags.
- **Build directory layout (D4)** — one directory per preset (and board) under `build/`, so "clean a preset" is `rm -rf build/<preset>` and never deletes another preset's artifacts.
- **Task automation scripts (D5)** — every recurring task wrapped under `scripts/`: `build.sh`, `test.sh` (host tests), `flash.sh`, `debug.sh`, `monitor.sh`, `format.sh`, `lint.sh`. Briefs, user-test checklists, and CI invoke the scripts — never raw underlying commands. Scripts run through the project's workspace container (embedded_system_spec.md §15).
- **Size and stack reporting (D6)** — every target build emits flash/RAM usage (Berkeley `text + data` = flash; `data + bss` = RAM) and, where enabled, per-object stack usage into the build directory and prints a summary. Where the project sets budgets (embedded_system_spec.md §16), the build fails on breach — that is gate 1's embedded spelling of "build passes".
- **Host test build (D7)** — a second CMake build compiles the systems and base libs **natively** against the fake HAL (embedded_system_spec.md §16) and runs the unit tests on the host; optional sanitizers belong to this build only. The target build and the host build share sources and differ only in toolchain file and HAL implementation.
- **Static analysis (D8)** — `clang-tidy` and/or `cppcheck` pinned in the workspace image and invoked via `scripts/lint.sh`; warnings are gate-1 facts.
- **Warning policy (D10)** — `-Wall -Wextra -Werror` on every target, host and target builds alike, plus `-Wconversion` where the project opts in. It is gate 1's definition of "build passes".
- **README surface (D13)** — `README.md` presents the canonical command set and never invents its own invocations.

Good — one canonical command set everywhere:

```text
README, task briefs, user-test checklists, and CI all say:
  scripts/build.sh debug      # configure+build in the provider workspace container
  scripts/test.sh debug       # host unit tests
  scripts/flash.sh            # flash + verify + report
```

Bad — every surface invents its own invocation:

```text
README:      arm-none-eabi-gcc -mcpu=cortex-m4 ... (20 flags)
CI:          cmake -B out -DCMAKE_BUILD_TYPE=Debug
a task brief: make BOARD=foo DEBUG=1
# Three builds, three flag sets, no one can reproduce anyone else's image.
```

## 4. Naming & Prefix Convention

Realizes embedded_system_spec.md §14 and base §8 (lib naming, uniform consumption) in C. C has no namespaces; the prefix is the namespace. The root prefix is `ws_` (workspace) — chosen so base libs stay reusable in any C firmware project; a different root is a global find-and-replace. The naming surface is fixed:

| Artefact | Name | Example |
|---|---|---|
| Public function | `ws_<module>_<verb>[_<object>]` | `ws_uart_send`, `ws_sensor_read`, `ws_app_start` |
| Public type | `ws_<name>_t` | `ws_bus_t`, `ws_sample_t`, `ws_i2c_t` |
| Error code enum | `ws_<name>_err_t`, members `WS_<NAME>_<CODE>`, `WS_<NAME>_OK = 0` | `ws_sensor_err_t`, `WS_SENSOR_TIMEOUT` |
| Error value | `ws_<name>_error_t` via `WS_ERROR_TYPE` (§6) | `ws_sensor_error_t` |
| Enum type | `ws_<name>_t`, members `WS_<NAME>_<MEMBER>` | `ws_health_t`, `WS_HEALTH_DEGRADED` |
| Macro / compile-time config | `WS_<NAME>` | `WS_CFG_UART2_BAUD`, `WS_MAX_SYSTEMS` |
| Header guard | `WS_<PATH>_H` | `WS_WS_SENSOR_SENSOR_H`, `WS_USER_API_H` |
| Public header | `<name>.h` under `include/ws/<name>/` | `<ws/error/error.h>`, `<ws/bus/bus.h>` |
| HAL header | `<peripheral>.h` under `include/ws/hal/<family>/` | `<ws/hal/stm32f4/gpio.h>` |
| Base lib repo/target | `ws-<name>-embedded-c` (HAL: `ws-hal-<family>-embedded-c`, base §8) | `ws-error-embedded-c`, `ws-bus-embedded-c`, `ws-hal-stm32f4-embedded-c` |
| System shared types | `<name>_types.h` | `<systems/sampling/sampling_types.h>` |
| System behavior | `<name>_system.h` | `<systems/sampling/sampling_system.h>` |
| Interface header | `isystem.h` | `include/system/isystem.h` |
| Board startup contract | `board.h` (`ws_board_init`) | `include/system/board.h` (impl: `boards/<board>/board_init.c`) |
| File-static object/function | `s_<name>` | `s_bus`, `s_sample_count` |
| Const table / policy | `k_<name>` | `k_uart2_cfg`, `k_policy_fast` |
| Internal headers | under `src/details/` | `src/details/systems/sampling/` |

> **Good** — prefixed, typed, consistent. **Bad** — colliding global names and bare enums:
> ```c
> ws_sensor_error_t ws_sensor_read(ws_sensor_t *s, ws_sample_t *out);  // Good
> int readSensor(Sensor *s, Sample *out);                              // Bad: no prefix, no error value
> enum { OK, FAIL };                                                   // Bad: OK will collide with something, everywhere
> ```

## 5. Include Mechanics

Realizes base §4 and embedded_system_spec.md §2 (public/internal split; registers only in the HAL). The project enforces a clean two-way split at the top of the include tree — physical, enforced by CMake include-path scoping plus a generated header (§8), never by convention.

### 5.1 The two include roots

```
include/
├── user/                           ★ USER CONTRACT — only app/main.c uses this
│   └── user_api.h                  ★ The only authored header main.c may include
│
└── system/                          ★ INTERNAL — used by systems + app impl
    ├── isystem.h                   — base system interface (§7)
    ├── board.h                     — boot-only board init contract (`ws_board_init`, §8.2)
    └── systems/                    — system public headers
        ├── sampling/
        │   ├── sampling_types.h    — shared types (other systems may include)
        │   └── sampling_system.h   — behavioral interface (only app impl includes)
        ├── storage/
        │   ├── storage_types.h
        │   └── storage_system.h
        └── ...
```

Physical location note: the `ws/` root is never authored under `include/`. Base libs — ours and external alike — are pinned in `deps.json`, materialised into `$WS_ROOT/ws-libs/<name>/` by `sync` (§10), and **linked** into the build (never copied into the project's source tree — base §3). Each dependency's `include/` directory joins the consuming target's include path, so consumers include `<ws/<name>/...>` (and for HAL libs `ws-hal-<family>-embedded-c`, `<ws/hal/<family>/<periph>.h>`) identically to any third-party lib. A lib under development in the workshop (`libs/base/ws-<name>-embedded-c/`, §11) is never on the project's include path. Because materialised repos preserve the identical internal layout, no consumer include statement ever changes across version bumps.

### 5.2 Include rules

Each include tree is its own root — no shared parent directory is ever on the path, so an include spelling carries no tree prefix: `include/user/` yields `<user_api.h>`, `include/system/` yields `<isystem.h>`, `<board.h>`, and `<systems/<name>/...>`, and each linked lib's `include/` yields `<ws/<name>/...>` (or `<ws/hal/<family>/...>` for HAL libs). A spelling like `<user/...>` or `<system/...>` never appears — those would require a shared root and make the split unenforceable.

| Code location | May include from include/user/ + generated types | May include from include/system/ | May include `<ws/hal/...>` |
|---|---|---|---|
| app/main.c (user firmware) | YES | NO — enforced by CMake (§8.6) | NO |
| src/app/app_api.c (app impl) | YES (it implements user_api.h) | YES (incl. `<board.h>`) | NO — enforced by CMake (§8.6); boot-time board/clock setup lives in `boards/<board>/board_init.c` |
| boards/<board>/board_init.c (board target `ws_board`) | NO | ONLY `<board.h>` (its own contract) | YES — boot-only clock, pin, and board bring-up called once from `ws_app_start()` |
| src/systems/<name>/*.c (system impl) | NO | YES — base libs + other systems' `*_types.h` only | YES — through `<ws/hal/<family>/<periph>.h>` only |
| libs/base/ws-<name>-embedded-c/src/*.c (base lib impl, workshop) | NO | NO — only its own `include/` and composed base libs' `ws/` headers (§11) | HAL libs only from `ws-hal-<family>-embedded-c`'s own sources |

Good — a system consumes another system's shared types and the HAL's public header:

```c
// src/systems/sampling/sampling_system.c
#include <systems/sampling/sampling_types.h>
#include <ws/hal/stm32f4/i2c.h>              // public HAL header — owns clocks and pins
```

Bad — a system reaches past the HAL or across behavior:

```c
#include <ws/hal/stm32f4/i2c_impl.h>         // private — lives in src/details/, not on the path
#include <systems/storage/storage_system.h>  // behavior surface — forbidden
I2C1->CR1 |= I2C_CR1_PE;                     // register access outside the HAL — forbidden
```

### 5.3 Internal headers

For every library (base lib or system lib), internal headers live in `src/details/` and are never included from outside the library's own `src/` directory. Public headers live where §5.1 places them, and those are the only headers consumers may include. The build enforces this via include-path scoping per target.

### 5.4 Why two roots instead of three

Two authored roots encode the only boundary that must be physically enforced (user code may include only `user/`), base libs are consumed identically to third-party libs (a header path and a CMake target from `$WS_ROOT/ws-libs/`, nothing more), and the aggregated `ws/` namespace is formed by each linked lib's `include/ws/<name>/` directory without changing a single include statement.

## 6. Error Values in Embedded C

Realizes base §4 (errors are values) and embedded_system_spec.md §3, §11 (including the three fixed severity classes). C has no sum types and no exceptions; the realization is a small typed struct returned **by value**, with the function's result — when there is one — in an out-parameter:

```c
// include/ws/error/error.h — the ws-error-embedded-c base library (first lib in the bootstrap, base §8)
typedef enum {
    WS_SEVERITY_RECOVERABLE = 0,  /* retry or fall back */
    WS_SEVERITY_DEGRADED    = 1,  /* continue with reduced capability */
    WS_SEVERITY_FATAL       = 2,  /* system cannot continue */
} ws_severity_t;

#define WS_ERROR_TYPE(code_enum, name)        \
    typedef struct {                          \
        code_enum     code;                   \
        ws_severity_t severity;               \
        const char   *message; /* optional: static string literal or NULL */ \
        const char   *source;  /* optional: static string literal or NULL */ \
    } name

#define WS_OK(err)     ((err).code == 0)
#define WS_FAILED(err) ((err).code != 0)
#define WS_ERR_OK(err_type) \
    ((err_type){ .code = 0, .severity = WS_SEVERITY_RECOVERABLE, .message = NULL, .source = NULL })
#define WS_ERR(err_type, code_val, sev, msg, src) \
    ((err_type){ .code = (code_val), .severity = (sev), .message = (msg), .source = (src) })

// per-module code enum + error value, one place, one header (rules below)
typedef enum {
    WS_SENSOR_OK = 0,
    WS_SENSOR_TIMEOUT,
    WS_SENSOR_NO_DEVICE,
    WS_SENSOR_BAD_CONFIG,
} ws_sensor_err_t;
WS_ERROR_TYPE(ws_sensor_err_t, ws_sensor_error_t);

// fallible operation: error returned by value, result via out-param
ws_sensor_error_t ws_sensor_read(ws_sensor_t *s, ws_sample_t *out);
```

Rules:

- **Every base library and every system uses `WS_ERROR_TYPE` from `<ws/error/error.h>` — never a bare enum typedef.** Defining `typedef ws_foo_err_t ws_foo_error_t;` breaks `WS_OK(err)`/`WS_FAILED(err)` and drops `severity`, `message`, and `source`; it is a defect. (`ws-error-embedded-c` is header-minimal and zero-dependency so `ws-bus-embedded-c`, `ws-hal-*`, and all systems can compose it from day one.)
- **`WS_<NAME>_OK = 0` is the first member of every code enum**, so success is testable generically via `WS_OK(err)` / `WS_FAILED(err)` (for success values, `severity` is ignored — conventionally `WS_SEVERITY_RECOVERABLE`, `message = NULL`, `source = NULL`). A fallible function never returns `bool` and never writes an error to `errno`.
- **The result is an out-parameter.** One value + one error ⇒ `error f(T *out)`. Two values + one error ⇒ two out-params. Infallible functions return their value directly and have no error machinery.
- **`message` and `source` point at static storage** — string literals in flash, never heap, never a stack buffer. `NULL` means absent. This is what makes the base's traceability rule (code + severity + optional message + source) affordable on a microcontroller.
- **Code enums and error values live in one header** — the owning system's `<name>_types.h`, or the owning base lib's public header (`<ws/bus/bus.h>`, `<ws/hal/<family>/<periph>.h>`). Consumers alias, never redefine (base §6's placement rule).
- **The full catalog** — every code, its meaning, its typical recovery — lives in `project_understanding.md`; adding a code updates both places in the same change (embedded_system_spec.md §11).

> **Good** — the error pinpoints the failure; the caller decides:
> ```c
> ws_sensor_error_t err = ws_sensor_read(&s, &sample);
> if (WS_FAILED(err)) {
>     ws_log_error(err.code, err.severity, err.message, err.source);  // all static
>     const ws_msg_header_t hdr = { .type = "sample.failed", .source = "sampling", .correlation_id = id };
>     const ws_sample_failed_t payload = { .error = err };
>     (void)ws_bus_publish(&bus, &hdr, &payload);
>     return err;
> }
> ```
>
> **Bad** — bare codes and hidden failure state:
> ```c
> int read_sensor(Sensor *s, Sample *out);   // -1 on failure… which failure?
> errno = EBUSY;                             // hidden global error channel
> assert(ws_sensor_read(&s, &sample));       // the caller doesn't decide; production strips this
> ```

## 7. System Contract in Embedded C

Realizes base §6 and embedded_system_spec.md §6. Every system implements the same contract at `include/system/isystem.h`, as a vtable struct over a `void *self` — the C form of an interface:

```c
// include/system/isystem.h
#ifndef WS_ISYSTEM_H
#define WS_ISYSTEM_H

#include <ws/error/error.h>

typedef enum {
    WS_SYSTEM_OK = 0,
    WS_SYSTEM_INIT_FAILED,
    WS_SYSTEM_START_FAILED,
    WS_SYSTEM_STOP_FAILED,
    WS_SYSTEM_INVALID_STATE,
} ws_system_err_t;
WS_ERROR_TYPE(ws_system_err_t, ws_system_error_t);

typedef enum { WS_HEALTH_HEALTHY, WS_HEALTH_DEGRADED, WS_HEALTH_STOPPED, WS_HEALTH_FAILED } ws_health_t;

typedef struct {
    ws_health_t  state;
    const char  *detail;   /* optional static string, e.g. "BME280 absent on I2C1" */
} ws_health_status_t;

typedef struct ws_isystem ws_isystem_t;
struct ws_isystem {
    /* Lifecycle — called before the loop/scheduler starts and after it drains
       (base §4's only direct-call exception). config_path is the system's own
       Tier-1 config; user_overrides is that system's opaque Tier-2 section
       (embedded_system_spec.md §8), or NULL. */
    ws_system_error_t (*initialize)(void *self, const char *config_path, const char *user_overrides);
    ws_system_error_t (*start)(void *self);
    ws_system_error_t (*stop)(void *self);

    /* Identity */
    const char *(*name)(const void *self);
    const char *(*version)(const void *self);

    /* Health */
    ws_health_status_t (*health)(const void *self);
};

#endif /* WS_ISYSTEM_H */
```

**System internal structure** (realizes embedded_system_spec.md §6):

```
Sampling System
├── Public surface
│   ├── Types (shared)   → include/system/systems/sampling/sampling_types.h
│   └── Behavior         → include/system/systems/sampling/sampling_system.h
│                          (the ws_isystem_t instance + the system's typed API)
├── Internal headers     → src/details/systems/sampling/
├── Implementation       → src/systems/sampling/sampling_system.c
└── Config schema        → config/firmware/sampling_cfg.h  (its Tier-1 config, §8)
```

**Static instances, not factories** (embedded_system_spec.md §3, §7): a system is a struct with its state, and exactly one `static` instance of it exists in the hidden app implementation; its behavior header exposes `extern const ws_isystem_t ws_sampling_system_ops;` plus its typed constructor-style init. No `malloc`, no registry of dynamic instances.

**System communication**: the behavior surface is where the system subscribes and publishes on the `ws_bus_t` handle it receives at init (`ws_bus_subscribe`, `ws_bus_publish` — the bus base lib's API); it never calls another system (base §4).

## 8. App Layer in Embedded C

Realizes base §6 and embedded_system_spec.md §7. The app layer has four artifacts.

### 8.1 include/user/user_api.h — the public contract

The only authored header that user firmware may include. It declares the app's minimal high-level interface and includes the generated `user_types.h` (§8.5).

```c
// include/user/user_api.h
#ifndef WS_USER_API_H
#define WS_USER_API_H

#include <stdbool.h>
#include <stdint.h>

#include <ws/error/error.h>   // ws-error is on the user target's path (§8.6)
#include <user_types.h>       // all system types, assembled at build time (§8.5)

typedef enum {
    WS_APP_OK = 0,
    WS_APP_CONFIG_NOT_FOUND,
    WS_APP_CONFIG_INVALID,
    WS_APP_SYSTEM_INIT_FAILED,
    WS_APP_ALREADY_RUNNING,
    WS_APP_NOT_RUNNING,
} ws_app_err_t;
WS_ERROR_TYPE(ws_app_err_t, ws_app_error_t);

typedef struct {
    bool    running;
    uint8_t healthy_systems;
    uint8_t degraded_systems;
    const char *degraded_detail;   /* first degraded system's detail, or NULL */
} ws_app_status_t;

/* One-shot lifecycle */
ws_app_error_t ws_app_start(const char *config_path);
ws_app_error_t ws_app_stop(void);
ws_app_status_t ws_app_status(void);

/* The superloop turn (loop shape) — or nothing when the project's entry
   point starts the RTOS scheduler instead (embedded_system_spec.md §7) */
void ws_app_step(void);

/* Fault policy entry (embedded_system_spec.md §11): record, safe state, reset */
void ws_app_panic(const char *reason);

#endif /* WS_USER_API_H */
```

### 8.2 src/app/app_api.c — the implementation (hidden from user)

Implements the public contract. Compiled into the image but invisible to user code; it does the wiring once at boot, then orchestrates only through the bus:

- boot: clock/board setup via `ws_board_error_t ws_board_init(void)` (declared in `include/system/board.h`, implemented in `boards/<board>/board_init.c` as its own CMake target `ws_board` with `PRIVATE` HAL include paths so `app_api.c` stays physically HAL-free per §5.2) → create the bus → initialize systems in declared order with their config paths and override sections (an essential rejection aborts boot) → start systems → send initial commands. Then: bus only.
- shutdown: drain, `stop()` each system in reverse initialization order (base §4's lifecycle exception; there is no Stop command), then reset or sleep.
- `ws_app_status()`: aggregates health events into the generic summary — never reaches into systems.
- `ws_app_step()`: one superloop turn — dispatch queued messages in planned order, then idle.

The systems it wires are the statically allocated instances (§7); the file is the only place that knows them all.

### 8.3 app/main.c — the user-written entry point

Lives at the top-level `app/` directory (not under `src/`). The user owns it; it includes only `user_api.h`:

```c
// app/main.c — the user's file
#include <user_api.h>

int main(void) {
    ws_app_error_t err = ws_app_start("config/firmware/app_cfg.h");
    if (WS_FAILED(err)) { ws_app_panic(err.message ? err.message : "start failed"); }

    for (;;) { ws_app_step(); }     // superloop shape; an RTOS project starts the scheduler instead
}
```

That is the entire user-facing application. Adding a system never changes this file.

### 8.4 Why this split

| Artifact | Owned by | Includes | Purpose |
|---|---|---|---|
| include/user/user_api.h | The architecture (the contract) | freestanding std + `<ws/error/error.h>` + generated `user_types.h` | The user-facing API. Stable across refactors. |
| generated `user_types.h` | The build (from systems' `*_types.h`) | freestanding std + `<ws/error/error.h>` + `<ws/time/time.h>` only (enforced) | Re-exports system types without exposing `include/system/`. |
| src/app/app_api.c | The architecture team (internal) | user_api.h + board.h + system behavior headers + non-HAL base lib headers | Implements the API; refactors freely. |
| app/main.c | The user | only user_api.h | The user's entry point. |

Good — adding a system is contained: add its `*_types.h` to the generation list (§8.5), add its wiring to `app_api.c`, done. Bad — adding a system means editing `main.c`.

### 8.5 Generating user_types.h

Realizes base §6 (generated artifacts are build-owned). A CMake list names the type headers; a custom command concatenates them into `<build>/generated/include/user/user_types.h` — the only generated directory added to the app target alongside `include/user/`:

```cmake
# cmake/generate_user_types.cmake — single source of truth: one line per system
set(WS_USER_TYPE_HEADERS
    ${CMAKE_SOURCE_DIR}/include/system/systems/sampling/sampling_types.h
    ${CMAKE_SOURCE_DIR}/include/system/systems/storage/storage_types.h
)
set(WS_USER_TYPES_OUT ${CMAKE_BINARY_DIR}/generated/include/user/user_types.h)

add_custom_command(
    OUTPUT ${WS_USER_TYPES_OUT}
    COMMAND ${CMAKE_COMMAND}
        -DOUT=${WS_USER_TYPES_OUT}
        -DHEADERS=${WS_USER_TYPE_HEADERS}   # semicolon-separated; the script splits on ';'
        -P ${CMAKE_SOURCE_DIR}/cmake/assemble_user_types.cmake
    DEPENDS ${WS_USER_TYPE_HEADERS}
    COMMENT "Generating user_types.h"
    VERBATIM
)
add_custom_target(user_types DEPENDS ${WS_USER_TYPES_OUT})
add_dependencies(app user_types)
```

The assembly script emits a banner ("generated — do not edit") and preserves each header's **named `#ifndef` guard** exactly (§2) — the generated copy must coexist with the original in one translation unit; the step fails loudly on a listed header that lacks one. Rules for type headers (the step fails loudly when violated): self-contained (freestanding stdlib + `<ws/error/error.h>` + `<ws/time/time.h>` and nothing else), types and `#define`/`static inline` helpers only — no objects, no external-linkage functions; if the owning system's payloads cross a link (§9) they must be wire-ready.

### 8.6 Enforcement

Realizes base §6 (enforced by construction) and embedded_system_spec.md §2. The `app` target's include path contains exactly four roots: `include/user/`, `<build>/generated/include/user/`, `ws-error-embedded-c`'s include, and (when used in shared types) `ws-time`'s include. It does not contain `include/system/`, any other system root, or any HAL root. Any attempt to `#include <systems/...>` or `<ws/hal/...>` from `app/main.c` fails at compile time with "header not found". Similarly, `boards/<board>/board_init.c` compiles in its own static library target (`ws_board`) whose HAL include paths are `PRIVATE`, so `src/app/app_api.c` links `ws_board` and includes `<board.h>` while remaining physically unable to include `<ws/hal/...>`.

**Fallback (no codegen)** — acceptable for small projects (§14, D11): `user_api.h` includes the type headers directly and `include/system/` is exposed to the app target — with the explicit understanding that the guarantee becomes convention, not compile error. The generated approach is the default.

## 9. Wire Types & Message Payloads in C

Realizes base §5 (serialization by stage) and embedded_system_spec.md §5. Payload structs are the shared types of §8.5; whether they must be wire-ready follows from the owning system's execution stage, declared at planning time:

- **Stages 1–2 (in-image):** plain structs; fixed-width fields anyway; pointers allowed only to static storage.
- **Stages 3–4 (cross-core/cross-link):** value fields only — fixed-width integers, fixed-size arrays, explicit lengths. No pointers, no bitfields on wire-facing structs, no implicit padding assumptions.

Wire rules:

- **Explicit encode/decode, never struct punning.** A payload crosses a link through `ws_<name>_encode()` / `ws_<name>_decode()` functions over byte buffers — never `memcpy` of a struct with padding onto a wire. Endianness and field order are fixed by the encode functions (little-endian default). Codec function prototypes live in the owning system's behavior header (`<name>_system.h`) or a dedicated codec header — never inside `*_types.h` (which stays free of external-linkage functions per §8.5).
- **Message headers** carry the universal fields: `type`, `source`, `timestamp` (`ws_time_t` = `uint64_t` microseconds since boot, defined in `<ws/time/time.h>`), `correlation_id` (`uint32_t`), and the `expects_response` flag. Any injected timebase callback across base libraries (e.g. `ws-bus-embedded-c`'s `now_us`) uses the same `ws_time_t (*now_us)(void)` (`uint64_t`) signature so time sources compose directly without 32-bit wrap. `type` follows the static-storage rule — a `const char *` naming a message type in static storage; projects with cycle budgets may intern types to numeric ids in a generated registry, recorded in the understanding.

```c
// include/system/systems/sampling/sampling_types.h — wire-ready payload (types only, §8.5)
#ifndef WS_SAMPLING_TYPES_H
#define WS_SAMPLING_TYPES_H

#include <stdint.h>
#include <ws/error/error.h>
#include <ws/time/time.h>

typedef enum {
    WS_CODEC_OK = 0,
    WS_CODEC_BUFFER_TOO_SMALL,
    WS_CODEC_MALFORMED,
} ws_codec_err_t;
WS_ERROR_TYPE(ws_codec_err_t, ws_codec_error_t);

typedef struct {
    uint32_t  sensor_id;
    int32_t   milli_c;         /* 21.5 °C → 21500 */
    ws_time_t captured_at;
    uint32_t  correlation_id;
} ws_sample_t;

#endif /* WS_SAMPLING_TYPES_H */

// include/system/systems/sampling/sampling_system.h — codec functions (behavior/codec surface)
ws_codec_error_t ws_sample_encode(const ws_sample_t *s, uint8_t *buf, size_t cap, size_t *out_len);
ws_codec_error_t ws_sample_decode(const uint8_t *buf, size_t len, ws_sample_t *out);
```

> **Good** — explicit, fixed-width, portable. **Bad** — `send(fd, &sample, sizeof sample, 0)` — padding, endianness, and bitfields just became the protocol.

## 10. Dependency Manifest — deps.json & CMake

Realizes base §8 (manifest discipline) and embedded_system_spec.md §14. `deps.json` is the root-level build manifest; CMake reads it at configure time; agents read it before adding any dependency. Build-time only — no runtime counterpart.

### 10.1 The manifest shape & validation (self-contained)

Realizes `base_tech_spec.md` §3 and §8. `deps.json` is strict JSON (no comments), validated at configure time against `schemas/deps.schema.json`; any invalid or unknown field fails fast naming the offending field path.

```json
{
  "third_party": {
    "dir": "$WS_ROOT/ws-libs",
    "search_paths": [],
    "external_libs": {
      "ws-error-embedded-c":       { "type": "git", "url": "https://github.com/ws-base-libs/ws-error-embedded-c",       "ref": "v0.1.0" },
      "ws-bus-embedded-c":         { "type": "git", "url": "https://github.com/ws-base-libs/ws-bus-embedded-c",         "ref": "v0.1.0" },
      "ws-hal-stm32f4-embedded-c": { "type": "git", "url": "https://github.com/ws-base-libs/ws-hal-stm32f4-embedded-c", "ref": "v0.1.0" },
      "CMSIS_6":                   { "type": "git", "url": "https://github.com/ARM-software/CMSIS_6",                   "ref": "v6.4.0" },
      "cmsis_device_f4":           { "type": "git", "url": "https://github.com/STMicroelectronics/cmsis_device_f4",     "ref": "v2.6.10" }
    },
    "downloaded_libs": {
      "FreeRTOS-Kernel": { "type": "fetchcontent", "url": "https://github.com/FreeRTOS/FreeRTOS-Kernel", "tag": "V11.1.0" },
      "lvgl":            { "type": "fetchcontent", "url": "https://github.com/lvgl/lvgl",                "tag": "v9.2.2" }
    },
    "system_packages": {}
  }
}
```

| Field | Values / type | Meaning |
|---|---|---|
| `third_party` (top-level key) | object | Historical manifest root key; does **not** imply an in-tree `third_party/` directory |
| `third_party.dir` | path / `$WS_ROOT/ws-libs` | Logical cache location where synced deps live (resolved against `$WS_ROOT` when set; never copied into the project source tree) |
| `search_paths` | path[] | Appended verbatim to `CMAKE_PREFIX_PATH` so system-installed packages can be found (the sole place build-host absolute paths are permitted, §12) |
| `external_libs` / `downloaded_libs` | map of entry | `type` ∈ `git \| fetchcontent`; requires `url` and **exactly one** of `ref` or `tag` (pinned tag, commit SHA, or recorded extension branch). Git submodules are disallowed because they check dependencies out inside the project source tree, contradicting `base_tech_spec.md` §3 |
| `system_packages` | map of entry | `package` (for `find_package`), optional `version` and `components`, optional `fallback` (`type`: `git\|fetchcontent`, `url`, and one of `ref`/`tag`) |

**Silicon support material** (CMSIS core + device headers and startup files) and **all middleware** (FreeRTOS-Kernel, LVGL, FatFS, Unity) are manifest entries like any other dependency — never ad-hoc source drops into the repository.

**Workshop & pin rules (base §8):** `deps.json` lists only consumed, promoted dependencies — a lib under development in `libs/base/` never appears here (no `type: local`, no workshop include override). Pins change only via dedicated manifest commits; branch refs are allowed only for recorded extension branches awaiting upstream PR.

### 10.2 How CMake and `$WS_ROOT` consume it

Realizes base §3 (link from `$WS_ROOT`, never copy into the project source tree). `sync` (`$WS_ROOT/ws-tools/`) materialises every pinned `git` / `fetchcontent` entry from `deps.json` into `$WS_ROOT/ws-libs/<name>/`. At configure time, `cmake/Dependencies.cmake`:

1. Validates `deps.json` against `schemas/deps.schema.json` (fails fast naming the offending field).
2. Appends each `search_paths` entry verbatim to `CMAKE_PREFIX_PATH`.
3. Resolves each entry without copying into the project source tree:
   - `git` / `fetchcontent` → when `$WS_ROOT` is set (normal local/container path): if `$WS_ROOT/ws-libs/<name>` exists, **links** it directly (via `FETCHCONTENT_SOURCE_DIR_<UPPER>` or `add_subdirectory` with binary dir under `${CMAKE_BINARY_DIR}/_deps/<name>`) and verifies its checked-out commit matches the manifest pin; if `$WS_ROOT/ws-libs/<name>` is missing (not yet synced), configure **fails loudly** instructing the user to run `sync`. When `$WS_ROOT` is unset (e.g. a clean CI runner), fetches into `${CMAKE_BINARY_DIR}/_deps/<name>` (disposable build dir — never the project source tree).
   - `system_packages` → runs `find_package`; on failure, resolves its pinned `fallback` via the same `$WS_ROOT`/build-dir rule.
4. Exposes each dependency's `include/` directory and CMake target to consuming targets per §5.2.

### 10.3 How agents use it

Read `deps.json` first. If the lib is listed, use the existing entry and its target name. If not, consult `project_understanding.md`'s third-party library catalog; if listed there, add the entry. If still not listed, follow base §8's decision tree. The failure mode is always the same and always visible:

> **Bad** — `FetchContent_Declare(freertos ...)` added directly in a CMakeLists while `deps.json` already pins FreeRTOS-Kernel: two copies, two versions, one flash budget.

## 11. Base Libraries & HAL Libraries in C

Realizes base §8 (workshop → publish → consume) and embedded_system_spec.md §14. Each base library has the three-stage lifecycle — **creation in the workshop → promotion at first use → consumption as a third-party lib** — and the permanent convention below.

**Creation — the workshop.** A new base lib is developed under `libs/base/ws-<name>-embedded-c/`:

```text
libs/base/ws-<name>-embedded-c/         ← workshop copy — never consumed by the project
├── include/ws/<name>/                  ← public headers — THIS PATH IS PERMANENT
│   └── <name>.h
├── src/                                ← implementation
├── src/details/                        ← internal headers
├── tests/                              ← standalone (host build), zero project deps
├── examples/                           ← minimal runnable example(s) — promotion gate
├── CMakeLists.txt                      ← builds target ws-<name>-embedded-c standalone
└── README.md                           ← purpose, quick start, API reference, config reference,
                                           examples/, quirks — docs are a promotion gate (§11.1)
```

`libs/base/` is a workshop, not an include path: the project's build never consumes it, and it never appears in `deps.json` (base §8). A standalone workshop lib's `CMakeLists.txt` never reaches out into a parent project's directory tree (`../../../...`); external headers such as CMSIS are supplied via CMake variables or `$WS_ROOT/ws-libs/`.

**Promotion — at first use.** Push to `ws-base-libs` as `ws-base-libs/ws-<name>-embedded-c`, tag, add the `deps.json` entry, run `sync` to materialise into `$WS_ROOT/ws-libs/`, remove the workshop copy. **Modification** — stage a clone in the workshop, branch, test standalone, then upstream (PR, preferred) or branch-ref via `deps.json` with intent to upstream (base §8).

### 11.1 HAL libraries — `ws-hal-<family>-embedded-c`

Realizes embedded_system_spec.md §14. A HAL lib is a base lib with one extra dimension — the device family — and a multi-header public surface:

```text
libs/base/ws-hal-stm32f4-embedded-c/    ← workshop copy
├── include/ws/hal/stm32f4/             ← PUBLIC — THIS PATH IS PERMANENT
│   ├── rcc.h                           ← clocks (dependency of most peripherals)
│   ├── gpio.h                          ← pins (dependency of most peripherals)
│   ├── i2c.h                           ← includes rcc.h + gpio.h itself
│   ├── uart.h
│   ├── adc.h
│   ├── timer.h
│   └── flash.h
├── src/                                ← register-level implementation (CMSIS behind it)
├── src/details/
├── fake/                               ← host-side fake of the same headers (host-test build §3 D7; the fake seam of embedded_system_spec.md §16)
├── tests/                              ← standalone: on-target smoke + host fake tests
├── examples/                           ← one minimal example per peripheral — promotion gate
├── CMakeLists.txt                      ← target ws-hal-stm32f4-embedded-c
└── README.md                           ← quick start, full config reference, per-header API,
                                           examples/ (one per peripheral), quirks/errata
```

The mechanics that make it simple to use (embedded_system_spec.md §14):

- **Per-peripheral headers** — a project includes only what its board uses: `#include <ws/hal/stm32f4/i2c.h>`.
- **Dependency includes are the header's business** — `i2c.h` includes `rcc.h` and `gpio.h` (and enables clocks through `rcc.h` and pins through `gpio.h` — never duplicating `RCC->*ENR` pokes across peripheral files) because using I2C requires them. The user never sets up prerequisites.
- **Config → init → interface** — the user configures the peripheral (a config file or macro definition list, `embedded_system_spec.md` §8), calls `ws_<periph>_init(&handle, &k_cfg)`, and calls the interface (`ws_i2c_read`, `ws_uart_send`, `ws_gpio_write`, `ws_<periph>_enable/disable`). Multi-instance peripherals (UART, SPI, I2C, Timer) always take an explicit instance handle (`ws_<periph>_t *`) rather than hardcoding a single hardware instance. Target frequencies and pin assignments are config inputs; clock trees, PLL/wait-state setup, dividers, and pin mux registers are derived inside the lib.
- **Bounded waits & typed errors** — every hardware status poll carries an explicit timeout (never an unbounded `while (!ready) {}`) and returns a `WS_ERROR_TYPE` value (§6) on failure or timeout.
- **The `fake/` mirror** implements the same headers on the host — simulated peripherals, steerable time — which is what makes systems unit-testable without hardware (embedded_system_spec.md §16). Test-only fake seams are kept out of target builds (either in dedicated fake headers or behind an explicit host-fake guard).

A lib-creating task must get exactly two facts right, because consumers rely on them: the public header path and prefix match the layout above, and the CMake target is `ws-<name>-embedded-c` / `ws-hal-<family>-embedded-c`, linkable when resolved via `deps.json` from `$WS_ROOT/ws-libs/`. These facts are inlined into every creating task's brief.

> **Good** — consume the promoted copy via `deps.json` (`$WS_ROOT/ws-libs/`). **Bad** — reach into the workshop mid-development:
> ```c
> #include <ws/hal/stm32f4/gpio.h>                                              // Good: linked via deps.json
> #include "../../../libs/base/ws-hal-stm32f4-embedded-c/include/ws/hal/stm32f4/gpio.h"  // Bad: no pin, no gate
> ```

## 12. Project Layout in Embedded C

Realizes base §3 and embedded_system_spec.md §15. The concrete entries this language layer adds to the neutral layout are `include/`, `boards/`, `cmake/`, `app/`, and `CMakeLists.txt`:

```
<project-root>/
├── docs/
│   ├── base_tech_spec.md            # 1a (component datasheets live in $WS_ROOT/ws-docs/, tracked by reference)
│   ├── embedded_c_tech_spec.md      # 1b — this document
│   ├── embedded_system_spec.md      # 1c
│   ├── hardware_tech_spec.md        # 1c — when custom hardware is present
│   ├── project_understanding.md
│   ├── project_plan.md
│   ├── testing_spec.md
│   ├── git_workflow.md
│   ├── agent_workflow.md            # when agents are used
│   └── worklog.md
├── hardware/                        # hardware design artifacts + hardware/wiring/pin_map.md (embedded_system_spec §4)
├── app/                             # user-written entry point (§8.3)
├── include/
│   ├── user/
│   └── system/
├── src/
│   ├── app/                         # hidden app implementation (§8.2)
│   ├── systems/
│   └── details/                     # internal headers (§5.3)
├── config/
│   └── firmware/                    # Tier-1 config: macro lists / const-struct config files (§8)
├── boards/                          # per-board: linker script, memory map, board_init.c, flash config
│   └── <board>/
├── cmake/                           # toolchain files (§3), Dependencies.cmake (§10), generate_user_types.cmake (§8.5)
├── schemas/
│   └── deps.schema.json             # strict JSON schema for deps.json (§10.1)
├── scripts/                         # canonical task scripts (§3 D5)
├── libs/                            # the workshop (§11) — never consumed by the project build
├── tests/                           # host tests (fake HAL) + on-target tests
├── tmp/
│   ├── handoff/                     # execution-time handoff files (base §9)
│   └── scratchpad/                  # planning scratchpads (base §2)
├── deps.json                        # links deps from $WS_ROOT/ws-libs/ (§10) — never copied into repo tree
├── CMakeLists.txt
├── CMakePresets.json
└── README.md
```

**Absolute paths are forbidden in the spec, in the plan, and in any brief** (base §3) — every path is project-root-relative (or `$WS_ROOT`-relative); the sole exception is `search_paths` in `deps.json`, which name build-host locations. `tmp/` and `build/` are gitignored (disposable local artifacts, never committed). Dependencies are never copied into the repository tree (`$WS_ROOT/ws-libs/` holds synced checkouts; CI fallbacks live inside `build/_deps/`). Scratchpad/handoff lifetimes follow base §2 and §9, and workspace mechanics follow `embedded_system_spec.md` §15; this spec fixes only the entries named above.

## 13. Worked Example — Stage 2.1 ws-hal-stm32f4-embedded-c (GPIO)

Brief structure is fixed by base §9; this example shows it filled in with Embedded C mechanics. Section numbers inside the example are `embedded_system_spec.md`'s and `base_tech_spec.md`'s.

**Stage brief 2.1 — ws-hal-stm32f4-embedded-c GPIO foundation**

| Field | Value |
|---|---|
| Stage ID | 2.1 |
| Goal | Create the GPIO foundation of the STM32F4 HAL base lib — the peripheral header every other peripheral will depend on. |
| Delivers | `libs/base/ws-hal-stm32f4-embedded-c/` (workshop copy during the stage: `include/ws/hal/stm32f4/gpio.h`, `src/gpio.c`, `fake/`, `tests/gpio_test.c`, `examples/`, `CMakeLists.txt` building target `ws-hal-stm32f4-embedded-c` standalone), then on promotion: org repo `ws-hal-stm32f4-embedded-c` tagged `v0.1.0`, a `deps.json` entry, synced into `$WS_ROOT/ws-libs/ws-hal-stm32f4-embedded-c/`, workshop copy removed. |
| Depends on | Stage 1.4 (scaffold closed: repo, CMake + toolchain file, `deps.json`, directory skeleton). |
| Stage context | Prefix `ws_`; public header `<ws/hal/stm32f4/gpio.h>`; target `ws-hal-stm32f4-embedded-c`; guards `WS_WS_HAL_STM32F4_GPIO_H`. GPIO is the first peripheral: it owns pin configuration (mode, pull, speed, alternate function) derived from config tables — users state pins and modes, never registers. Clock enable for GPIO ports is this lib's own `rcc.h` dependency (Task 2.1.2); until `rcc.h` exists, `gpio.c` may contain one clearly-marked internal clock-enable helper that Task 2.1.2 replaces — never register access outside `src/`. Errors are `WS_ERROR_TYPE` values (`ws_gpio_error_t`, static strings, severity). All paths project-root-relative. `libs/base/` is a workshop: standalone build and tests only; Task 2.1.5 promotes the lib at stage close, after which it is consumed via `deps.json` (linked from `$WS_ROOT/ws-libs/`) identically to any third-party lib. |
| Stage gate | 1. Standalone build with the pinned toolchain, `-Wall -Wextra -Werror`, size report clean. 2. `tests/gpio_test.c` passes on the host against `fake/` (init from config, write/read, invalid-pin rejection). 3. On-target smoke (where a board is attached) toggles a pin observed on a scope/logic analyzer. 4. After promotion (2.1.5): a stub consumer test builds and passes against the synced `$WS_ROOT/ws-libs/` copy. 5. User test: user runs `scripts/test.sh` and the on-target smoke on hardware and confirms. |

**Task 2.1.1 — GPIO header + implementation + fake + tests** (extract, abridged)

| Field | Value |
|---|---|
| Task ID | 2.1.1 |
| Goal | Implement pin configuration and digital I/O for STM32F4 GPIO behind `<ws/hal/stm32f4/gpio.h>`. |
| Context | Task-specific slice (the stage brief carries the rest): types `ws_gpio_t` (port + pin handle), `ws_gpio_cfg_t` const config struct (`.mode`, `.pull`, `.speed`, `.af` — designated initializers), config tables named `k_<periph>_cfg`. Functions: `ws_gpio_error_t ws_gpio_init(ws_gpio_t *, const ws_gpio_cfg_t *)`, `ws_gpio_write`, `ws_gpio_read`, `ws_gpio_toggle`. Errors: `ws_gpio_err_t` with `WS_GPIO_OK = 0`, `WS_GPIO_BAD_PIN`, `WS_GPIO_BAD_CONFIG`; `WS_ERROR_TYPE` value `ws_gpio_error_t`; messages/sources are string literals. The `fake/` mirror implements the same header for host builds. |
| Inputs | Stage 1.4 closed (scaffold exists). |
| Outputs | `libs/base/ws-hal-stm32f4-embedded-c/include/ws/hal/stm32f4/gpio.h`, `libs/base/ws-hal-stm32f4-embedded-c/src/gpio.c`, `libs/base/ws-hal-stm32f4-embedded-c/fake/gpio_fake.c`, `libs/base/ws-hal-stm32f4-embedded-c/tests/gpio_test.c`, `libs/base/ws-hal-stm32f4-embedded-c/examples/gpio_blink.c`, `libs/base/ws-hal-stm32f4-embedded-c/CMakeLists.txt`, `libs/base/ws-hal-stm32f4-embedded-c/README.md`. |
| Files touched | The seven files above (create). |
| Steps | 1. Create the §11.1 HAL layout under `libs/base/ws-hal-stm32f4-embedded-c/`. 2. Define the public header with `ws_gpio_t`, `ws_gpio_cfg_t`, the four functions, and the error enum + `WS_ERROR_TYPE` value; named guard; doc comments on every public symbol. 3. Implement `src/gpio.c` against CMSIS register definitions (consumed as manifest material per §10.1) — registers are touched only here. 4. Implement `fake/gpio_fake.c` with the same API plus test seams (pin-state table, injected read values). 5. Write `tests/gpio_test.c` exercising init-from-config, write/read/toggle on the fake, and `WS_GPIO_BAD_PIN` rejection. 6. Write the README skeleton and `examples/gpio_blink.c`: quick start, config reference fields, one example, quirks section. |
| Tests | `gpio_test.c` passes on the host build; standalone target build passes with size report; no warning under the stage's warning policy. |
| Refs | embedded_system_spec.md §14; base §8; §5, §6, §11 of this spec. |
| Depends on | 1.4.2 (scaffold complete). |
| Handoff note | Task 2.1.2 adds `rcc.h` and replaces the marked internal clock-enable helper in `gpio.c`; it modifies `gpio.c`, so 2.1.2 serialises after this task — never in parallel. At execution time this task writes `tmp/handoff/2.1.1.md` with the actual API shape and the marked helper's location; 2.1.2's sub-agent reads it first. |

**Tasks 2.1.2–2.1.5** follow the same template. 2.1.2 (`rcc.h`, clock enable and derived dividers from config frequencies) serialises after 2.1.1. 2.1.3 (pin-map board config consumption — additive new file) may run parallel to nothing in-stage but creates rather than grows. 2.1.4 writes the on-target smoke asset; gate execution belongs to the main agent. 2.1.5 is promotion: push to `ws-base-libs`, tag `v0.1.0`, `deps.json` entry, `sync` into `$WS_ROOT/ws-libs/`, remove workshop copy, prove consumption with a stub consumer test under `tests/`.

The example shows the family's rules working together: conflict avoidance (2.1.2 modifies 2.1.1's file ⇒ serial), additive over growth (2.1.3 is a new file), stage brief as system prompt, libs uniform to consumers (after 2.1.5 the HAL is just another `deps.json` entry), and self-contained briefs (the task inlines every name it needs).

## 14. Planning-Time Question Catalog

The ask-the-user centerpiece for this language layer: used during the questioning rounds for `project_understanding.md` (doc 2) whenever the project contains C firmware, so those rounds stay short — accept the recommended default, or override with a reason. Stack acceptance comes first (base §2); unanswered items default to the recommendation and are flagged `assumed default` in `project_understanding.md`.

| ID | Question | Options (condensed) | Recommended default | Recorded in |
|---|---|---|---|---|
| D1 | C dialect | C17 / C17 + named C23 features | C17 everywhere; C23 features only when the pinned toolchain fully supports them and the choice is recorded | `project_understanding.md` — toolchain answers |
| D2 | Compiler pin | arm-none-eabi-gcc / clang; exact minimum version | One pinned compiler + minimum version per family, recorded and changed only deliberately | `project_understanding.md` — toolchain answers |
| D3 | Presets | `CMakePresets.json` with named host + target presets (per board where needed) / raw flags | Named presets for both host and target (`host-debug`/`host-release`, `target-debug`/`target-release`) as the sole configure/build vocabulary | `project_understanding.md` — toolchain answers |
| D4 | Build dirs | One dir per preset/board under `build/` / shared | `build/<preset>[-<board>]` | `project_understanding.md` — toolchain answers |
| D5 | Task scripts + workspace | `scripts/` wrappers run through the provider workspace container / raw commands | Wrappers for build/test/flash/debug/monitor/lint/format; briefs and CI invoke only the scripts | `project_understanding.md` — toolchain answers + workspace answers |
| D6 | Size & stack budgets | Budgets enforced at gate 1 / report only | Budgets where the product has them (flash = `text + data`, RAM = `data + bss`, stack per context); gate-1 enforced | `project_understanding.md` — toolchain answers |
| D7 | Host test build | Native build with fake HAL (default) / on-target only | Fake-HAL host build as the default test tier; on-target for real errata and timing | `project_understanding.md` — testing answers |
| D8 | Static analysis | clang-tidy / cppcheck / both / none | One pinned linter invoked via `scripts/lint.sh`, warnings are gate-1 facts | `project_understanding.md` — toolchain answers |
| D9 | libc policy | Freestanding only / freestanding + minimal libc (newlib-nano, picolibc) / larger | Freestanding + the smallest libc that covers the recorded needs (e.g. tiny printf for logging); `malloc` stays off | `project_understanding.md` — toolchain answers |
| D10 | Warning policy | `-Wall -Wextra -Werror` (+ optional `-Wconversion`) / relaxed | `-Wall -Wextra -Werror` everywhere, host and target | `project_understanding.md` — toolchain answers |
| D11 | `user_types.h` generation | Generated header (default) / fallback no-codegen | Generated header; fallback for small projects drops the compile-time include guarantee | `project_understanding.md` — toolchain answers |
| D12 | Code discipline profile | House rules only / recorded subset of a named standard (e.g. MISRA C subset) | House rules above; add a named subset only if the product's domain demands it | `project_understanding.md` — toolchain answers |
| D13 | README surface | Full canonical command set / minimal | Full canonical set (build, test, flash, monitor) used verbatim | `project_understanding.md` — toolchain answers |

## 15. Good vs Bad — Embedded C Reference

**Naming & Types (§4)**

| Good | Bad |
|---|---|
| `ws_sensor_error_t ws_sensor_read(ws_sensor_t *, ws_sample_t *)` | `int read(Sensor *, Sample *)` |
| `uint32_t milli_c` with a documented unit | `float temp` of unknown scale and rounding |
| `WS_SENSOR_TIMEOUT` in one code enum | magic integers returned as errors |
| designated initializers for config structs | positional initializers a field reorder silently breaks |

**Includes & Layers (§5)**

| Good | Bad |
|---|---|
| `#include <ws/hal/stm32f4/i2c.h>` — the public HAL header | `#include <ws/hal/stm32f4/i2c_impl.h>` from a system |
| a system includes another system's `*_types.h` only | a system includes another system's `*_system.h` |
| `app/main.c` includes `<user_api.h>` and nothing else | `main.c` includes system headers and wires systems itself |
| register access in `ws-hal-*` sources only | `GPIOA->MODER = ...` in application code |

**Errors (§6)**

| Good | Bad |
|---|---|
| `WS_ERROR_TYPE` struct returned by value (`code`, `severity`, `message`, `source`); result via out-param | `bool` return, bare enum typedef, or error in a global |
| `message`/`source` are string literals in flash | message built on the stack and returned |
| caller branches on `WS_FAILED(err)` and routes | caller asserts or ignores the error |
| catalog entry: code, meaning, typical recovery | `WS_ERR_GENERIC` used from twelve call sites |

**Build & Test (§3, §11)**

| Good | Bad |
|---|---|
| one toolchain file per family; host + target presets in `CMakePresets.json` | flags sprinkled across scripts, README, and CMakeLists |
| host tests against `fake/`; on-target for errata | every test needs a board |
| `deps.json` pins FreeRTOS, LVGL, FatFS, CMSIS, `ws-hal-*-embedded-c` and links from `$WS_ROOT/ws-libs/` | vendored source drops copied into the project tree with no pin |
| README shows the canonical scripts | README invents its own build one-liner |

---

## Amendments

| What broke | Why | Rule | Where |
|---|---|---|---|
| *(None recorded yet — failure-mode-first entries land here per base §14.)* | — | — | — |

## Change Log

| Change | Where |
|---|---|
| Initial version — Embedded C/CMake language layer: C17 freestanding discipline (§2), toolchain/presets/scripts/host-test build (§3), `ws_` prefix naming (§4), two-root include model (§5), heap-free error values via `WS_ERROR_TYPE` (§6), `ws_isystem_t` vtable contract (§7), four-artifact app layer with generated `user_types.h` (§8), wire-ready payloads with explicit codecs (§9), manifest/CMake consumption incl. CMSIS as dependency material (§10), base-lib and `ws-hal-*` layouts with per-peripheral headers and `fake/` seam (§11), project layout (§12), worked example (§13), planning question catalog D1–D13 (§14), Good vs Bad (§15) | all |
| Spec-audit cleanup: aligned base-lib naming (`ws-<name>-embedded-c`, `ws-hal-<family>-embedded-c`) and `$WS_ROOT/ws-libs/` linking (never copying into `third_party/` in repo tree) with base §3/§8 (§4, §5.1, §10, §11, §12, §13, §15); inlined self-contained `deps.json` schema removing dangling `system_architecture_spec.md §13.1` reference (§10.1); added `ws_severity_t` to `WS_ERROR_TYPE` and forbade bare-enum error typedefs across base libs (§6); resolved §5.2 vs §8.2 `app_api.c` HAL-include contradiction via `boards/<board>/board_init.c`; mandated host + target presets and Berkeley `text + data` flash calculation (§3, §14); aligned `ws_time_t` (`uint64_t`) callback contract (§9), multi-instance HAL handles and bounded polling timeouts (§11.1), and `hardware/wiring/pin_map.md` / `$WS_ROOT/ws-docs/` layout (§12); removed stray `cpp23_tech_spec.md` reference (§5.4) and added Amendments section per base §14 | §1, §3, §4, §5, §6, §8.2, §9, §10, §11, §12, §13, §14, §15, Amendments |
