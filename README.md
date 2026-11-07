# reflow_oven

STM32F746G-DISCO reflow-oven controller (Embedded C, CMake).

Status: **repository scaffold** (task P0.S2.T1). The skeleton builds a
hello-world for the host (native) and is fully configured for the target
(`arm-none-eabi`); application logic lands in the following tasks.

Family rules enforced on every build: **C17**, **`-Wall -Wextra -Werror`**.

## Layout

| Path | Purpose |
| --- | --- |
| `app/main.c` | User entry (thin `main`, calls `app_main()`) |
| `src/app/app_main.c` | Hidden application implementation (hello-world) |
| `src/systems/`, `src/details/` | Systems layer / internals (empty, coming tasks) |
| `include/user/user_types.h` | Minimal placeholder; generated later per spec §8.5 |
| `config/firmware/app_cfg.h` | Firmware configuration stub |
| `boards/stm32f746g_disco/` | Linker script + `memory_map.h` (PROVISIONAL values, see below) |
| `tests/smoke_test.c` | Plain-C smoke test (Unity arrives later) |
| `cmake/` | Toolchains, dependency manifest handling, codegen placeholder |
| `deps.json` + `schemas/deps.schema.json` | Dependency manifest + its schema |
| `third_party/` | Fetched dependencies (git-ignored content, `deps.json` is the source of truth) |

Include roots: `include/user`, `config/firmware`, `boards/stm32f746g_disco`
(flat spellings: `#include "user_types.h"`, `#include "app_cfg.h"`,
`#include "memory_map.h"`).

## Canonical commands

These scripts arrive in the **next task**; until then use the plain CMake
equivalents below. Canonical surface (documented verbatim, kept stable):

```sh
scripts/build.sh <debug|release>
scripts/test.sh
scripts/flash.sh
scripts/monitor.sh
scripts/lint.sh
scripts/format.sh
```

### Plain CMake equivalents (used until the scripts exist)

Host build — both presets (`build/debug`, `build/release`):

```sh
cmake --preset debug
cmake --build --preset debug

cmake --preset release
cmake --build --preset release
```

Run the tests (smoke test via CTest):

```sh
ctest --preset debug        # or: ctest --test-dir build/debug --output-on-failure
ctest --preset release
```

Target build (`arm-none-eabi`) and size report:

```sh
cmake -S . -B build/target -DCMAKE_TOOLCHAIN_FILE=cmake/toolchain-arm-none-eabi.cmake -DCMAKE_BUILD_TYPE=Release
cmake --build build/target
cmake --build build/target --target size-report
```

Validate the dependency manifest standalone (also runs automatically at every
configure):

```sh
cmake -P cmake/Dependencies.cmake
```

## Dependency manifest (`deps.json`)

`deps.json` is strict JSON validated against `schemas/deps.schema.json`
(structural validation runs in `cmake/Dependencies.cmake` at configure time and
fails fast naming the offending field; a `cmake -P` mode exists for tooling).
Shape:

- `third_party.dir` — where third-party sources are obtained (`third_party/`)
- `third_party.search_paths` — extra search paths (may be empty)
- `third_party.external_libs` / `downloaded_libs` — entries with
  `type` ∈ `submodule | git | fetchcontent`; `git`/`fetchcontent` require
  `url` and exactly one of `ref`/`tag` (pinned); `submodule` requires `path`
  (cross-checked against `.gitmodules`)
- `third_party.system_packages` — `find_package` entries with optional
  `version`, `components`, and `fallback` (a pinned `git`/`fetchcontent`
  entry used when `find_package` fails)

Obtaining, per type (`cmake/Dependencies.cmake`):

- `git` / `fetchcontent` → `FetchContent_Declare` + `FetchContent_MakeAvailable`
  at the pinned ref/tag, into `third_party/`
- `submodule` → `add_subdirectory` with `.gitmodules` cross-check
- `system_packages` → `find_package`, falling back to the pinned fetch

Pinned third-party libraries (pre-verified):

| Library | Ref | Use |
| --- | --- | --- |
| `CMSIS_6` (`ARM-software/CMSIS_6`) | `v6.4.0` | CMSIS core headers (Cortex-M7) |
| `cmsis_device_f7` (`STMicroelectronics/cmsis_device_f7`) | `v1.2.10` | Device headers, `startup_stm32f7xx.s`, `system_stm32f7xx.c` |

The target build links `startup_stm32f7xx.s` and `system_stm32f7xx.c`
**directly from the fetched `cmsis_device_f7` tree** — they are never copied
into this repository.

## Size report

`size-report` is a build target over the target ELF
(`arm-none-eabi-size`, berkeley + sysv formats):

```sh
cmake --build build/target --target size-report
```

Reading it: **flash = text + data** (`.data` is stored in flash and copied to
RAM at boot), **RAM = data + bss** (plus heap/stack reserved by
`_Min_Heap_Size`/`_Min_Stack_Size` in the linker script). The link step also
prints `--print-memory-usage` and writes `build/<config>/reflow_app.map`.
On host builds `size-report` prints a note (the host binary has no flash/RAM
footprint).

## Target / board notes

- Toolchain: `cmake/toolchain-arm-none-eabi.cmake` — `arm-none-eabi-gcc`,
  Cortex-M7 + FPU flags (`-mcpu=cortex-m7 -mthumb -mfpu=fpv5-d16
  -mfloat-abi=hard`). Host toolchain: `cmake/toolchain-host.cmake`.
- `boards/stm32f746g_disco/` carries a minimal linker script and
  `memory_map.h`. The memory values are **PROVISIONAL** (marked `VERIFY` in
  both files — checked against the datasheet in a later task):
  FLASH 1 MB @ `0x08000000`, DTCM 64 KB @ `0x20000000`, SRAM1 240 KB @
  `0x20010000`.
- On-target console output is stubbed for now (`app_main()` prints on the
  host; a UART console lands in a later task).

## Presets

`CMakePresets.json` defines `debug` and `release` (host builds, Ninja, build
dirs `build/debug` / `build/release`, compile commands exported for tooling),
with matching build and test presets.
