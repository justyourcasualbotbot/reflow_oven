# embedded_c_tech_spec.md — Language Specification (Embedded C / CMake)

This document specifies how a firmware project built on this family of specs is realized in **Embedded C with CMake as its build system**: the C dialect and discipline, toolchain, target and testing mechanics, naming, include mechanics, error-value form, interface signatures, code generation, dependency-manifest mechanics, and concrete build and layout mechanics. It is a **language spec** of the layered set and is read **alongside** `base_tech_spec.md` and the architecture spec it pairs with — for firmware, `embedded_system_spec.md` — never instead of either. The base and the architecture spec state the rules; this spec states how Embedded C/CMake realizes them.

This document is **language-bound on purpose and domain-free**. It fixes Embedded C/CMake mechanics — the standard, the prefix model, the include roots, the CMake targets, the `deps.json` consumption path — and never a product or a domain: no system responsibility, no business type, no user-facing feature appears here. Every name a code block or tree contains (paths, symbol names, CMake targets) is normative for the mechanics it illustrates; the domain names a project fills in beside them come from `project_understanding.md`.

It applies to every project whose firmware is written in C. When a project contains no C firmware, this document is ignored in its entirety. (A product with a host-side C++ application carries `cpp23_tech_spec.md` for that side — one language spec per language, never bundled.) Sections §2–§6, §10–§12, §14, and the universal tables of §15 apply to every Embedded C/CMake project (with clauses specific to `embedded_system_spec.md` explicitly marked where they appear); sections §7–§9 and §13 apply only when the project includes `embedded_system_spec.md`.

Per-project answers flow in one direction: the universal mechanics are fixed here, and the toolchain decision points this spec defers (§14) are answered once at planning time and recorded in `project_understanding.md`, from which they become the project's canonical command set. Nothing downstream re-opens them.

One boundary sentence closes the set: the base and architecture specs state the rules; this spec states how Embedded C/CMake realizes them.

## 0. Document Map — How This Spec Joins the Set

Realizes `base_tech_spec.md` §1. The set assembles per project in three layers — **base** (always), one **language spec** per language the project is written in, then **the architecture spec** the project matches. This file is the language layer (1b) for Embedded C:

| # | Document | Path | Scope | Created |
|---|---|---|---|---|
| 1a | `base_tech_spec.md` | `docs/base_tech_spec.md` | Language-agnostic shared ideas — process, principles, contracts, planning | Once, reused; mandated in every set |
| 1b | `embedded_c_tech_spec.md` (this doc) | `docs/embedded_c_tech_spec.md` | Embedded C/CMake realization of the base — standards, toolchain, naming, include mechanics, build/test mechanics | Once, reused; in the set for every C firmware project |
| 1c | `embedded_system_spec.md` | `docs/embedded_system_spec.md` | Universal embedded architecture — components, systems, communication, RTOS policy, HAL strategy, workspaces | Once, reused |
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
| Toolchain | CMake + toolchain files, presets, task scripts, `ws-workspaces/<workspace>` container integration, size/stack reporting (§3, §14) |
| Build/test mechanics | CMake target/visibility conventions, CTest integration, mandatory test timeouts, unit-test framework, standalone workshop lib builds, `WS_HAL_USE_FAKE` host fake-HAL build (§3.1, §3.2, §11, §14) |
| Naming | Universal `ws_` / `ws-<name>-embedded-c` / `ws-hal-<family>-embedded-c` naming, plus conditional `embedded_system_spec.md` naming (§4) |
| Include mechanics | `$WS_ROOT/ws-libs/` target-isolated consumption, per-target `PRIVATE` `src/details/`, plus conditional `include/user/` + `include/system/` + `ws_board` split (§5) |
| Error-type form | `ws_*_error_t` structs, `WS_ERROR_TYPE`, out-param results (§6) |
| Interface signatures *(conditional)* | `ws_isystem_t`, `ws_app_*` (incl. `ws_app_run_scheduler`) — the exact C surfaces when paired with `embedded_system_spec.md` (§7, §8) |
| Code generation *(conditional)* | `user_types.h` assembly, named guards, build dependency wiring when paired with `embedded_system_spec.md` (§8) |
| Wire types *(conditional)* | Wire-ready C payloads, explicit codecs, Stage 1–2 `ws_msg_header_t` vs. Stage 3–4 wire-link framing (§9) |
| Manifest mechanics | `deps.json` schema, top-level `native_manifests` multi-language index coexistence, and `$WS_ROOT/ws-libs/` CMake consumption (§10) |
| Concrete layout | Universal Embedded C/CMake entries of the project tree, plus conditional `embedded_system_spec.md` entries (§12) |

This spec **never** decides: which systems exist, what their contracts are, which components are on the board, how messages flow, or which RTOS/graphics/filesystem the product uses — that is architecture, fixed by `embedded_system_spec.md` and per project in `project_understanding.md`; and never how work is organised — doc creation, planning, briefs, gates, git, agents are `base_tech_spec.md`'s rules, realized for firmware in `embedded_system_spec.md` §0–§1 and §16–§17.

> **Good** — this spec fixes the shape of the lifecycle call: `ws_system_error_t (*initialize)(void *self, const void *cfg, const uint8_t *user_overrides, size_t user_overrides_len)` (§7). **Bad** — this spec decides which systems implement it or what `initialize()` means for a sampling system: that is architecture and domain, and lives one layer up.

## 2. Language & Standards

Applies to every Embedded C project (and realizes `embedded_system_spec.md` §2–§3 and its deterministic-memory principle when paired with it). The project targets **C17** (ISO/IEC 9899:2018) in its freestanding discipline:

- **Freestanding subset on target.** The headers the firmware may rely on are the freestanding set plus a small hosted allowance: `<stdint.h>`, `<stddef.h>`, `<stdbool.h>`, `<stdalign.h>`, `<string.h>`, `<assert.h>`, `<stdatomic.h>`. Anything beyond that (a `printf`, a `malloc`, a filesystem) comes from a pinned minimal libc or a base lib — never from "the toolchain happens to have it" (D9 decides which).
- **C23 features are gated on the pinned toolchain** (§14, D1). Where the pinned compiler fully supports a C23 feature (`typeof`, `auto`, attributes), a project may adopt it deliberately and record it — never as an accident of whichever compiler a developer installed.
- **Fixed-width types everywhere.** `uint8_t`, `int32_t`, `uint32_t` ticks — never bare `int`, `long`, or `char` for anything that crosses a header, a queue, or a wire. `size_t` only for sizes of in-memory objects.
- **Designated initializers** for every config struct, `const` table, and policy value (including Tier-1 firmware configs when paired with `embedded_system_spec.md`, §8): `k_uart2_cfg = { .baud = 115200, .tx_pin = WS_PIN_A2 }` — readable, order-independent, warning-checked. Where a policy or strategy needs pluggable behavior rather than data alone (`embedded_system_spec.md` §10), realize it as a `const` function-pointer dispatch table (`k_<name>` struct of function pointers in flash) — never heap-allocated closures or dynamic registration.
- **`static` is the default linkage.** Every function and object that is not in a public header is `static`. Public symbols carry the `ws_` prefix (§4).
- **`const` is the default mutability.** Config tables, policy values, dispatch tables, message type names, and lookup tables live in flash as `const`. `volatile` appears only where hardware or an ISR genuinely requires it — never as a substitute for a critical section.
- **No variable-length arrays, no recursion, no dynamic allocation** (the last realizes `embedded_system_spec.md` §3 when paired with it; its C spelling is: no `malloc`/`free`/`realloc` anywhere in project code — enforced via link-time `--wrap=malloc`/`calloc`/`realloc`/`free` on targets we own end-to-end. Any init-time allocator or scoped per-target vendor-SDK heap exception, such as ESP-IDF Wi-Fi/lwIP/HTTP stacks that allocate internally per `embedded_system_spec.md` §13.1, is an explicit escalation recorded under D9 in `project_understanding.md` that keeps project systems allocation-free in steady-state loops and monitors minimum free heap at Gates 3–4).
- **`_Static_assert` on every structural assumption**: message sizes, queue slot fit, flash region bounds, config enum ranges.
- **Header guards are named `#ifndef`/`#define`/`#endif`** — never `#pragma once`. This makes generated concatenated headers (when paired with `embedded_system_spec.md`, §8.5) safe by construction.

> **Good** — one dialect, typed and static. **Bad** — bare types and hidden linkage:
> ```c
> ws_uart_error_t ws_uart2_send(const uint8_t *buf, size_t n);  // Good: ws_ prefix, fixed-width, error value
> static ws_uart_error_t s_uart2_flush(void);                  // Good: file-local helper keeps static + s_ prefix
> int send(char *b, int n);                                    // Bad: bare types, no prefix, no error value
> ```

## 3. Toolchain, Presets, Targets & Testing

Realizes `base_tech_spec.md` §3 & §13 (and `embedded_system_spec.md` §15 when paired with it: canonical command set and containerized workspace). This spec mandates **CMake with a toolchain file per device family** and deliberately does **not** mandate a specific compiler version, preset layout, probe tooling, unit-test framework, or script set — those are project decisions with project-scale consequences, answered at planning time (§14) and recorded in `project_understanding.md` as the project's **canonical command set**, used verbatim by humans, agents, CI, docs, and the workspace (`embedded_system_spec.md` §15):

- **Compiler & toolchain files (D2)** — one pinned compiler per family and one CMake toolchain file per family under `cmake/` (`cmake/toolchain-arm-none-eabi.cmake`, …), pinning the compiler triple and the CPU/ABI flags. No flag combination may live outside the toolchain file and the presets.
- **CMake presets (D3)** — `CMakePresets.json` with named presets for **both** host builds and target cross-builds: at minimum `host-debug` / `host-release` (with matching `testPresets` and `WS_HAL_USE_FAKE=ON`, §11.1) **and** `target-debug` / `target-release` (referencing `cmake/toolchain-<family>.cmake` with `WS_HAL_USE_FAKE=OFF`), per board where the project has several. Presets are the single vocabulary for configure/build/test flags — neither `README.md`, `scripts/build.sh`, nor CI ever falls back to raw `cmake -DCMAKE_TOOLCHAIN_FILE=...` flags.
- **Build directory layout (D4)** — one directory per preset (and board) under `build/`, so "clean a preset" is `rm -rf build/<preset>` and never deletes another preset's artifacts.
- **Task automation scripts & workspace container (D5)** — every recurring task wrapped under `scripts/`: `build.sh`, `test.sh` (host CTest suite), `flash.sh`, `debug.sh`, `monitor.sh`, `format.sh`, `lint.sh`. Briefs, user-test checklists, and CI invoke the scripts — never raw underlying commands. Scripts run inside the project's containerized workspace from the `ws-workspaces` GitHub organisation (e.g. `ws-workspaces/stm32`, `ws-workspaces/esp32`, cloned into `$WS_ROOT/ws-workspaces/<workspace>/`, per `base_tech_spec.md` §3 & §8). Scan both `$WS_ROOT/ws-workspaces/` and `gh repo list ws-workspaces` during planning before authoring any new workspace container.
- **Size and stack reporting (D6)** — every target build emits flash/RAM usage (Berkeley `text + data` = flash; `data + bss` = RAM) and, where enabled, per-object stack usage into the build directory and prints a summary. Where the project sets budgets (`embedded_system_spec.md` §16, `base_tech_spec.md` §13), the build fails on breach — that is gate 1's embedded spelling of "build passes".
- **Host test build (D7)** — a second CMake build compiles the systems and base libs **natively** against the fake HAL (`WS_HAL_USE_FAKE=ON`, §11.1; `embedded_system_spec.md` §16) and runs the unit tests on the host via CTest (§3.2); optional sanitizers (`asan`, `ubsan`) belong to this build only. The target build and the host build share sources and differ only in toolchain file and HAL implementation.
- **Static analysis (D8)** — `clang-tidy` and/or `cppcheck` pinned in the workspace image and invoked via `scripts/lint.sh`; warnings are gate-1 facts.
- **Warning policy (D10)** — `-Wall -Wextra -Werror` (plus `-Wconversion` where the project opts in) attached **`PRIVATE` to all project targets**, host and target builds alike — never leaked globally onto third-party dependencies (CMSIS, FreeRTOS-Kernel, LVGL, FatFS) consumed from `$WS_ROOT/ws-libs/` (§3.1). It is gate 1's definition of "build passes".
- **README surface (D13)** — `README.md` presents the canonical command set and never invents its own invocations.
- **Unit-test framework & CTest policy (D14)** — which C unit-test framework is used on the host tier (e.g. Unity, CppUTest, cmocka, consumed via `deps.json` + `$WS_ROOT/ws-libs/`), the default CTest timeout, and which host sanitizer presets run in CI.

