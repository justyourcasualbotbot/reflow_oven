# ws-hal-stm32f7-embedded-c

The family's HAL base library for the STM32F7 family — **workshop copy** (not
yet promoted; the project's build never consumes `libs/base/`). This deliverable
covers `rcc` (clocks), `gpio` (pins), `timebase` (microseconds since boot +
delays), and `uart` (the write-oriented console seam); later peripherals
(`spi`, `timer`, ...) follow the same pattern.

**The rule:** this library is the ONLY place register access is allowed.
Systems see *config → init → interface*: users state pins and frequencies in
`const` config tables (`k_<periph>_cfg`), never registers; clock trees,
dividers, and pin muxing are **config inputs the library derives**. It consumes
CMSIS register definitions (`stm32f746xx.h` + ARM CMSIS_6 core headers) and
nothing else from ST — no vendor HAL/LL.

> **VERIFY note:** the register/clock values are written against STM32F746 CMSIS
> headers; the memory map and clock-tree specifics get checked against the
> datasheet (in the shared docs store) during the pin-map verification task.

Errors are typed values (`ws_rcc_error_t`, `ws_gpio_error_t`,
`ws_timebase_error_t`, `ws_uart_error_t`; `WS_*_OK = 0`, specific non-zero
codes). Messages come from `ws_*_error_message()` and are
static string literals — never copied, never heap.

## Quick start — config → init → interface

```c
#include <ws/hal/stm32f7/gpio.h>   /* gpio.h includes rcc.h itself — no setup before use */

/* 1. CONFIG — frequencies and pins as const tables, designated initializers. */
static const ws_rcc_cfg_t k_rcc_cfg = {
    .sysclk_hz = 216000000u,
    .apb1_hz   =  54000000u,
    .apb2_hz   = 108000000u,
};

static const ws_gpio_cfg_t k_gpio_led_cfg = {
    .mode  = WS_GPIO_MODE_OUTPUT_PP,
    .pull  = WS_GPIO_PULL_NONE,
    .speed = WS_GPIO_SPEED_LOW,
    .af    = 0,
};

/* 2. INIT — the library derives prescalers and pin muxing. */
void app_main(void)
{
    if (ws_rcc_init(&k_rcc_cfg) != WS_RCC_OK) {
        return; /* ws_rcc_error_message(err) has the details */
    }
    ws_gpio_t led = { .port = WS_GPIO_PORT_A, .pin = 5 };
    if (ws_gpio_init(&led, &k_gpio_led_cfg) != WS_GPIO_OK) {
        return;
    }

    /* 3. INTERFACE — no registers anywhere below the HAL. */
    ws_gpio_write(&led, true);
    ws_gpio_toggle(&led);
    bool level = false;
    (void)ws_gpio_read(&led, &level);
}
```

```c
#include <ws/hal/stm32f7/timebase.h>
#include <ws/hal/stm32f7/uart.h>   /* uart.h includes gpio.h itself */

/* 1. CONFIG — the CPU clock and the console as const tables. */
static const ws_timebase_cfg_t k_timebase_cfg = {
    .sysclk_hz = 216000000u,
};

static const ws_uart_cfg_t k_uart_cfg = {
    .baud   = 115200u,
    .tx_pin = { .port = WS_GPIO_PORT_A, .pin = 9 },   /* USART1 TX */
    .rx_pin = { .port = WS_GPIO_PORT_B, .pin = 7 },   /* USART1 RX */
    .af     = 7,
};

/* 2. INIT — the library derives SysTick and the baud divider + pin mux. */
void console_hello(void)
{
    if (ws_timebase_init(&k_timebase_cfg) != WS_TIMEBASE_OK) {
        return;
    }
    if (ws_uart_init(&k_uart_cfg) != WS_UART_OK) {
        return;
    }

    /* 3. INTERFACE — the write surface the printf/str seam will sit on. */
    (void)ws_uart_write_str("reflow_oven: hello world\n");
    ws_time_delay_ms(100);          /* microseconds since boot: ws_time_us() */
    uint8_t b;
    if (ws_uart_read_byte(&b)) {    /* non-blocking; false when no data */
        (void)b;
    }
}
```

## API reference

### `<ws/hal/stm32f7/rcc.h>` — clocks (dependency of every peripheral)

