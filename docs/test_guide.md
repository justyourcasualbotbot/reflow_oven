# test_guide.md — Human Verification & Simulation Guide (`reflow_oven`)

**Audience:** the lead at the bench / terminal (never CI). This standing companion to `docs/testing_spec.md` explains how to **see** the system behave, verify wording and recovery with human eyes, and deliberately try to break it — first in the **host simulator**, then on real hardware.

---

## Running the Test Suites

| Command | Purpose |
|---|---|
| `scripts/test.sh` | Automated host tier: Unity suites (`host-debug`, `host-release`) + standalone base-lib tests. |
| `scripts/test.sh --sim` | **Interactive host simulator (`reflow_sim`)** — live REPL over the real Phase 0 stack + fake STM32F746 HAL. |
| `scripts/test.sh --sim-demo` | **Guided host simulation walkthrough** — prints all 6 observable scenarios end-to-end. |
| `scripts/test.sh --on-target` | Probes ST-Link via OpenOCD and flashes `target-debug` when a board is attached. |

---

## Phase 0 — Simulated Pre-Bench Verification (Run BEFORE Flashing)

Run `scripts/test.sh --sim` (interactive) or `scripts/test.sh --sim-demo` (full guided trace). Do **not** look for "PASS" — read the live outputs and judge whether a human operator could understand every state, message, error, and recovery step.

### S0-SIM-1: Cold Boot, Clock Tree & Console Wording
- **How to run:** Start `scripts/test.sh --sim` (auto-boots) or type `boot`, then `state`.
- **What to expect:**
  - Live console emits `reflow_oven: hello world`.
  - Simulated STM32F746 RCC shows: `HSE: 25.0 MHz (active oscillator bypass / UM1907 X2)`, `PLL: M=25 N=432 P=2 -> SYSCLK=216.0 MHz`, `APB1=54.0 MHz (/4)`, `APB1_TIM2=108.0 MHz`, `APB2=108.0 MHz (/2)`, `7 wait states`, `Over-Drive=ON`.
  - VCP pins show `PA9(TX)=ALT_FN AF7 NONE` and `PB7(RX)=ALT_FN AF7 PULL_UP`.
- **How to break it:** Run `fault bad_clock` (requests 250 MHz > 216 MHz).
  - Verify the error clearly says `[FATAL] code=WS_RCC_BAD_FREQ source=ws_rcc.init` with `"clock frequency out of STM32F746 limits"`, and active `SYSCLK` stays safely at `216.0 MHz`.

### S0-SIM-2: Bus Message Routing & Command Isolation
- **How to run:**
  1. `pub TemperatureSampled 185.4C`
  2. `pub RunStateChanged SOAK`
  3. `cmd StartRun profile=PbFree`
  4. `recv all`
- **What to expect:**
  - `TemperatureSampled` lands in `control`, `logger` (wildcard), and `display`.
  - `RunStateChanged` lands ONLY in `logger` and `display` (`control` ignores it).
  - `StartRun` carries a non-zero `cid=1` and lands **exclusively** in `control` — it does **not** leak into the `logger` wildcard event queue or `display`.
- **How to break it:** Run `fault dup_cmd`.
  - Verify registering a second handler for `StartRun` fails loud (`WS_BUS_DUPLICATE_HANDLER`) without displacing `control`.

### S0-SIM-3: ISR Deferral & Promotion
- **How to run:**
  1. `isr FaultRaised THERMOCOUPLE_OPEN`
  2. `state` (observe `Deferred = YES (ISR)`)
  3. `recv control`
  4. `dispatch`
  5. `recv control`
- **What to expect:**
  - Before `dispatch`, `recv control` refuses to hand out the deferred slot (`WS_BUS_EMPTY: oldest message still ISR-deferred`).
  - After `dispatch`, `FaultRaised` becomes immediately readable with its original ISR timestamp intact.

### S0-SIM-4: Overflow Policy Behavior Under Flood
- **How to run:** Type `overflow` (floods 5 `TemperatureSampled` events without draining).
- **What to expect:**
  - `control` (depth 3, `DROP_OLDEST`): keeps `#3, #4, #5` (always freshest samples).
  - `display` (depth 2, `DROP_NEWEST`): keeps `#1, #2` (drops `#3..#5` silently).
  - `logger` (depth 4, `REJECT`): keeps `#1..#4` and fails loud on `#5` with `WS_BUS_REJECTED` (`"queue full (WS_OVERFLOW_REJECT)"`).

### S0-SIM-5: 64-bit TIM2 Monotonic Rollover (> 71.5 Minutes)
- **How to run:** Type `warp32`, then `recv control`.
- **What to expect:**
  - First event timestamp is `4294962295 us` (below `2^32`); second event 10 ms later is `4294972295 us` (cleanly above `2^32` with no wrap-back to zero).

### S0-SIM-6: Error Clarity & Recovery Drills (UART / App / Panic)
- **How to run & break it:**
  1. `fault uart_stall` → verify `WS_BOARD_CONSOLE_WRITE_FAILED` (`DEGRADED`) returns cleanly after exactly `100 ms` simulated time (no hang), then run `recover uart_stall` and confirm `"console recovered"` prints on USART1.
  2. `fault uart_ore` → verify Read #1 reports `WS_UART_OVERRUN` (`DEGRADED`, ORE cleared), and Reads #2 & #3 still receive `'O'` and `'K'` (RX did **not** wedge).
  3. `fault uart_rx_err` → verify Read #1 reports `WS_UART_RX_ERROR` (corrupted byte discarded) and Read #2 delivers `'A'`.
  4. `fault double_start` and `fault bad_start` → verify human-readable app errors (`WS_APP_ALREADY_RUNNING`, `WS_APP_CONFIG_NOT_FOUND`).
  5. `fault panic` → verify console prints `PANIC: thermal runaway drill` and `running=NO`, then `recover app` restarts cleanly.
- **Pass criteria:** Every error names **what failed**, **severity**, and **where it came from**, and every recovery restores normal operation with zero restart artifacts.

---

## Phase 0 — Bench Verification (Run AFTER Simulation Passes)

### P0-BENCH-1: Hello World over ST-Link VCP
- **How to run:**
  1. Connect STM32F746G-DISCO via ST-Link USB.
  2. Run `scripts/build.sh target-debug && scripts/flash.sh target-debug`.
  3. Run `scripts/monitor.sh` (115200 8N1 on `/dev/ttyACM0`).
  4. Press the black RESET button on the board.
- **What to expect:** `reflow_oven: hello world` prints cleanly once per reset with no garbled characters (confirming 25 MHz HSE bypass → 216 MHz PLL → 108 MHz APB2 → exact 115200 BRR).
- **How to break it:** Press RESET repeatedly during output and disconnect/reconnect the USB terminal; output resumes cleanly on the next reset with no stuck boot state.