Good — one canonical command set everywhere:

```text
README, task briefs, user-test checklists, and CI all say:
  scripts/build.sh target-debug  # configure+build in $WS_ROOT/ws-workspaces/<workspace>/
  scripts/test.sh host-debug     # host CTest suite against fake HAL
  scripts/flash.sh               # flash + verify + report
```

Bad — every surface invents its own invocation:

```text
README:      arm-none-eabi-gcc -mcpu=cortex-m4 ... (20 flags)
CI:          cmake -B out -DCMAKE_BUILD_TYPE=Debug
a task brief: make BOARD=foo DEBUG=1
# Three builds, three flag sets, no one can reproduce anyone else's image.
```

### 3.1 CMake target & link conventions

Every Embedded C/CMake project follows modern target-based CMake:

- **Explicit visibility everywhere.** All `target_include_directories`, `target_link_libraries`, `target_compile_definitions`, and `target_compile_options` calls specify `PUBLIC`, `PRIVATE`, or `INTERFACE`. Directory-global `include_directories()`, `link_libraries()`, and `add_compile_options()` are forbidden because they break include-path isolation and leak flags into third-party targets.
- **Minimal `PUBLIC` surface.** `PUBLIC` exposes only headers and targets required to compile against a target's public headers. Implementation-only dependencies, HAL headers for `ws_board` (§8.6), and `src/details/` include paths (§5.3) are strictly `PRIVATE`.
- **Target types and names.** Base libs build as `STATIC` (or `INTERFACE` when header-only) and always expose their canonical target name (`ws-<name>-embedded-c` / `ws-hal-<family>-embedded-c`, §4) so consumption stays uniform across repos.
- **Scoped compiler warnings.** Project warning flags (D10) are attached `PRIVATE` to project targets (e.g. via a project-internal `INTERFACE` options target) so third-party libraries consumed from `$WS_ROOT/ws-libs/` (CMSIS, FreeRTOS, LVGL, FatFS) are never broken by project `-Werror` policies.

### 3.2 CTest integration & time-bounded tests

Realizes `base_tech_spec.md` §13 (minimum task tests, CI execution of the host/fake-HAL tier, and time as a test dimension):

- **CTest as the host test runner.** The root `CMakeLists.txt` enables CTest (`include(CTest)` / `enable_testing()`) on host builds, and every host preset defines a matching `testPreset` in `CMakePresets.json` (D3) so unit tests always run via `ctest --preset host-debug --output-on-failure` (wrapped by `scripts/test.sh` under D5). On-target / HIL tests run where hardware is attached (`embedded_system_spec.md` §16).
- **Mandatory timeouts.** Every CTest test target carries a finite timeout — a project-wide default timeout configured in `CMakePresets.json` (`testPresets`) or CMake (D14), plus tighter explicit `set_tests_properties(<test> PROPERTIES TIMEOUT <seconds>)` on tests exercising bus drains, fake-HAL timeouts, or async/RTOS mocks so a hung test always fails loudly rather than stalling CI.
- **Timing & resource budgets.** Flash/RAM/stack budgets are enforced at gate 1 (D6); latency or throughput budgets declared in `testing_spec.md` (`base_tech_spec.md` §13) are verified with explicit headroom in dedicated CTest or on-target benchmark targets.
- **Test-framework isolation.** The C unit-test framework chosen in D14 is pinned in `deps.json`, hydrated into `$WS_ROOT/ws-libs/` (§10), and linked `PRIVATE` to host test executables only — never to firmware targets.

## 4. Naming & Prefix Convention

Realizes `base_tech_spec.md` §8 (lib naming, uniform consumption) (and `embedded_system_spec.md` §14 when paired with it) in C. C has no namespaces; the prefix is the namespace. The root prefix is `ws_` (workspace) — chosen so base libs stay reusable in any C firmware project; a different root is a global find-and-replace.

**Universal Embedded C naming (every Embedded C project):**

| Artefact | Name | Example |
|---|---|---|
| Public function | `ws_<module>_<verb>[_<object>]` | `ws_uart_send`, `ws_sensor_read`, `ws_bus_publish` |
| Public type | `ws_<name>_t` | `ws_bus_t`, `ws_sample_t`, `ws_i2c_t`, `ws_time_t` |
| Error code enum | `ws_<name>_err_t`, members `WS_<NAME>_<CODE>`, `WS_<NAME>_OK = 0` | `ws_sensor_err_t`, `WS_SENSOR_TIMEOUT` |
| Error value | `ws_<name>_error_t` via `WS_ERROR_TYPE` (§6) | `ws_sensor_error_t` |
| Enum type | `ws_<name>_t`, members `WS_<NAME>_<MEMBER>` | `ws_health_t`, `WS_HEALTH_DEGRADED` |
| Macro / compile-time config | `WS_<NAME>` | `WS_CFG_UART2_BAUD`, `WS_MAX_SYSTEMS` |
| Header guard | `WS_<PATH>_H` | `WS_WS_SENSOR_SENSOR_H`, `WS_USER_API_H` |
| Public header | `<name>.h` under `include/ws/<name>/` | `<ws/error/error.h>`, `<ws/time/time.h>`, `<ws/bus/bus.h>` |
| HAL header | `<peripheral>.h` under `include/ws/hal/<family>/` | `<ws/hal/stm32f4/gpio.h>` |
| Base lib repo/target | `ws-<name>-embedded-c` (HAL: `ws-hal-<family>-embedded-c`, `base_tech_spec.md` §8) | `ws-error-embedded-c`, `ws-time-embedded-c`, `ws-bus-embedded-c`, `ws-hal-stm32f4-embedded-c` |
| File-static object/function | `s_<name>` | `s_bus`, `s_sample_count` |
| Const table / policy / dispatch table | `k_<name>` | `k_uart2_cfg`, `k_policy_fast`, `k_backoff_exp_ops` |
| Base lib internal headers | `src/details/` | `src/details/` |

**Conditional naming *(applies when paired with `embedded_system_spec.md`)*:**

| Artefact | Name | Example |
|---|---|---|
| System shared types | `<name>_types.h` | `<systems/sampling/sampling_types.h>` |
| System behavior | `<name>_system.h` | `<systems/sampling/sampling_system.h>` |
| Interface header | `isystem.h` | `include/system/isystem.h` |
| Board startup contract | `board.h` (`ws_board_init`, `ws_board_err_t`, `ws_board_error_t`) | `include/system/board.h` (impl: `boards/<board>/board_init.c`, target `ws_board`) |
| System internal headers | `src/details/systems/<name>/` | `src/details/systems/sampling/` |

> **Good** — prefixed, typed, consistent. **Bad** — colliding global names and bare enums:
> ```c
> ws_sensor_error_t ws_sensor_read(ws_sensor_t *s, ws_sample_t *out);  // Good
> int readSensor(Sensor *s, Sample *out);                              // Bad: no prefix, no error value
> enum { OK, FAIL };                                                   // Bad: OK will collide with something, everywhere
> ```

## 5. Include Mechanics

Realizes `base_tech_spec.md` §3, §4 & §6 (and `embedded_system_spec.md` §2 when paired with it: public/internal split; registers only in the HAL). Two rules apply to **every Embedded C project**: (1) base libs and third-party libraries are consumed from `$WS_ROOT/ws-libs/` via target-isolated `PUBLIC` include directories (never copied into the project source tree), and (2) internal implementation headers live under `src/details/` as `PRIVATE` include directories (§5.3).

*(Conditional — when paired with `embedded_system_spec.md`):* the project additionally enforces a physical two-way split at the top of the authored include tree (`include/user/` vs. `include/system/`, plus `ws_board` HAL isolation, §5.1–§5.2, §5.4) via CMake include-path scoping plus a generated header (§8). `app/main.c` literally cannot include anything outside its four allowed roots: `include/user/`, the generated `user_types.h` directory, `ws-error-embedded-c`'s isolated `include/` directory, and (when used in shared types) `ws-time-embedded-c`'s isolated `include/` directory (§8.6). Non-`embedded_system_spec.md` C projects use a standard authored `include/` root for their own public headers while keeping the `$WS_ROOT/ws-libs/` and `src/details/` rules unchanged.

### 5.1 The two authored include roots *(when paired with `embedded_system_spec.md`)*

```text
include/
├── user/                           ★ USER CONTRACT — only app/main.c (and app_api.c) uses this
│   └── user_api.h                  ★ The only authored header main.c may include
│
└── system/                         ★ INTERNAL — used by systems + app impl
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

**Physical location of base libs (`$WS_ROOT/ws-libs/` — universal).** The `ws/` root is never authored under `include/`, and dependencies are never copied into the project's source tree (`base_tech_spec.md` §3 & §8). Base libs — ours and external alike — are pinned in `deps.json`, materialised into `$WS_ROOT/ws-libs/<name>/` by `$WS_ROOT/ws-tools/sync` (§10), and linked into the build via CMake targets. Each dependency exposes its own `include/` directory via its CMake target's `PUBLIC` include path, so consumers include `<ws/<name>/...>` (and for HAL libs `ws-hal-<family>-embedded-c`, `<ws/hal/<family>/<periph>.h>`) identically to any third-party lib. Because each base lib lives in its own isolated directory, exposing `ws-error-embedded-c` and `ws-time-embedded-c` onto the `app` target exposes **only** `<ws/error/...>` and `<ws/time/...>` — never `<ws/bus/...>` or `<ws/hal/...>`. A lib under development in a standalone workshop repo (§11) is never on the project's include path. Because materialised repos preserve the identical internal layout, no consumer `#include` statement ever changes across version bumps.

### 5.2 Include rules *(when paired with `embedded_system_spec.md`)*

Each include tree is its own root — no shared parent directory is ever on the path, so an include spelling carries no tree prefix: `include/user/` yields `<user_api.h>`, `include/system/` yields `<isystem.h>`, `<board.h>`, and `<systems/<name>/...>`, and each linked lib's `include/` under `$WS_ROOT/ws-libs/` yields `<ws/<name>/...>` (or `<ws/hal/<family>/...>` for HAL libs). A spelling like `<user/...>` or `<system/...>` never appears — those would require a shared root and make the split unenforceable.