| Symbol | Kind | Meaning |
|---|---|---|
| `ws_rcc_err_t` | enum | `WS_RCC_OK = 0`, `WS_RCC_BAD_FREQ`, `WS_RCC_BAD_PORT` |
| `ws_rcc_error_t` | typedef | the error-value type (alias of `ws_rcc_err_t`) |
| `ws_gpio_port_t` | enum | `WS_GPIO_PORT_A` .. `WS_GPIO_PORT_K` (+ `WS_GPIO_PORT_COUNT`) |
| `ws_rcc_cfg_t` | struct | `.sysclk_hz`, `.apb1_hz`, `.apb2_hz` (config inputs) |
| `ws_rcc_init(const ws_rcc_cfg_t *)` | fn | validate + derive + program bus prescalers |
| `ws_rcc_enable_gpio_port(ws_gpio_port_t)` | fn | AHB1 GPIO clock enable; idempotent; used by `gpio_init` |
| `ws_rcc_error_message(ws_rcc_error_t)` | fn | static string literal for an error value |

### `<ws/hal/stm32f7/gpio.h>` — pins (includes `rcc.h` itself)

| Symbol | Kind | Meaning |
|---|---|---|
| `ws_gpio_err_t` | enum | `WS_GPIO_OK = 0`, `WS_GPIO_BAD_PIN`, `WS_GPIO_BAD_CONFIG` |
| `ws_gpio_error_t` | typedef | the error-value type (alias of `ws_gpio_err_t`) |
| `ws_gpio_t` | struct | pin handle: `.port` (`ws_gpio_port_t`) + `.pin` (0..15) |
| `ws_gpio_mode_t` | enum | `INPUT`, `OUTPUT_PP`, `OUTPUT_OD`, `ALTERNATE`, `ANALOG` |
| `ws_gpio_pull_t` | enum | `NONE`, `UP`, `DOWN` |
| `ws_gpio_speed_t` | enum | `LOW`, `MEDIUM`, `HIGH`, `VERY_HIGH` |
| `ws_gpio_cfg_t` | struct | `.mode`, `.pull`, `.speed`, `.af` (0..15) |
| `ws_gpio_init(ws_gpio_t *, const ws_gpio_cfg_t *)` | fn | validate fully, enable port clock, derive pin mux |
| `ws_gpio_write(ws_gpio_t *, bool)` | fn | drive level (atomic set/reset via BSRR on target) |
| `ws_gpio_read(const ws_gpio_t *, bool *out)` | fn | sample input level |
| `ws_gpio_toggle(ws_gpio_t *)` | fn | flip driven level |
| `ws_gpio_error_message(ws_gpio_error_t)` | fn | static string literal for an error value |

**Validation contract (both backends):** invalid pin/config is rejected loudly
and **never half-configures** — `ws_gpio_init` validates handle and config
completely before touching anything; on error nothing is written. `pin > 15`
(e.g. 16+) or an out-of-range port is `WS_GPIO_BAD_PIN`; a NULL cfg/out, an
enum value out of range, or `af > 15` is `WS_GPIO_BAD_CONFIG`. `af` is applied
only in `WS_GPIO_MODE_ALTERNATE` mode (validated always).

## Config reference

`ws_rcc_cfg_t` — target **CONFIG FREQUENCIES** only (never dividers/registers):

| Field | Unit | Constraint (provisional — see VERIFY note) |
|---|---|---|
| `sysclk_hz` | Hz | 0 < f ≤ 216 MHz (SYSCLK; HCLK assumed = SYSCLK) |
| `apb1_hz` | Hz | 0 < f ≤ 54 MHz; must equal `sysclk_hz / {1,2,4,8,16}` exactly |
| `apb2_hz` | Hz | 0 < f ≤ 108 MHz; must equal `sysclk_hz / {1,2,4,8,16}` exactly |

Anything else is `WS_RCC_BAD_FREQ` (zero, over-limit, or underivable ratio).
Example derivation: 216 / 54 / 108 MHz → APB1 prescaler /4, APB2 /2.

`ws_gpio_cfg_t` — what the pin should be, not how:

| Field | Values | Derived to (target) |
|---|---|---|
| `mode` | `ws_gpio_mode_t` | MODER + OTYPER |
| `pull` | `ws_gpio_pull_t` | PUPDR |
| `speed` | `ws_gpio_speed_t` | OSPEEDR |
| `af` | 0..15 | AFR nibble (only in `ALTERNATE` mode) |

## Build & test (standalone)

Host build (fakes + tests, zero external dependencies):

```sh
cmake -S . -B build
cmake --build build
ctest --test-dir build --output-on-failure
```

External include check (the public include path works on its own):

```sh
echo '#include <ws/hal/stm32f7/gpio.h>' | cc -std=c17 -Wall -Wextra -Werror -I include -x c -c - -o /dev/null
```

**Optional target cross-check:** when `arm-none-eabi-gcc` is on PATH **and** the
CMSIS headers are locatable (auto-probed from `../../../third_party/`, or passed
via `-DCMSIS_INCLUDE_DIRS="<cmsis_device_f7/Include>;<CMSIS_6/CMSIS/Core/Include>"`),
the build also compiles `src/*.c` for Cortex-M7 (target
`ws-hal-stm32f7-cross-check`, part of the default build). Otherwise configure
prints a clear `target cross-check SKIPPED ...` status and the host build +
tests are unaffected. Target-consumer builds use
`-DWS_HAL_STM32F7_USE_FAKE=OFF` plus `CMSIS_INCLUDE_DIRS` to build the register
implementation as the `ws-hal-stm32f7-embedded-c` library.

## Test seams (host fake only)

Built when `WS_HAL_STM32F7_HOST_FAKE` is defined (the fake library target sets
it publicly). Declared in the public headers inside that guard — single source
of truth; target builds never see them.

| Seam | Purpose |
|---|---|
| `ws_gpio_fake_reset()` / `ws_rcc_fake_reset()` | clear all fake state between tests |
| `ws_gpio_fake_get_pin_state(port, pin, out)` | inspect mode/pull/speed/af/level/configured |
| `ws_gpio_fake_inject_read(port, pin, level)` | steer what `ws_gpio_read` returns |
| `ws_rcc_fake_port_enabled(port)` | port clock-enable state |
| `ws_rcc_fake_port_enable_count(port)` | enable call count (idempotence probe) |
| `ws_rcc_fake_get_state(out)` | derived sysclk/apb freqs + prescalers |

## examples/ note

The layout reserves `examples/` (one per peripheral) for the promotion gate.
Until then the Quick start above is the interim `rcc` + `gpio` example; runnable
examples land with the promotion task (`examples/gpio_blink.c`, `examples/rcc_clocks.c`).

## Quirks

- **Registers only in `src/`** — `src/rcc.c` and `src/gpio.c` are the only files
  that include the CMSIS device header or touch registers; `gpio.c` enables its
  port clock through `rcc.h` (no ad-hoc register pokes, no duplicated clock
  enable). Nothing else may reach registers, ever.
- **Fakes mirror the API + seams** — `fake/*_fake.c` implement the identical
  public API on the host (no registers) and expose the inspection/injection
  seams above. Validation and derivation are duplicated from `src/` with
  "keep in sync" markers — the fake must accept exactly what the target
  accepts.
- **Clock derivation assumptions** (provisional — VERIFY note above): HCLK =
  SYSCLK (AHB prescaler /1); APB1/APB2 prescalers limited to {1,2,4,8,16};
  frequency caps 216 / 54 / 108 MHz. `ws_rcc_init` programs the bus prescalers
  only — PLL/oscillator source selection stays with the project's board bring-up.
- **Dependency includes are the header's business** — `gpio.h` includes
  `rcc.h`, and `ws_gpio_init()` enables the port clock itself; users never do
  setup before use.
- **Port enum lives in `rcc.h`** — `ws_gpio_port_t` belongs to the clock-enable
  dependency, and `gpio.h` includes `rcc.h`, so users see one consistent type.
- **No use-before-init tracking** — call `ws_gpio_init()` before the interface;
  the library does not keep per-pin init flags on target (the fake's
  `configured` bit is inspection-only).
- **`ws_gpio_t` is a plain handle** (port + pin), cheap to build in
  `main`-adjacent config code; it stays valid across calls and is not owned by
  the library.