| Code location | May include from `include/user/` + generated `user_types.h` + `<ws/error/error.h>` (+ `<ws/time/time.h>`) | May include from `include/system/` and other `ws/` libs | May include `<ws/hal/...>` |
|---|---|---|---|
| `app/main.c` (user firmware) | YES (these four roots only — §8.6) | NO — enforced by CMake (§8.6) | NO — enforced by CMake (§8.6) |
| `src/app/app_api.c` (app impl) | YES (it implements `user_api.h`) | YES (incl. `<board.h>` and `config/firmware/`) | NO — enforced by CMake (§8.6); boot-time board/clock setup lives in `boards/<board>/board_init.c` |
| `boards/<board>/board_init.c` (board target `ws_board`) | NO (except `<ws/error/error.h>` via `<board.h>`) | `<board.h>` + board/firmware clock & pin config headers (`boards/<board>/`, `config/firmware/`) | YES — boot-only clock, pin, and board bring-up called once from `ws_app_start()` |
| `src/systems/<name>/*.c` (system impl) | NO (except `<ws/error/error.h>` / `<ws/time/time.h>` via base libs) | YES — base libs + other systems' `*_types.h` only | YES — through `<ws/hal/<family>/<periph>.h>` only |
| Standalone base-lib workshop repo (`src/*.c`, §11) | NO (except `<ws/error/error.h>` / `<ws/time/time.h>` if composed) | NO — only its own `include/` and composed base libs' `ws/` headers | HAL libs only from `ws-hal-<family>-embedded-c`'s own sources |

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

### 5.3 Internal headers *(universal)*

For every library (base lib, project component lib, or system lib), internal headers live under `src/details/` and are never included from outside their owning library's `src/` directory. Public headers live in the target's `PUBLIC` include root (`include/ws/<name>/` for base libs; `include/system/systems/<name>/` for systems under `embedded_system_spec.md`), and those are the only headers consumers may include. The build enforces this via per-target `PRIVATE` include-path scoping (§3.1):

- A base lib target adds its own `src/details/` as `PRIVATE`.
- *(When paired with `embedded_system_spec.md`):* each system target `<name>` adds **only `src/details/systems/<name>/`** as `PRIVATE` — **never** the shared `src/details/` parent directory — so one system cannot reach into another system's internal headers.

### 5.4 Why two authored roots instead of three *(when paired with `embedded_system_spec.md`)*

Two authored roots encode the only boundary that must be physically enforced (user code may see only `include/user/` + generated `user_types.h` + `ws-error-embedded-c` + `ws-time-embedded-c`), base libs are consumed identically to third-party libs (a header path and a CMake target from `$WS_ROOT/ws-libs/`, nothing more), and keeping each base lib's `include/` isolated per target ensures that exposing `ws-error-embedded-c` and `ws-time-embedded-c` onto `app` cannot leak `ws-bus-embedded-c` or `ws-hal-*`.

## 6. Error Values in Embedded C

Realizes `base_tech_spec.md` §4 (errors are values) (and `embedded_system_spec.md` §3, §11 when paired with it, including the three fixed severity classes — a deliberate firmware extension to `base_tech_spec.md` §4's three-field error value so callers and fault handlers can route directly without allocating). C has no sum types and no exceptions; the realization is a small typed struct returned **by value**, with the function's result — when there is one — in an out-parameter:

```c
// include/ws/error/error.h — the ws-error-embedded-c base library (first lib in the bootstrap, base_tech_spec.md §8)
#ifndef WS_WS_ERROR_ERROR_H
#define WS_WS_ERROR_ERROR_H

#include <stddef.h>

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

#endif /* WS_WS_ERROR_ERROR_H */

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
- **Code enums and error values live in one header** — the owning system's `<name>_types.h`, or the owning base lib's public header (`<ws/bus/bus.h>`, `<ws/hal/<family>/<periph>.h>`). Consumers alias, never redefine (`base_tech_spec.md` §6's placement rule). **Include-isolation rule *(when paired with `embedded_system_spec.md`)*:** because `app/main.c` only sees `include/user/`, generated `user_types.h`, `ws-error-embedded-c`, and `ws-time-embedded-c` (§8.6), any `*_types.h` header that aliases a base-lib error type by including another base lib (such as `<ws/bus/bus.h>` or `<ws/hal/<family>/<periph>.h>`) is **internal-only** and must **never** be listed in `WS_USER_TYPE_HEADERS` (§8.5).
- **The full catalog** — every code, its meaning, its typical recovery — lives in `project_understanding.md`; adding a code updates both places in the same change (`embedded_system_spec.md` §11).

> **Good** — the error pinpoints the failure; the caller checks every fallible return and decides:
> ```c
> ws_sensor_error_t err = ws_sensor_read(&s, &sample);
> if (WS_FAILED(err)) {
>     ws_log_error(err.code, err.severity, err.message, err.source);  // all static
>     const ws_msg_header_t hdr = {
>         .type = "sample.failed", .source = "sampling", .target = NULL, .correlation_id = id,
>     };
>     const ws_sample_failed_t payload = { .error = err };
>     ws_bus_error_t pub_err = ws_bus_publish(&bus, &hdr, &payload, sizeof(payload));
>     if (WS_FAILED(pub_err)) {
>         ws_log_error(pub_err.code, pub_err.severity, pub_err.message, pub_err.source);
>     }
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

*(Applies when paired with `embedded_system_spec.md`.)* Realizes `base_tech_spec.md` §6 and `embedded_system_spec.md` §6. Every system implements the same contract at `include/system/isystem.h`, as a vtable struct over a `void *self` — the C form of an interface:

```c
// include/system/isystem.h
#ifndef WS_ISYSTEM_H
#define WS_ISYSTEM_H

#include <stddef.h>
#include <stdint.h>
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
       (base_tech_spec.md §4's only direct-call exception).
       cfg points to the system's compiled-in Tier-1 const config struct in flash
       (or NULL to use code defaults); user_overrides / user_overrides_len is that
       system's bounded Tier-2 NVM override slice (NULL / 0 when absent —
       embedded_system_spec.md §8). */
    ws_system_error_t (*initialize)(void *self, const void *cfg,
                                    const uint8_t *user_overrides, size_t user_overrides_len);
    ws_system_error_t (*start)(void *self);
    ws_system_error_t (*stop)(void *self);

    /* Identity */
    const char *(*name)(const void *self);
    const char *(*version)(const void *self);

    /* Health (used by tests, startup/shutdown diagnostics, or by the system
       itself when publishing health events; the app never polls systems
       directly after startup — §8.2). */
    ws_health_status_t (*health)(const void *self);
};

#endif /* WS_ISYSTEM_H */
```

**System internal structure** (realizes `embedded_system_spec.md` §6):

```text
Sampling System
├── Public surface
│   ├── Types (shared)   → include/system/systems/sampling/sampling_types.h
│   └── Behavior         → include/system/systems/sampling/sampling_system.h
│                          (the ws_isystem_t instance + the system's typed API)
├── Internal headers     → src/details/systems/sampling/
├── Implementation       → src/systems/sampling/sampling_system.c
└── Config schema        → config/firmware/sampling_cfg.h  (compiled-in Tier-1 const config, §8)
```

**Static instances, not factories** (`embedded_system_spec.md` §3, §7): a system is a struct with its state, and exactly one `static` instance of it exists in the hidden app implementation; its behavior header exposes `extern const ws_isystem_t ws_sampling_system_ops;` plus its typed constructor-style init. No `malloc`, no registry of dynamic instances.

**System communication**: the behavior surface is where the system subscribes and publishes on the `ws_bus_t` handle it receives at init (`ws_bus_subscribe`, `ws_bus_publish` — the bus base lib's API); it never calls another system (`base_tech_spec.md` §4).

## 8. App Layer in Embedded C

*(Applies when paired with `embedded_system_spec.md`.)* Realizes `base_tech_spec.md` §6 and `embedded_system_spec.md` §7. The app layer has four artifacts.

### 8.1 `include/user/user_api.h` — the public contract

The only authored header that user firmware may include. It declares the app's minimal high-level interface and includes the generated `user_types.h` (§8.5).

```c
// include/user/user_api.h
#ifndef WS_USER_API_H
#define WS_USER_API_H

#include <stdbool.h>
#include <stdint.h>

#include <ws/error/error.h>   // ws-error-embedded-c is on the user target's path (§8.6)
#include <user_types.h>       // user-facing system types, assembled at build time (§8.5)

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
    bool        running;
    uint8_t     healthy_systems;
    uint8_t     degraded_systems;
    const char *degraded_detail;   /* first degraded system's detail, or NULL */
} ws_app_status_t;

/* One-shot lifecycle — Tier-1 firmware config (config/firmware/app_cfg.h) is
   compiled into app_api.c; Tier-2 NVM overrides (when present) are loaded
   internally during start(). */
ws_app_error_t  ws_app_start(void);
ws_app_error_t  ws_app_stop(void);
ws_app_status_t ws_app_status(void);

/* Superloop turn (superloop shape) */
void ws_app_step(void);

/* Bare-metal RTOS scheduler start (never exposes RTOS headers to main.c) */
_Noreturn void ws_app_run_scheduler(void);

/* Fault policy entry (embedded_system_spec.md §11): record, safe state, reset */
_Noreturn void ws_app_panic(const char *reason);

#endif /* WS_USER_API_H */
```

### 8.2 `src/app/app_api.c` — the implementation (hidden from user)

Implements the public contract. Compiled into the image (via the `app_api` library target) but invisible to user code; it does the wiring once at boot, then orchestrates only through the bus:

- **boot (`ws_app_start`):** clock/board setup via `ws_board_error_t ws_board_init(void)` (declared alongside `ws_board_err_t` / `ws_board_error_t` in `include/system/board.h`, implemented in `boards/<board>/board_init.c` as its own CMake target `ws_board` with `PRIVATE` HAL include paths so `app_api.c` stays physically HAL-free per §5.2) → create the bus → initialize systems in declared order passing each system's compiled-in Tier-1 `const` config struct pointer from `config/firmware/` plus its bounded Tier-2 NVM override slice (`NULL, 0` when absent; **any** non-`OK` return from `initialize()` or `start()` aborts boot — including any invalid or non-whitelisted config value per `base_tech_spec.md` §7; optional hardware absences degrade internally inside `initialize()`, publish `component.missing`, set `WS_HEALTH_DEGRADED`, and return `WS_SYSTEM_OK` per `embedded_system_spec.md` §6) → start systems → send initial commands. Then: bus only.
- **shutdown (`ws_app_stop`):** drain, `stop()` each system in reverse initialization order (`base_tech_spec.md` §4's lifecycle exception; there is no Stop command), then reset or sleep.
- **`ws_app_status()` / `ws_app_step()` / `ws_app_run_scheduler()`:** aggregates health events into the generic summary (never reaches into systems); runs one superloop dispatch turn when in superloop shape; for bare-metal RTOS projects, `ws_app_run_scheduler()` invokes `vTaskStartScheduler()` followed by `ws_app_panic("scheduler exited")` so `_Noreturn` holds unconditionally and `app/main.c` never includes RTOS headers.

The systems it wires are the statically allocated instances (§7); the file is the only place that knows them all.

### 8.3 `app/main.c` — the user-written entry point

Lives at the top-level `app/` directory (not under `src/`). The user owns it; it includes **only** `user_api.h` and takes one of three shapes (`embedded_system_spec.md` §7):

1. **Superloop (`int main(void)`):** calls `ws_app_start()`, then loops `ws_app_step()`.
2. **Bare-metal RTOS (`int main(void)`, e.g. STM32 + native FreeRTOS):** calls `ws_app_start()`, then calls `ws_app_run_scheduler()` (never `#include <FreeRTOS.h>`).
3. **Vendor-managed RTOS (`void app_main(void)`, e.g. ESP-IDF):** the RTOS scheduler is already running before user code enters; `app_main()` calls `ws_app_start()` and returns (or yields on an RTOS delay) — never calling `ws_app_run_scheduler()`.

```c
// app/main.c — the user's file
#include <user_api.h>

int main(void) {
    ws_app_error_t err = ws_app_start();
    if (WS_FAILED(err)) { ws_app_panic(err.message ? err.message : "start failed"); }

    for (;;) { ws_app_step(); }     // bare-metal RTOS calls ws_app_run_scheduler() instead
}
```

That is the entire user-facing application. Adding a system never changes this file. (Where a firmware project genuinely boots from a runtime filesystem path rather than compiled-in Tier-1 headers, any project-specific startup parameter is recorded in `project_understanding.md`.)

### 8.4 Why this split

| Artifact | Owned by | Includes | Purpose |
|---|---|---|---|
| `include/user/user_api.h` | The architecture (the contract) | freestanding std + `<ws/error/error.h>` + generated `user_types.h` | The user-facing API. Stable across refactors. |
| generated `user_types.h` | The build (from user-facing systems' `*_types.h` listed in `WS_USER_TYPE_HEADERS`) | freestanding std + `<ws/error/error.h>` + `<ws/time/time.h>` only (enforced) | Re-exports user-facing system types without exposing `include/system/` or internal base/HAL libs. |
| `src/app/app_api.c` | The architecture team (internal) | `user_api.h` + `board.h` + `config/firmware/` + system behavior headers + non-HAL base lib headers | Implements the API; refactors freely. |
| `app/main.c` | The user | only `user_api.h` | The user's entry point. |

Good — adding a system is contained: if it exports user-facing types, add its `*_types.h` (obeying §8.5's 4-root rule) to the generation list (§8.5), add its wiring to `app_api.c`, done. Bad — adding a system means editing `main.c`.

### 8.5 Generating `user_types.h`

Realizes `base_tech_spec.md` §6 (generated artifacts are build-owned: regenerated when their sources change, dependency-wired so nothing compiles against a missing artifact, coexisting safely with their sources). A CMake list names the user-facing type headers; a custom command concatenates them into `<build>/generated/include/user/user_types.h` — the only generated directory added to the app target alongside `include/user/`:

```cmake
# cmake/generate_user_types.cmake — single source of truth: list only user-facing
# *_types.h headers that strictly obey the 4-root rule (freestanding stdlib +
# <ws/error/error.h> + <ws/time/time.h> only). Internal-only type headers that
# include ws-bus-embedded-c, ws-hal-*, or other base libs stay out of this list (§6).
set(WS_USER_TYPE_HEADERS
    ${CMAKE_SOURCE_DIR}/include/system/systems/sampling/sampling_types.h
    ${CMAKE_SOURCE_DIR}/include/system/systems/storage/storage_types.h
)

set(WS_USER_TYPES_OUT ${CMAKE_BINARY_DIR}/generated/include/user/user_types.h)
file(MAKE_DIRECTORY ${CMAKE_BINARY_DIR}/generated/include/user)

add_custom_command(
    OUTPUT ${WS_USER_TYPES_OUT}
    COMMAND ${CMAKE_COMMAND}
        -DOUT=${WS_USER_TYPES_OUT}
        "-DHEADERS=${WS_USER_TYPE_HEADERS}"   # MUST be quoted so VERBATIM passes one semicolon-separated arg
        -P ${CMAKE_SOURCE_DIR}/cmake/assemble_user_types.cmake
    DEPENDS
        ${WS_USER_TYPE_HEADERS}
        ${CMAKE_SOURCE_DIR}/cmake/assemble_user_types.cmake
        ${CMAKE_SOURCE_DIR}/cmake/generate_user_types.cmake
    COMMENT "Generating user_types.h"
    VERBATIM
)

# Nothing may compile against the generated header before it exists:
# EVERY target that includes user_api.h (both app_api and app) declares it.
add_custom_target(user_types DEPENDS ${WS_USER_TYPES_OUT})
add_dependencies(app_api user_types)
add_dependencies(app user_types)
```

The assembly script emits a banner ("generated — do not edit") and preserves each header's **named `#ifndef` guard** exactly (§2) — the generated copy must coexist with the original in one translation unit (specifically `app_api.c`); the step fails loudly on any listed header that lacks a named guard or includes a forbidden header.

Rules for every `*_types.h` header listed in `WS_USER_TYPE_HEADERS` (the step fails loudly when violated):

- Strictly self-contained under the 4-root rule (§8.6): freestanding stdlib + `<ws/error/error.h>` + `<ws/time/time.h>` and nothing else. Never include another system's header; never include `ws-bus-embedded-c`, `ws-hal-*`, or any other base lib. Any `*_types.h` that needs another base lib's headers is internal-only and must not be added to `WS_USER_TYPE_HEADERS`.
- Named `#ifndef` include guard (never `#pragma once`).
- Types and `#define`/`static inline` helpers only — no objects, no external-linkage functions.
- Unique module-prefixed symbol names (C has no namespaces — §4, §9).
- If the owning system's payloads cross a link (§9), they must be wire-ready.

### 8.6 Enforcement

Realizes `base_tech_spec.md` §6 (enforced by construction) and `embedded_system_spec.md` §2. The `app` target's include path contains exactly **four roots**: `include/user/`, `<build>/generated/include/user/`, `ws-error-embedded-c`'s own `include/` directory under `$WS_ROOT/ws-libs/`, and (when used in shared types) `ws-time-embedded-c`'s own `include/` directory under `$WS_ROOT/ws-libs/`. Because each base lib lives in its own isolated directory, exposing `ws-error-embedded-c` and `ws-time-embedded-c` exposes **only** `<ws/error/...>` and `<ws/time/...>` — never `ws-bus-embedded-c`, `ws-hal-*`, or any other base lib. That same 4-root isolation is why only `*_types.h` headers obeying §8.5 may enter `WS_USER_TYPE_HEADERS`; internal type headers referencing other base libs stay inside `include/system/`. The `app` target never sees `include/system/`, any HAL root, or RTOS headers, so any attempt to `#include <systems/...>`, `<ws/hal/...>`, or `<FreeRTOS.h>` from `app/main.c` fails at compile time with "header not found". Similarly, `boards/<board>/board_init.c` compiles in its own static library target (`ws_board`) whose HAL include paths are `PRIVATE`, so `src/app/app_api.c` links `ws_board` and includes `<board.h>` while remaining physically unable to include `<ws/hal/...>`.

**Fallback (no codegen — explicit deviation from `base_tech_spec.md` §6).** A small project may opt out of code generation (§14, D11) by having `user_api.h` include the user-facing `*_types.h` headers directly and exposing `include/system/` as a `PUBLIC` include dir of `app_api`. Because `base_tech_spec.md` §6 mandates that the user/internal split is *enforced by construction, not convention*, choosing this fallback is a **deliberate, opt-in deviation** (`base_tech_spec.md` Intro): it must be explicitly recorded with its rationale in `project_understanding.md`, acknowledging that the "`main.c` cannot include system headers" guarantee degrades from a compile-time error to convention. The generated-header approach is the default.

## 9. Wire Types & Message Payloads in C

*(Applies when paired with `embedded_system_spec.md`.)* Realizes `base_tech_spec.md` §5 (communication contract, target addressing, serialization by stage) and `embedded_system_spec.md` §5. Payload structs are the shared types of §8.5; whether they must be wire-ready follows from the owning system's execution stage, declared at planning time:

- **Stages 1–2 (in-image):** plain structs; fixed-width fields anyway; pointers allowed only to static storage. `ws_msg_header_t` is the **in-image header** form: `type` (`const char *` in static storage), `source` (`const char *` naming the emitting system or app), `target` (`const char *` in static storage naming the target system for directed commands, or `NULL` for broadcast events and single-handler commands — realizing `base_tech_spec.md` §5), `timestamp` (`ws_time_t` = `uint64_t` microseconds since boot, defined in `ws-time-embedded-c`'s `<ws/time/time.h>`), `correlation_id` (`uint32_t`), and `expects_response` (`bool`).
- **Stages 3–4 (cross-core/cross-link wire envelope):** value fields only — fixed-width integers, fixed-size arrays, explicit lengths. No pointers, no bitfields on wire-facing structs, no implicit padding assumptions. A Stage 3–4 link transport never transmits `ws_msg_header_t` pointers verbatim: it maps `type`, `source`, and `target` to fixed numeric IDs (from a shared message/endpoint registry) or length-prefixed UTF-8 strings, wrapped in explicit link framing (e.g., COBS + length + CRC-16/32).

Wire rules:

- **Explicit encode/decode, never struct punning.** A payload crosses a link through `ws_<name>_encode()` / `ws_<name>_decode()` functions over byte buffers — never `memcpy` of a struct with padding onto a wire. Endianness and field order are fixed by the encode functions (little-endian default). Codec function prototypes live in the owning system's behavior header (`<name>_system.h`) or a dedicated codec header — never inside `*_types.h` (which stays free of external-linkage functions per §8.5).
- **No colliding unprefixed error types in `*_types.h`.** Because C has no namespaces and multiple `*_types.h` files concatenate into `user_types.h`, never define a generic unprefixed enum like `ws_codec_err_t` inside a system's `*_types.h` — prefix codec error codes with the owning system (`ws_<system>_err_t` / `ws_<system>_codec_err_t`), or consume a shared codec error type from a dedicated base lib (kept out of `WS_USER_TYPE_HEADERS` unless whitelisted).
- **Timebase callback contract.** Any injected timebase callback across base libraries (e.g. `ws-bus-embedded-c`'s `now_us`) uses the same `ws_time_t (*now_us)(void)` (`uint64_t`) signature so time sources compose directly without 32-bit wrap.

```c
// include/system/systems/sampling/sampling_types.h — wire-ready payload (types only, §8.5)
#ifndef WS_SYSTEMS_SAMPLING_TYPES_H
#define WS_SYSTEMS_SAMPLING_TYPES_H

#include <stdint.h>
#include <ws/error/error.h>
#include <ws/time/time.h>

typedef enum {
    WS_SAMPLING_OK = 0,
    WS_SAMPLING_BUFFER_TOO_SMALL,
    WS_SAMPLING_MALFORMED,
} ws_sampling_err_t;
WS_ERROR_TYPE(ws_sampling_err_t, ws_sampling_error_t);

typedef struct {
    uint32_t  sensor_id;
    int32_t   milli_c;         /* 21.5 °C → 21500; signed for sub-zero temps */
    ws_time_t captured_at;
    uint32_t  correlation_id;
} ws_sample_t;

#endif /* WS_SYSTEMS_SAMPLING_TYPES_H */

// include/system/systems/sampling/sampling_system.h — codec functions (behavior/codec surface)
ws_sampling_error_t ws_sample_encode(const ws_sample_t *s, uint8_t *buf, size_t cap, size_t *out_len);
ws_sampling_error_t ws_sample_decode(const uint8_t *buf, size_t len, ws_sample_t *out);
```

> **Good** — explicit, fixed-width, portable. **Bad** — `send(fd, &sample, sizeof sample, 0)` — padding, endianness, and bitfields just became the protocol.

## 10. Dependency Manifest — `deps.json` & CMake

Realizes `base_tech_spec.md` §3 & §8 (one authoritative manifest per dependency; `$WS_ROOT/ws-libs/` hydrated by `$WS_ROOT/ws-tools/sync`; dependencies are never copied into a project's source tree) (and `embedded_system_spec.md` §14 when paired with it). For Embedded C (an unmanaged/source-linked ecosystem), `deps.json` at the project root is the sole authoritative manifest declaring every firmware dependency and consumed `ws-*` base lib with pinned refs; CMake reads it at configure time; agents read it before adding any dependency. Build-time only — no runtime counterpart.

### 10.1 The manifest shape & validation (self-contained)

Realizes `base_tech_spec.md` §3 and §8. `deps.json` is strict JSON (no comments), validated at configure time against `schemas/deps.schema.json`; any invalid or unknown field fails fast naming the offending field path.

```json
{
  "third_party": {
    "dir": "$WS_ROOT/ws-libs",
    "search_paths": [],
    "external_libs": {
      "ws-error-embedded-c":       { "type": "git", "url": "https://github.com/ws-base-libs/ws-error-embedded-c",       "ref": "v0.1.0" },
      "ws-time-embedded-c":        { "type": "git", "url": "https://github.com/ws-base-libs/ws-time-embedded-c",        "ref": "v0.1.0" },
      "ws-bus-embedded-c":         { "type": "git", "url": "https://github.com/ws-base-libs/ws-bus-embedded-c",         "ref": "v0.1.0" },
      "ws-hal-stm32f4-embedded-c": { "type": "git", "url": "https://github.com/ws-base-libs/ws-hal-stm32f4-embedded-c", "ref": "v0.1.0" },
      "CMSIS_6":                   { "type": "git", "url": "https://github.com/ARM-software/CMSIS_6",                   "ref": "v6.4.0" },
      "cmsis_device_f4":           { "type": "git", "url": "https://github.com/STMicroelectronics/cmsis_device_f4",     "ref": "v2.6.10" }
    },
    "downloaded_libs": {
      "FreeRTOS-Kernel": { "type": "fetchcontent", "url": "https://github.com/FreeRTOS/FreeRTOS-Kernel", "tag": "V11.1.0" },
      "lvgl":            { "type": "fetchcontent", "url": "https://github.com/lvgl/lvgl",                "tag": "v9.2.2" },
      "Unity":           { "type": "fetchcontent", "url": "https://github.com/ThrowTheSwitch/Unity",     "tag": "v2.6.0" }
    },
    "system_packages": {}
  },
  "native_manifests": {
    "ui": "ui/package.json"
  }
}
```

| Field | Values / type | Meaning |
|---|---|---|
| `third_party` (top-level key) | object | Historical manifest root key for unmanaged/source-linked deps; does **not** imply an in-tree `third_party/` directory |
| `third_party.dir` | path / `$WS_ROOT/ws-libs` | Logical cache location where synced deps live (resolved against `$WS_ROOT`; never copied into the project source tree) |
| `third_party.search_paths` | path[] | Optional build-host search prefixes for `find_package` (the sole place build-host absolute paths are permitted, §12; missing paths skipped gracefully, §10.2) |
| `third_party.external_libs` / `third_party.downloaded_libs` | map of entry | `type` ∈ `git \| fetchcontent`; requires `url` and **exactly one** of `ref` or `tag` (pinned tag, commit SHA, or recorded extension branch). Git submodules are disallowed because they check dependencies out inside the project source tree, contradicting `base_tech_spec.md` §3 |
| `third_party.system_packages` | map of entry | `package` (for `find_package`), optional `version` and `components`, optional `fallback` (`type`: `git\|fetchcontent`, `url`, and one of `ref`/`tag`) |
| `native_manifests` *(optional top-level key, sibling to `third_party`)* | `map<string, path>` | Maps each companion surface/ecosystem name (e.g. `"ui"`, `"host"`, `"tools"`) to its project-root-relative native lockfile-backed manifest path (e.g. `"ui/package.json"`, `"host/go.mod"`, `"tools/pyproject.toml"`) without duplicating pins (`base_tech_spec.md` §3 & §8); validated by `schemas/deps.schema.json` and ignored by Embedded C CMake (§10.2) |

**Silicon support material** (CMSIS core + device headers and startup files), **all middleware** (FreeRTOS-Kernel, LVGL, FatFS), and **the host unit-test framework** (e.g. Unity, D14) are manifest entries like any other dependency — never ad-hoc source drops into the repository.

**Workshop & pin rules (`base_tech_spec.md` §8):** `deps.json` lists only consumed, promoted dependencies — an unpromoted lib under development in a standalone workshop repo (§11) never appears here (no `type: local`, no workshop include override). Pins change only via dedicated manifest commits; branch refs are allowed only for recorded extension branches awaiting upstream PR.

### 10.2 How CMake and `$WS_ROOT` consume it

Realizes `base_tech_spec.md` §3 & §8 (link from `$WS_ROOT/ws-libs/`, never copy into the project source tree). `$WS_ROOT/ws-tools/sync` materialises every pinned `git` / `fetchcontent` entry from `deps.json` into `$WS_ROOT/ws-libs/<name>/`. At configure time, `cmake/Dependencies.cmake` resolves `$WS_ROOT` via a `-DWS_ROOT=<path>` cache variable, defaulting to `$ENV{WS_ROOT}` and falling back to `$HOME/ws` (matching `base_tech_spec.md` §3's `~/ws/` convention), then:

1. Validates `deps.json` against `schemas/deps.schema.json` (fails fast naming the offending field).
2. Appends each existing `search_paths` entry to `CMAKE_PREFIX_PATH` — skipping non-existent host paths gracefully (never failing configure on an optional host path) and honoring preset or user-supplied `CMAKE_PREFIX_PATH` overrides so committed `deps.json` files stay portable across hosts and workspace containers.
3. Resolves each C/unmanaged entry without copying into the project source tree:
   - `git` / `fetchcontent` → on local and container builds, verifies `$WS_ROOT/ws-libs/<name>` exists and matches the manifest pin, then **links** it directly (via `FETCHCONTENT_SOURCE_DIR_<UPPER>` or `add_subdirectory` with explicit binary dir under `${CMAKE_BINARY_DIR}/_deps/<name>`). If `$WS_ROOT/ws-libs/<name>` is missing, configure **fails loudly** with an actionable error instructing the user to run `$WS_ROOT/ws-tools/sync` (never silently bypassing `~/ws/ws-libs/`). Clean CI runners either run `$WS_ROOT/ws-tools/sync` first or explicitly opt into disposable build-dir materialisation (e.g. `-DWS_ALLOW_BUILD_DIR_FETCH=ON`), fetching into `${CMAKE_BINARY_DIR}/_deps/<name>` — **never** into the project source tree.
   - `system_packages` → runs `find_package`; on failure, resolves its pinned `fallback` via the same `$WS_ROOT`/CI build-dir rule.
   - `native_manifests` (top-level multi-language index) → ignored by `cmake/Dependencies.cmake`; those belong to `$WS_ROOT/ws-tools/sync` and their respective language toolchains.
4. Exposes each dependency's `include/` directory and CMake target to consuming targets per §5.2 without leaking project warning flags (§3.1).

### 10.3 How agents use it

Read `deps.json` first. If the lib is listed, use the existing entry and its target name. If not, consult `project_understanding.md`'s third-party library catalog; if listed there, add the pinned entry to `deps.json` and run `$WS_ROOT/ws-tools/sync`. If still not listed, follow `base_tech_spec.md` §8's decision tree. The failure mode is always the same and always visible:

> **Bad** — `FetchContent_Declare(freertos ...)` added directly in a `CMakeLists.txt` while `deps.json` already pins `FreeRTOS-Kernel`: two copies, two versions, one flash budget.

## 11. Base Libraries & HAL Libraries in C

Realizes `base_tech_spec.md` §3 & §8 (workshop → publish → consume; `$WS_ROOT/ws-libs/` consumption; live GitHub org inventory; phase-gate lifecycle reviews) (and `embedded_system_spec.md` §14 when paired with it). Each base library has the three-stage lifecycle — **creation in a standalone workshop repo → promotion at first use → consumption via `deps.json` and `$WS_ROOT/ws-libs/`** — and the permanent convention below.

**Pre-creation GitHub org & `$WS_ROOT` check (mandatory).** Before creating any new `ws-<name>-embedded-c` or `ws-hal-<family>-embedded-c` base library — once during project planning (recorded as a reuse / extend / create inventory in `docs/spec_selection.md` and ratified in `docs/project_understanding.md`), and again with explicit lead sign-off before authoring any mid-project base library — enumerate both `$WS_ROOT/ws-libs/` **and** `gh repo list ws-base-libs`, matching by **capability and language** across both `-embedded-c`-suffixed and legacy un-suffixed repos (so legacy un-suffixed C++23 repos such as `ws-error`, `ws-eventbus`, or `ws-config` are never mistaken for Embedded C libraries). Reuse or extend an existing Embedded C repo upstream whenever it fits; create a new base lib only after confirming no suitable repo exists (`base_tech_spec.md` §8).

**Creation — standalone workshop (outside the project repo).** A new base lib is developed standalone in its own repository working copy outside the project's source tree (in the working area alongside the project root, never committed to the app repository's git history):

```text
ws-<name>-embedded-c/                   ← standalone workshop repo — never inside the app repo
├── include/ws/<name>/                  ← public headers — THIS PATH IS PERMANENT
│   └── <name>.h
├── src/                                ← implementation
├── src/details/                        ← internal headers (PRIVATE include dir)
├── tests/                              ← standalone CTest host suite (with TIMEOUT, §3.2), zero project deps
├── examples/                           ← minimal runnable example(s) — promotion gate
├── CMakeLists.txt                      ← builds target ws-<name>-embedded-c standalone
└── README.md                           ← purpose, quick start, API reference, config reference,
                                           examples/, quirks — docs are a promotion gate (§11.1)
```

There is **no path from the workshop into the project build**: the project never `add_subdirectory()`s a workshop directory, no project target links against it, and no unpromoted lib appears in `deps.json` (`base_tech_spec.md` §8). A standalone workshop lib's `CMakeLists.txt` never reaches out into a parent project's directory tree (`../../../...`); external headers such as CMSIS are supplied via CMake variables or `$WS_ROOT/ws-libs/`.

**Promotion — at first use.** Push to `ws-base-libs` as `ws-base-libs/ws-<name>-embedded-c`, tag (e.g. `v0.1.0`), add the pinned entry to `deps.json`, and run `$WS_ROOT/ws-tools/sync` to materialise into `$WS_ROOT/ws-libs/`. The `ws-base-libs` GitHub repository is the single source of truth from the first consumed commit onward. **Modification** — clone the repo standalone into the working area (outside the project tree and outside the `$WS_ROOT/ws-libs/` read-only cache), branch, test standalone, then upstream (PR, preferred) or branch-ref via `deps.json` with intent to upstream (`base_tech_spec.md` §8). Never edit files inside `$WS_ROOT/ws-libs/` directly. **Lifecycle reviews** run at every phase gate and before release (`base_tech_spec.md` §8, `embedded_system_spec.md` §14): verify pin hygiene, unmerged branch-ref entries, continued justification, and workshop cleanliness.

### 11.1 HAL libraries — `ws-hal-<family>-embedded-c`

Realizes `embedded_system_spec.md` §14. A HAL lib is a base lib with one extra dimension — the device family — and a multi-header public surface:

```text
ws-hal-stm32f4-embedded-c/              ← standalone workshop repo — never inside the app repo
├── include/ws/hal/stm32f4/             ← PUBLIC — THIS PATH IS PERMANENT
│   ├── rcc.h                           ← clocks (dependency of most peripherals)
│   ├── gpio.h                          ← pins (dependency of most peripherals)
│   ├── i2c.h                           ← includes rcc.h + gpio.h itself
│   ├── uart.h
│   ├── adc.h
│   ├── timer.h
│   └── flash.h
├── src/                                ← register-level implementation (CMSIS behind it)
├── src/details/                        ← internal headers (PRIVATE include dir)
├── fake/                               ← host-side fake implementing the same public headers + fake/<periph>_fake.h test seams (host-test build §3 D7; embedded_system_spec.md §16)
├── tests/                              ← standalone: on-target smoke + host CTest fake tests (with TIMEOUT)
├── examples/                           ← one minimal example per peripheral — promotion gate
├── CMakeLists.txt                      ← target ws-hal-stm32f4-embedded-c (switches src/ vs. fake/ via WS_HAL_USE_FAKE)
└── README.md                           ← quick start, full config reference, per-header API,
                                           examples/ (one per peripheral), quirks/errata
```

The mechanics that make it simple to use (`embedded_system_spec.md` §14):

- **Per-peripheral headers** — a project includes only what its board uses: `#include <ws/hal/stm32f4/i2c.h>`.
- **C++20 Option A readiness (`extern "C"` guards)** — every public C17 HAL header wraps its declarations and function prototypes in `#ifdef __cplusplus extern "C" { #endif` / `#ifdef __cplusplus } #endif` (keeping `#include` directives outside the `extern "C"` block) so Embedded C++20 projects consuming the HAL under Option A (`embedded_cpp20_tech_spec.md` §5.2, §11.1) link cleanly with zero follow-up patches.
- **Dependency includes are the header's business** — `i2c.h` includes `rcc.h` and `gpio.h` (and enables clocks through `rcc.h` and pins through `gpio.h` — never duplicating `RCC->*ENR` pokes across peripheral files) because using I2C requires them. The user never sets up prerequisites.
- **Config → init → interface** — the user configures the peripheral (in `config/firmware/`, using `k_<periph>_cfg` `const` structs — populated from macro definition lists where macros are used, `embedded_system_spec.md` §8), calls `ws_<periph>_init(&handle, &k_cfg)`, and calls the interface (`ws_i2c_read`, `ws_uart_send`, `ws_gpio_write`, `ws_<periph>_enable/disable`). Multi-instance peripherals (UART, SPI, I2C, Timer) always take an explicit instance handle (`ws_<periph>_t *`) rather than hardcoding a single hardware instance. Target frequencies and pin assignments are config inputs; clock trees, PLL/wait-state setup, dividers, and pin mux registers are derived inside the lib.
- **Bounded waits & typed errors** — every hardware status poll carries an explicit timeout (never an unbounded `while (!ready) {}`) and returns a `WS_ERROR_TYPE` value (§6) on failure or timeout.
- **The `fake/` mirror & `WS_HAL_USE_FAKE` switch** — every `ws-hal-<family>-embedded-c` library switches between target `src/` and host `fake/` through one uniform CMake cache option: `option(WS_HAL_USE_FAKE "Build host fake HAL instead of target registers" <ON when NOT CMAKE_CROSSCOMPILING, else OFF>)`, set explicitly in `CMakePresets.json` (`WS_HAL_USE_FAKE=ON` in host presets, `OFF` in target presets, §3 D3). When `WS_HAL_USE_FAKE=ON`, the HAL target compiles `fake/` sources and exposes `fake/` (for host-only `<periph>_fake.h` test seams: state inspection, fault injection, steerable time) alongside `include/`; when `OFF`, it compiles `src/` against CMSIS and never exposes `fake/`. Test-only fake seams never appear in `include/ws/hal/<family>/` or target builds.

A lib-creating task must get three facts right, because consumers rely on them: the public header path and prefix match the layout above, the CMake target is `ws-<name>-embedded-c` / `ws-hal-<family>-embedded-c` (linkable when resolved via `deps.json` from `$WS_ROOT/ws-libs/`), and HAL libs honor `WS_HAL_USE_FAKE`. These facts are inlined into every creating task's brief.

> **Good** — consume the promoted copy via `deps.json` (`$WS_ROOT/ws-libs/`). **Bad** — reach into a workshop clone mid-development:
> ```c
> #include <ws/hal/stm32f4/gpio.h>                                       // Good: linked via deps.json
> #include "../../ws-hal-stm32f4-embedded-c/include/ws/hal/stm32f4/gpio.h" // Bad: no pin, no gate
> ```

## 12. Project Layout in Embedded C

Realizes `base_tech_spec.md` §3 (the project root is the app; paths are relative to it; dependencies live in `$WS_ROOT/ws-libs/`, never in the project source tree) (and `embedded_system_spec.md` §15 when paired with it). Universal Embedded C/CMake entries (`docs/`, `include/`, `src/`, `src/details/`, `tests/`, `cmake/toolchain-*.cmake`, `cmake/Dependencies.cmake`, `schemas/deps.schema.json`, `scripts/`, `tmp/`, `deps.json`, `CMakeLists.txt`, `CMakePresets.json`, `README.md`) apply to every Embedded C project; entries tagged *(embedded_system_spec.md)* apply when paired with `embedded_system_spec.md`:

```text
<project-root>/
├── docs/
│   ├── spec_selection.md            # spec-assembly record + planning reuse/extend/create inventory
│   ├── base_tech_spec.md            # 1a (component datasheets live in $WS_ROOT/ws-docs/, tracked by reference)
│   ├── embedded_c_tech_spec.md      # 1b — this document
│   ├── embedded_system_spec.md      # 1c (embedded_system_spec.md)
│   ├── hardware_tech_spec.md        # 1c — when custom hardware is present
│   ├── project_understanding.md     # 2 — idea, systems, contracts, toolchain answers, error catalog
│   ├── testing_spec.md              # 3 — when/how/what to verify; CI & on-target gates
│   ├── git_workflow.md              # 4 — project git/GitHub conventions
│   ├── project_plan.md              # 5 — phased plan with self-contained briefs
│   ├── agent_workflow.md            # 6 — optional, when agents are used
│   └── worklog.md                   # 7 — append-only execution log, one entry per Task ID
├── hardware/                        # hardware design artifacts + hardware/wiring/pin_map.md (embedded_system_spec.md)
├── app/                             # (embedded_system_spec.md)
│   └── main.c                       # user-written entry point (§8.3)
├── include/
│   ├── user/                        # user contract (§5.1, §8.1) (embedded_system_spec.md)
│   └── system/                      # internal system headers + isystem.h + board.h (§5.1, §7) (embedded_system_spec.md)
├── src/
│   ├── app/                         # hidden app implementation (§8.2) (embedded_system_spec.md)
│   ├── systems/                     # system implementations (§7) (embedded_system_spec.md)
│   └── details/                     # PRIVATE internal headers (§5.3; per-system under details/systems/<name>/ under embedded_system_spec.md)
├── config/
│   └── firmware/                    # Tier-1 config: macro lists / compiled-in const-struct config headers (§8) (embedded_system_spec.md)
├── boards/                          # per-board: linker script, memory map, board_init.c (ws_board), flash config (embedded_system_spec.md)
│   └── <board>/
├── cmake/                           # toolchain-*.cmake & Dependencies.cmake (universal); generate_user_types.cmake & assemble_user_types.cmake (embedded_system_spec.md)
├── schemas/
│   └── deps.schema.json             # strict JSON schema for deps.json (§10.1)
├── scripts/                         # canonical task scripts (§3 D5)
├── tests/                           # host CTest suites (fake HAL, §3.2) + on-target smoke/HIL tests
├── tmp/                             # ephemeral agent working files — gitignored, never a deliverable
│   ├── handoff/                     # execution-time handoff files (base_tech_spec.md §9)
│   └── scratchpad/                  # planning scratchpads (base_tech_spec.md §2)
├── deps.json                        # links deps from $WS_ROOT/ws-libs/ (§10) — never copied into repo tree
├── CMakeLists.txt
├── CMakePresets.json                # canonical host + target configure/build/test presets (D3)
└── README.md
```

**Absolute paths are forbidden in the spec, in the plan, and in any brief** (`base_tech_spec.md` §3) — every path is project-root-relative (or `$WS_ROOT`-relative); the sole exception is `search_paths` in `deps.json`, which name build-host locations (skipped gracefully by `cmake/Dependencies.cmake` when absent on another host, §10.2). `tmp/` and `build/` are gitignored (disposable local artifacts, never committed). Dependencies are never copied into the repository tree (`$WS_ROOT/ws-libs/` holds synced checkouts; CI fallbacks live inside `build/_deps/`), and standalone base-lib workshop repos live outside the project repository (§11). Scratchpad/handoff lifetimes follow `base_tech_spec.md` §2 and §9, and workspace mechanics follow `embedded_system_spec.md` §15; this spec fixes only the entries named above.

## 13. Worked Example — Stage 2.1 `ws-hal-stm32f4-embedded-c` (GPIO)

*(Applies when paired with `embedded_system_spec.md`. Illustrative brief structure for creating a HAL base library from scratch — assumes the mandatory planning-time `ws-base-libs` + `$WS_ROOT` inventory recorded in `docs/spec_selection.md` found no existing STM32F4 HAL repo to reuse or extend.)* Brief structure is fixed by `base_tech_spec.md` §9.

**Stage brief 2.1 — `ws-hal-stm32f4-embedded-c` GPIO foundation**

| Field | Value |
|---|---|
| Stage ID | 2.1 |
| Goal | Create the GPIO foundation of the STM32F4 HAL base lib — the peripheral header every other peripheral will depend on. |
| Delivers | Standalone workshop repository `ws-hal-stm32f4-embedded-c` (outside the app repo: `include/ws/hal/stm32f4/gpio.h`, `src/gpio.c`, `fake/gpio_fake.h`, `fake/gpio_fake.c`, `tests/gpio_test.c`, `examples/gpio_blink.c`, `CMakeLists.txt` building target `ws-hal-stm32f4-embedded-c` standalone, `README.md`), then on promotion: org repo `ws-base-libs/ws-hal-stm32f4-embedded-c` tagged `v0.1.0`, a pinned `deps.json` entry, synced into `$WS_ROOT/ws-libs/ws-hal-stm32f4-embedded-c/` via `$WS_ROOT/ws-tools/sync`, and a passing consumer test in the app repo. |
| Depends on | Stage 1.4 (scaffold closed: repo, CMake + toolchain file, `deps.json`, directory skeleton) and `ws-error-embedded-c` already promoted and synced in `$WS_ROOT/ws-libs/ws-error-embedded-c/`. |
| Stage context | Prefix `ws_`; public header `<ws/hal/stm32f4/gpio.h>`; CMake target `ws-hal-stm32f4-embedded-c`; header guard `WS_WS_HAL_STM32F4_GPIO_H`. GPIO is the first peripheral: it owns pin configuration (mode, pull, speed, alternate function) derived from `const` config tables — users state pins and modes, never registers. Clock enable for GPIO ports is this lib's own `rcc.h` dependency (Task 2.1.2); until `rcc.h` exists, `gpio.c` may contain one clearly-marked internal clock-enable helper that Task 2.1.2 replaces — never register access outside `src/`. Standalone HAL builds have zero dependency on the app repo's `deps.json`: CMSIS register headers and `ws-error-embedded-c` (`<ws/error/error.h>`) are located via `$WS_ROOT/ws-libs/` or a CMake cache variable (never vendored in-tree or reached via `../../../`). Switching between target `src/` and host `fake/` uses CMake option `WS_HAL_USE_FAKE` (`ON` in host presets, `OFF` in target presets). Errors are `WS_ERROR_TYPE` structs (`ws_gpio_error_t` with `code`, `severity`, static-string `message` and `source`). Test-only fake seams live in `fake/gpio_fake.h`, never in `include/ws/hal/stm32f4/gpio.h`. Warning flags (`-Wall -Wextra -Werror`) are `PRIVATE` to the lib's own targets so CMSIS/test deps are unaffected. All paths are relative to the relevant repo root (or `$WS_ROOT`). The lib is built and tested standalone in its own workshop repo outside the app repo and is never linked directly by the project; Task 2.1.5 promotes it at stage close, after which it is consumed via `deps.json` (linked from `$WS_ROOT/ws-libs/`) identically to any third-party lib. |
| Stage gate | 1. **Build:** standalone target build with the pinned toolchain (`WS_HAL_USE_FAKE=OFF`), `PRIVATE` `-Wall -Wextra -Werror`, Berkeley `text + data` flash / `data + bss` RAM size report clean. 2. **Unit tests:** standalone host CTest suite (`WS_HAL_USE_FAKE=ON`, `gpio_test` with explicit `TIMEOUT`) passes against `fake/` (init from config, write/read/toggle, invalid-pin rejection). 3. **Integration:** on-target smoke (where a board is attached) toggles a pin observed on a scope/logic analyzer, and after promotion (2.1.5) a stub consumer test in the app repo builds and passes against the synced `$WS_ROOT/ws-libs/` copy. 4. **User test:** user runs `scripts/test.sh host-debug` and the on-target smoke on hardware and confirms. |

**Task 2.1.1 — GPIO header + implementation + fake + tests** (extract, abridged)

| Field | Value |
|---|---|
| Task ID | 2.1.1 |
| Goal | Implement pin configuration and digital I/O for STM32F4 GPIO behind `<ws/hal/stm32f4/gpio.h>`. |
| Context | Task-specific slice (the stage brief carries the rest): types `ws_gpio_t` (port + pin handle), `ws_gpio_cfg_t` `const` config struct (`.mode`, `.pull`, `.speed`, `.af` — designated initializers), config tables named `k_<periph>_cfg`. Functions: `ws_gpio_error_t ws_gpio_init(ws_gpio_t *, const ws_gpio_cfg_t *)`, `ws_gpio_write`, `ws_gpio_read`, `ws_gpio_toggle`. Errors: `ws_gpio_err_t` with `WS_GPIO_OK = 0`, `WS_GPIO_BAD_PIN`, `WS_GPIO_BAD_CONFIG`; `WS_ERROR_TYPE` value `ws_gpio_error_t`; messages/sources are string literals in flash. The `fake/` mirror implements `<ws/hal/stm32f4/gpio.h>` when `WS_HAL_USE_FAKE=ON` and exposes test-only seams (pin-state inspection, injected read values) strictly in `fake/gpio_fake.h`. |
| Inputs | Stage 1.4 closed (scaffold exists; standalone `ws-hal-stm32f4-embedded-c` workshop repo initialized in the working area outside the app repo); `ws-error-embedded-c` synced in `$WS_ROOT/ws-libs/ws-error-embedded-c/`. |
| Outputs | `include/ws/hal/stm32f4/gpio.h`, `src/gpio.c`, `fake/gpio_fake.h`, `fake/gpio_fake.c`, `tests/gpio_test.c`, `examples/gpio_blink.c`, `CMakeLists.txt`, `README.md` (all inside the standalone `ws-hal-stm32f4-embedded-c` workshop repo). |
| Files touched | The eight files above (create). |
| Steps | 1. Create the canonical HAL repo layout (`include/ws/hal/stm32f4/`, `src/`, `src/details/`, `fake/`, `tests/`, `examples/`, `CMakeLists.txt`, `README.md`) inside the standalone `ws-hal-stm32f4-embedded-c` workshop repo. 2. Define `include/ws/hal/stm32f4/gpio.h` with named guard `WS_WS_HAL_STM32F4_GPIO_H`, `extern "C"` guards around declarations/prototypes (outside `#include`s), `ws_gpio_t`, `ws_gpio_cfg_t`, the four functions, and `ws_gpio_err_t` + `WS_ERROR_TYPE` value `ws_gpio_error_t`; doc comments on every public symbol. 3. Implement `src/gpio.c` against CMSIS register definitions supplied via `$WS_ROOT/ws-libs/` or a CMake cache variable — registers are touched only here. 4. Implement `fake/gpio_fake.c` (implementing `<ws/hal/stm32f4/gpio.h>`) and `fake/gpio_fake.h` (host-only test seams: pin-state table, injected read values). 5. Write `CMakeLists.txt` defining `WS_HAL_USE_FAKE`, switching `src/` vs. `fake/`, exposing target `ws-hal-stm32f4-embedded-c` with `PRIVATE` `-Wall -Wextra -Werror`, and registering CTest target `gpio_test` with an explicit `TIMEOUT` property. 6. Write `tests/gpio_test.c` exercising init-from-config, write/read/toggle on the fake, and `WS_GPIO_BAD_PIN` rejection, plus `README.md` (quick start, config reference fields, per-header API, quirks section) and `examples/gpio_blink.c`. 7. Build and test **standalone** in the workshop repo (host CTest preset with `WS_HAL_USE_FAKE=ON` + target cross-build preset with `WS_HAL_USE_FAKE=OFF` and size report). |
| Tests | `ctest --preset host-debug --output-on-failure` passes `gpio_test` within its `TIMEOUT`; standalone target build passes with size report and zero warnings. |
| Depends on | 1.4.2 (scaffold complete); `ws-error-embedded-c` promoted and synced. |
| Handoff note | Task 2.1.2 adds `rcc.h` and replaces the marked internal clock-enable helper in `src/gpio.c`; it modifies `src/gpio.c`, so 2.1.2 serialises after this task — never in parallel. At execution time this task writes its handoff file to `<app-repo>/tmp/handoff/2.1.1.md` (inside the **app repository's** `tmp/handoff/`, never inside the standalone workshop repo) with the actual API shape and the marked helper's location; 2.1.2's sub-agent reads it first. |

*(Note on brief self-sufficiency: per `base_tech_spec.md` §9, executor briefs carry no `§` spec pointers — every required rule is inlined into `Stage context`, `Context`, and `Steps`. Any spec traceability for planners lives in planning notes outside the executor brief.)*

**Tasks 2.1.2–2.1.5** follow the same template. 2.1.2 (`rcc.h`, clock enable and derived dividers from config frequencies) serialises after 2.1.1. 2.1.3 (pin-map board config consumption — additive new file) creates rather than grows. 2.1.4 writes the on-target smoke asset; gate execution belongs to the main agent. 2.1.5 is promotion: dispatch the dedicated version-control sub-agent (`base_tech_spec.md` §10) to push to `ws-base-libs/ws-hal-stm32f4-embedded-c` and tag `v0.1.0`, add the pinned `deps.json` entry, run `$WS_ROOT/ws-tools/sync` into `$WS_ROOT/ws-libs/`, and prove consumption with a stub consumer test under `tests/` in the app repo.

The example shows the family's rules working together: conflict avoidance (2.1.2 modifies 2.1.1's file ⇒ serial), additive over growth (2.1.3 is a new file), stage brief as system prompt, libs uniform to consumers (after 2.1.5 the HAL is just another `deps.json` entry hydrated into `$WS_ROOT/ws-libs/`), and self-contained briefs (the task inlines every name and rule it needs with zero `§` pointers).

## 14. Planning-Time Question Catalog

The ask-the-user centerpiece for this language layer: used during the questioning rounds for `project_understanding.md` (doc 2) whenever the project contains C firmware, so those rounds stay short — accept the recommended default, or override with a reason.

- **Targeted, not exhaustive** (`base_tech_spec.md` §2): Round 1 covers core toolchain, presets, and workspace choices (D1–D7); Round 2 closes discipline, testing, and surface choices (D8–D14) or lets them fall to their defaults.
- **Stack acceptance comes first** (`base_tech_spec.md` §2): the accepted Embedded C/CMake stack is the premise of every question here.
- **Unanswered items default to the recommendation and are flagged** `assumed default` in `project_understanding.md` — visible assumptions, never silent ones.

| ID | Question | Options (condensed) | Recommended default | Recorded in |
|---|---|---|---|---|
| D1 | C dialect | C17 / C17 + named C23 features | C17 everywhere; C23 features only when the pinned toolchain fully supports them and the choice is recorded | `project_understanding.md` — toolchain answers |
| D2 | Compiler pin | `arm-none-eabi-gcc` / `clang`; exact minimum version | One pinned compiler + minimum version per family, recorded and changed only deliberately | `project_understanding.md` — toolchain answers |
| D3 | Presets | `CMakePresets.json` with named host + target presets (per board where needed) / raw flags | Named presets for both host (with `testPresets` and `WS_HAL_USE_FAKE=ON`) and target (`WS_HAL_USE_FAKE=OFF`) as the sole configure/build/test vocabulary | `project_understanding.md` — toolchain answers |
| D4 | Build dirs | One dir per preset/board under `build/` / shared | `build/<preset>[-<board>]` | `project_understanding.md` — toolchain answers |
| D5 | Task scripts + workspace container | `scripts/` wrappers run through `ws-workspaces/<workspace>` (`$WS_ROOT/ws-workspaces/<workspace>/`, scanned during planning) / custom container / raw commands | Wrappers for build/test/flash/debug/monitor/lint/format running inside the matched `ws-workspaces/<workspace>` container; briefs and CI invoke only the scripts | `project_understanding.md` — toolchain answers + workspace answers |
| D6 | Size & stack budgets | Budgets enforced at gate 1 / report only | Budgets where the product has them (flash = `text + data`, RAM = `data + bss`, stack per context, with headroom); gate-1 enforced | `project_understanding.md` — toolchain answers |
| D7 | Host test build | Native build with fake HAL (default) / on-target only | Fake-HAL host build (`WS_HAL_USE_FAKE=ON`) as the default CI test tier; on-target for real errata and timing | `project_understanding.md` — toolchain answers (and `testing_spec.md`) |
| D8 | Static analysis | `clang-tidy` / `cppcheck` / both / none | One pinned linter invoked via `scripts/lint.sh`, warnings are gate-1 facts | `project_understanding.md` — toolchain answers |
| D9 | libc & heap policy | Freestanding only / freestanding + minimal libc (newlib-nano, picolibc) with zero-heap link fence / scoped per-target vendor-SDK heap exception (e.g. ESP-IDF Wi-Fi/lwIP/HTTP) | Freestanding + the smallest libc that covers recorded needs with `malloc` off (link-time fence) on targets we own end-to-end; where a target's mandatory vendor SDK allocates internally (`embedded_system_spec.md` §13.1), record a scoped per-target exception keeping project systems allocation-free in steady-state loops and monitoring minimum free heap at Gates 3–4 | `project_understanding.md` — toolchain answers |
| D10 | Warning policy | `-Wall -Wextra -Werror` `PRIVATE` on project targets (+ optional `-Wconversion`) / relaxed | `-Wall -Wextra -Werror` `PRIVATE` on all project targets (host and target), never leaked onto third-party libs | `project_understanding.md` — toolchain answers |
| D11 | `user_types.h` generation *(conditional — `embedded_system_spec.md`)* | Generated header (default) / fallback no-codegen | Generated header; no-codegen fallback is a deliberate, opt-in deviation from `base_tech_spec.md` §6 (small projects only — must be recorded with rationale in `project_understanding.md`) | `project_understanding.md` — toolchain answers |
| D12 | Code discipline profile | House rules only / recorded subset of a named standard (e.g. MISRA C subset) | House rules above; add a named subset only if the product's domain demands it | `project_understanding.md` — toolchain answers |
| D13 | README surface | Full canonical command set / minimal | Full canonical set (build, test, flash, monitor) used verbatim | `project_understanding.md` — toolchain answers |
| D14 | Unit-test framework & CTest policy | Unity / CppUTest / cmocka (via `deps.json` + `$WS_ROOT/ws-libs/`); default CTest timeout; host sanitizer presets | One pinned framework (e.g. Unity) via `deps.json` + `$WS_ROOT/ws-libs/` linked `PRIVATE` to host tests only, finite default CTest `TIMEOUT` (e.g. 30 s, tightened per test where appropriate), host `asan`/`ubsan` enabled in CI | `project_understanding.md` — toolchain answers (and `testing_spec.md`) |

## 15. Good vs Bad — Embedded C Reference

**Naming & Types (§4)** *(universal)*

| Good | Bad |
|---|---|
| `ws_sensor_error_t ws_sensor_read(ws_sensor_t *, ws_sample_t *)` | `int read(Sensor *, Sample *)` |
| `int32_t milli_c` with a documented unit (supports sub-zero °C) | `float temp` of unknown scale and rounding |
| `WS_SENSOR_TIMEOUT` in one code enum | magic integers returned as errors |
| designated initializers for config structs | positional initializers a field reorder silently breaks |

**Includes & Layers (§5)**

| Good | Bad |
|---|---|
| `#include <ws/hal/stm32f4/i2c.h>` — the public HAL header *(universal)* | `#include <ws/hal/stm32f4/i2c_impl.h>` from consumer code |
| register access in `ws-hal-*` sources only *(universal)* | `GPIOA->MODER = ...` in application code |
| a system includes another system's `*_types.h` only *(when paired with `embedded_system_spec.md`)* | a system includes another system's `*_system.h` |
| `app/main.c` includes `<user_api.h>` and calls `ws_app_start()` / `ws_app_step()` / `ws_app_run_scheduler()` *(when paired with `embedded_system_spec.md`)* | `main.c` includes system headers, `<FreeRTOS.h>`, or wires systems itself |

**Errors (§6)** *(universal)*

| Good | Bad |
|---|---|
| `WS_ERROR_TYPE` struct returned by value (`code`, `severity`, `message`, `source`); result via out-param | `bool` return, bare enum typedef, or error in a global |
| `message`/`source` are string literals in flash | message built on the stack and returned |
| caller branches on `WS_FAILED(err)` and routes | caller asserts or ignores the error |
| catalog entry: code, meaning, typical recovery | `WS_ERR_GENERIC` used from twelve call sites |

**Build & Test (§3, §11)** *(universal)*

| Good | Bad |
|---|---|
| one toolchain file per family; host + target presets in `CMakePresets.json`; `PRIVATE` `-Wall -Wextra -Werror` on project targets | flags sprinkled across scripts, README, and CMakeLists, or global `-Werror` breaking CMSIS/FreeRTOS |
| host CTest tests (`WS_HAL_USE_FAKE=ON`) with `TIMEOUT` against `fake/`; on-target for errata | every test needs a board, or tests can hang CI indefinitely |
| `deps.json` pins FreeRTOS, LVGL, FatFS, CMSIS, Unity, `ws-hal-*-embedded-c` and links from `$WS_ROOT/ws-libs/` | vendored source drops copied into the project tree with no pin |
| README shows the canonical scripts | README invents its own build one-liner |

---

## Amendments

| What broke | Why | Rule | Where |
|---|---|---|---|
| *(None recorded yet — failure-mode-first entries land here per `base_tech_spec.md` §14.)* | — | — | — |

## Change Log

| Change | Where |
|---|---|
| Initial version — Embedded C/CMake language layer: C17 freestanding discipline (§2), toolchain/presets/scripts/host-test build (§3), `ws_` prefix naming (§4), two-root include model (§5), heap-free error values via `WS_ERROR_TYPE` (§6), `ws_isystem_t` vtable contract (§7), four-artifact app layer with generated `user_types.h` (§8), wire-ready payloads with explicit codecs (§9), manifest/CMake consumption incl. CMSIS as dependency material (§10), base-lib and `ws-hal-*` layouts with per-peripheral headers and `fake/` seam (§11), project layout (§12), worked example (§13), planning question catalog D1–D13 (§14), Good vs Bad (§15) | all |
| Spec-audit cleanup: aligned base-lib naming (`ws-<name>-embedded-c`, `ws-hal-<family>-embedded-c`) and `$WS_ROOT/ws-libs/` linking (never copying into `third_party/` in repo tree) with `base_tech_spec.md` §3/§8 (§4, §5.1, §10, §11, §12, §13, §15); inlined self-contained `deps.json` schema removing dangling `system_architecture_spec.md §13.1` reference (§10.1); added `ws_severity_t` to `WS_ERROR_TYPE` and forbade bare-enum error typedefs across base libs (§6); resolved §5.2 vs §8.2 `app_api.c` HAL-include contradiction via `boards/<board>/board_init.c`; mandated host + target presets and Berkeley `text + data` flash calculation (§3, §14); aligned `ws_time_t` (`uint64_t`) callback contract (§9), multi-instance HAL handles and bounded polling timeouts (§11.1), and `hardware/wiring/pin_map.md` / `$WS_ROOT/ws-docs/` layout (§12); removed stray `cpp23_tech_spec.md` reference (§5.4) and added Amendments section per `base_tech_spec.md` §14 | §1, §3, §4, §5, §6, §8.2, §9, §10, §11, §12, §13, §14, §15, Amendments |
| Added mandatory pre-creation GitHub org (`gh repo list ws-base-libs`) + `$WS_ROOT/ws-libs/` reuse/extend check across both `-embedded-c`-suffixed and legacy un-suffixed repos (realizing `base_tech_spec.md` §8) | §11 |
| Reconciled with `base_tech_spec.md` and fixed Embedded C/CMake bugs: moved base-lib/HAL workshop out of the app repo (`libs/base/` removed from §11–§13); added `native_manifests` multi-language index coexistence in `deps.json` and resilient `search_paths` handling (§10); wired `ws-workspaces/<workspace>` into D5 (§3, §14); added §3.1 (target/visibility conventions + `PRIVATE`-scoped warnings so CMSIS/FreeRTOS/LVGL aren't broken), §3.2 (CTest integration & mandatory `TIMEOUT`), and D14 (unit-test framework & CTest policy); fixed desktop copy-paste runtime `.h` path in `ws_app_start()` / `ws_isystem_t::initialize` and added `_Noreturn` to `ws_app_panic` (§1, §7, §8.1–§8.3); fixed `generate_user_types.cmake` quoting, `MAKE_DIRECTORY`, `DEPENDS`, and `app_api` dependency (§8.5); enforced 4-root include isolation for `WS_USER_TYPE_HEADERS` (§5, §6, §8.5–§8.6), renamed `ws-time` → `ws-time-embedded-c` and added it to `deps.json` (§4, §8.6, §9, §10.1); declared §8.6/D11 no-codegen fallback an explicit opt-in deviation from `base_tech_spec.md` §6; fixed `ws_codec_err_t` C namespace collision in `sampling_types.h` (§9) and `int32_t milli_c` consistency (§15); scoped `src/details/systems/<name>/` per target (§5.3); removed `§` pointers from §13 Task 2.1.1 brief and clarified `<app-repo>/tmp/handoff/2.1.1.md` + `fake/gpio_fake.h`; added `docs/spec_selection.md` and aligned `docs/` numbering (§11, §12); normalized `base_tech_spec.md` / `embedded_system_spec.md` cross-references | Intro, §1–§15 |
| Resolved remaining alignment gaps, layering boundaries, and C/CMake/schema polish: added `target` (`const char *`) to §9 message headers; required matching by capability **and language** in §11's pre-creation org scan; aligned `$WS_ROOT` default resolution (`-DWS_ROOT` → `$ENV{WS_ROOT}` → `$HOME/ws`, explicit CI opt-in for build-dir fetch) in §10.2; separated universal vs. `embedded_system_spec.md`-conditional clauses across Intro, §1–§6, §12, §14 (D11 + targeted-rounds note), and §15; fixed §6 `ws_bus_publish` snippet to check return value and pass `sizeof(payload)`; pinned top-level `native_manifests` schema as `map<string, path>` in §10.1; standardized `WS_HAL_USE_FAKE` CMake switch in §11.1/§3/§13/§14; aligned §13 Stage gate to `base_tech_spec.md` §9's four gates, clarified standalone CMSIS resolution, and routed Task 2.1.5 push/tag through the dedicated version-control sub-agent | Intro, §1–§6, §9–§15 |
| Cross-spec alignment pass: broadened §1 `embedded_system_spec.md` ref to `§0–§1, §16–§17`; added `const` function-pointer dispatch tables (`k_<name>`) to §2 and §4 to fulfill `embedded_system_spec.md` §10; declared §6 `ws_severity_t` explicitly as a deliberate firmware extension to `base_tech_spec.md` §4; clarified §8.2 boot-abort wording (`InitFailed` including any invalid/non-whitelisted config value vs. optional hardware degradation); added phase-gate library lifecycle reviews to §11 and clarified macro-populated `k_<periph>_cfg` structs in §11.1; added `ws-error-embedded-c` prerequisite to §13 Stage 2.1 / Task 2.1.1; aligned §14 D7 `Recorded in` with D14 | §1, §2, §4, §6, §8.2, §11, §11.1, §13, §14 |
| Synced with `embedded_system_spec.md` & `embedded_cpp20_tech_spec.md`: added `_Noreturn void ws_app_run_scheduler(void)` to `user_api.h` so bare-metal RTOS `app/main.c` never includes `<FreeRTOS.h>` (§8.1–§8.3, §8.6, §15); added vendor-managed RTOS (`app_main`) as the third entry-point shape (§8.3); allowed `ws_board` (`boards/<board>/board_init.c`) to include board/firmware clock & pin config headers (§5.2); updated `ws_isystem_t::initialize` to take bounded `(const uint8_t *user_overrides, size_t user_overrides_len)` (§1, §7, §8.2) and clarified any non-`OK` return from `initialize()` or `start()` aborts boot (§8.2); split §9 headers into Stage 1–2 in-image vs. Stage 3–4 wire-link framing (numeric IDs / length-prefixed UTF-8 + COBS/CRC) | §1, §5.2, §7, §8.1–§8.3, §8.6, §9, §15 |
| Added Option A C++20 readiness rule in §11.1 (and §13 Task 2.1.1): public C17 HAL headers wrap declarations/prototypes (outside `#include` directives) in `#ifdef __cplusplus extern "C"` guards | §11.1, §13 |
| Synced §2 and §14 (D9) heap policy with `embedded_system_spec.md` §13.1 and `embedded_cpp20_tech_spec.md` D9: added scoped per-target vendor-SDK heap exception (e.g. pure-C17 ESP-IDF Wi-Fi/lwIP/HTTP) keeping project systems allocation-free in steady-state loops with Gates 3–4 minimum free heap monitoring | §2, §14 (D9) |
