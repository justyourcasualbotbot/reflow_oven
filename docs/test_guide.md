# test_guide.md — Human Verification & Simulation Guide (`reflow_oven`)

**Audience:** the lead at the bench / terminal (never CI). This standing companion to `docs/testing_spec.md` explains how to **see** the system behave, verify wording and recovery with human eyes, and deliberately try to break it — first in the **host simulator**, then on real hardware.

---

## Running the Test Suites

| Command | Purpose |
|---|---|
| `scripts/test.sh` | Automated host tier: Unity suites (`host-debug`, `host-release`, `host-disco-debug`, and `host-asan` with memory-error checks). |
| `scripts/test.sh --sim` | **Interactive host simulator (`reflow_sim`)** — live REPL over the real Phase 0 stack + fake STM32F746 HAL. |
| `scripts/test.sh --sim-demo` | **Guided host simulation walkthrough** — prints all 7 observable scenarios end-to-end. |
| `scripts/test.sh --sim-run [args]` | **Reflow run on a simulated oven** — the real application, printed as a live curve (S3-SIM-1). |
| `scripts/test.sh --sim-ui [args]` | **Browser simulator** — the real application on a simulated oven, with controls and fault injection (S3-SIM-2). `--board` shows the real board instead, view only; `--board --control` also commands it (S3-HW-5). |
| `scripts/test.sh --link [--view]` | **Real board from the terminal** — watches it and sends commands over the host link (S3-HW-5). `StartRun` switches the heater output on. |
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
  4. `fault double_start` → verify the human-readable app error (`WS_APP_ALREADY_RUNNING`).
  5. `fault panic` → verify the console prints `PANIC: thermal runaway drill` and `stopped with an error: YES`, then `recover app` restarts cleanly.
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

---

## Phase 2 — Sensing & Safety Simulation (Run BEFORE Bench Bring-Up)

Run `scripts/test.sh --sim-demo` (Scenario 7) or interactive `scripts/test.sh --sim` (type `p2demo`, or use `sensor`, `heater`, `clear_fault`, `reset_fault`).

### S2-SIM-1: F1 Open / Short / Noise Thermocouple Trip & Clear Semantics
- **How to run:**
  1. `sensor 25.0` then `heater on` → confirm `PI2_SSR=ON`, `output_allowed=YES`.
  2. `sensor open` (or `sensor short_gnd`, `sensor short_vcc`, `sensor noise`, `sensor spi_err`).
- **What to expect:** `TemperatureSampled` reports non-zero fault validity; `FaultRaised` fires with `SENSOR_OPEN` (or matching F1 code); `PI2_SSR` drops immediately to `OFF` and `output_allowed=NO`.
- **How to break it:** Run `clear_fault` while the sensor is still open → verify fault stays active and `FaultCleared` is **not** emitted. Then run `sensor 25.5` followed by `clear_fault` → verify `FaultCleared` fires with correlation ID and `output_allowed=YES`.

### S2-SIM-2: F2 Sensor Staleness Watchdog
- **How to run:** `heater on`, then `tick 1000` (advances clock 1 s without sampling), then trigger a safety step (`p2demo` exercises this automatically).
- **What to expect:** `FaultRaised(SENSOR_STALE)` fires and `PI2_SSR` forces `OFF`.
- **How to break it:** `clear_fault` stays refused until a fresh valid `sensor <temp>` arrives.

### S2-SIM-3: F3 Thermal Runaway Slope & Explicit Reset
- **How to run:** `heater on`, `sensor 50.0`, `tick 900`, `sensor 56.0` (+6.0 °C in 1.0 s = 360 °C/min > 240 °C/min limit).
- **What to expect:** `FaultRaised(RUNAWAY_DETECTED, requires_reset=YES, detail=36000)` fires and `PI2_SSR` forces `OFF`.
- **How to break it:** Run `clear_fault` → **refused** (latched runaway cannot be cleared with a normal acknowledge). Run `reset_fault` → `FaultCleared(RUNAWAY_DETECTED)` fires with `actor_role=2` (Admin) and restores `output_allowed=YES`.

### S2-SIM-4: F4 Overtemp & F5 Control-Loop Stall (`OUTPUT_TIMEOUT`)
- **How to run:**
  - F4: `heater on`, `sensor 285.0` (> 280.0 °C limit) → `OVERTEMP`, `PI2_SSR=OFF`.
  - F5: `heater on`, keep feeding `sensor 120.0` every 500 ms for 5 s without refreshing `heater on` → `OUTPUT_TIMEOUT`, `PI2_SSR=OFF`.
- **How to break it:** For F4, attempt `clear_fault` while still > 280 °C → refused until `sensor 240.0` arrives.

---

## Phase 2 — Bench Verification (Gate-4 Checklist Row #1 — Run AFTER P1.S2.T1 Wiring Passes)

Full step-by-step measurement table lives in `hardware/notes/bringup_sensing.md`.

### P2-BENCH-1: Live Room Temperature & Warm Response (`P2.S2.T3`)
- **How to run:**
  1. Ensure `P1.S2.T1` breadboard wiring checks pass (3.3 V MAX31855 rail verified, never 5 V!).
  2. Flash firmware: `scripts/build.sh target-debug && scripts/flash.sh target-debug`.
  3. Open console: `scripts/monitor.sh` (115200 8N1).
  4. Observe `sensing: t=... tc=...C cjc=...C state=VALID faults=0x0000 ssr=OFF` at 1 Hz.
  5. Pinch the K-type probe tip between thumb and forefinger for 10–15 s.
- **What to expect:** Room-temperature reading matches ambient within ±3 °C (`state=VALID`, `faults=0x0000`), and touching the tip visibly raises `tc=` toward ~30–35 °C within seconds.

### P2-BENCH-2: Open-Thermocouple Fault Trip & SSR Hold-Off (`P2.S3.T2` & Gate-4 Row #1)
- **How to break it:** While monitoring `scripts/monitor.sh` (with multimeter on `PI2` / `CN7.1`), disconnect one K-type lead from the MAX31855 screw terminal.
- **What to expect:** Internally `safety_monitor` trips and holds `PI2` LOW within 100 ms; within 1 s (1 Hz VCP cadence), `state=OPEN` and `faults=0x0002` (`SENSOR_OPEN`, or **`0x0022`** once open `>= 1 s` as F2 `SENSOR_STALE` `0x0020` also latches) appear on VCP, `ssr=OFF`, and `PI2` measures `0.0 V`. Reconnecting the thermocouple restores `state=VALID` while the fault bitmask remains latched until cleared/reset. Contact bounce during the reconnect may add `SENSOR_NOISE` (`0x002A`).

---

## Phase 3 — Heater Safety Interlock (`P3.S1.T2`)

### S3-HW-1: Watchdog & CPU Fault Drill (SELV bench only)

**Never run this with mains connected.** It turns the SSR output ON on purpose, then breaks the firmware.

- **Setup:** breadboard Stages 1–4 on `NUCLEO-F767ZI`, SSR AC terminals `1`/`2` bare, `D1` visible.
- **How to run:**
  1. `scripts/build.sh target-drill`, then `scripts/flash.sh target-drill`.
  2. Start `scripts/monitor.sh`, then press the black RESET button.
- **What to expect** (about 12 seconds, no input needed):
  1. `drill 1/2: SSR ON, firmware hang in 3 s`: `D1` lights. After 3 s the firmware hangs, and `D1` goes OFF within 2 s.
  2. `last reset: WATCHDOG (firmware hung)`, then `drill 2/2: SSR ON, CPU fault in 3 s`: `D1` lights again, then goes OFF as soon as the fault hits.
  3. `last reset: software reset (CPU fault or debugger)`, then `DRILL COMPLETE`. Normal sensing starts.
- **Fails if:** `D1` stays lit for more than 2 s after a hang, or the log stops without a new `last reset` line. Unplug and report it.
- **Afterwards:** flash `target-debug` again so the drill build is never left on the board.

### S3-HW-2: Normal Boot & Sensing Regression

- **How to run:** flash `target-debug`, open the monitor, press RESET.
- **What to expect:** `last reset: reset pin`, then the usual 1 Hz sensing line with `faults=0x0000 ssr=OFF`. Leave it for 10 minutes: no unexpected `last reset` line may appear.
- **How to break it:** unplug the thermocouple. `faults=0x0022` latches as before and `ssr=OFF`.

### S3-HW-3: Shared Thermocouple Driver (`P3.S1.T3`, SELV bench only)

- **How to run:** `scripts/build.sh target-debug`, `scripts/flash.sh target-debug`, `scripts/monitor.sh`, then press RESET.
- **What to expect:**
  1. The first sensing line already shows room temperature for both `tc` and `cjc`, within a few degrees of each other, with `state=VALID faults=0x0000 ssr=OFF`.
  2. Pinch the probe tip: `tc` rises within a few seconds. `cjc` stays about the same.
- **How to break it:** unplug the thermocouple. `state=OPEN` appears and `faults=0x0022` latches. Plug it back in: `state=VALID` returns and the fault stays latched until RESET. It may change to `0x002A`: the contact bounces while you push the plug in, so a garbled reading adds `SENSOR_NOISE` (`0x0008`). That is correct as long as `state=VALID` comes back and stays.
- **Fails if:** `state=NOISE` or `state=SPI_COMM` appears while the probe is left alone, or the temperature differs from what the previous firmware showed.

### S3-SIM-1: Reflow Runs on a Simulated Oven (`P3.S2.T2`)

The real application runs against a simulated oven: fake thermocouple readings in, the SSR pin out.

- **How to run:** `scripts/test.sh --sim-run sac305`, then `scripts/test.sh --sim-run sn63`.
- **What to expect:** the oven (`*`) follows the setpoint (`|`) through preheat, soak and reflow, peaks within 5 °C of the target (240 °C or 210 °C), and then cools with `duty=  0%`. The run ends with `RunCompleted` and `SSR is OFF.`
- **How to break it** (each must print `RunAborted` and end with `SSR is OFF.`):
  1. `scripts/test.sh --sim-run sac305 button=100`: the abort button.
  2. `scripts/test.sh --sim-run sac305 open=100`: a broken thermocouple wire.
  3. `scripts/test.sh --sim-run sac305 fallout=20`: the probe falls out and reads the room.
  4. `scripts/test.sh --sim-run sac305 stall=60`: the main loop hangs; the SSR must be OFF 4 s later.
- **Also try:** `scripts/test.sh --sim-run sac305 override=200:245` runs soak at 245 °C, and reflow then returns to its own 240 °C.

### S3-SIM-2: Browser Simulator (`P3.S2.T2`)

The same application and simulated oven as S3-SIM-1, operated from a web page. The page decides nothing: every value, refusal and fault comes from the firmware.

- **How to run:** `scripts/test.sh --sim-ui`, then open the address it prints. Ctrl-C stops it, and so does `scripts/test.sh --sim-ui --stop` from another terminal. In T3 Code, use the actions `Start simulator` and `Stop server`. It listens on port 20740, reserved with `portmap`, on this computer only. From another computer use a tunnel with the same port at both ends, `ssh -L 20740:127.0.0.1:20740 <user>@<host>`, and open `http://localhost:20740/`. `--port` and `--bind` change where it listens; it has no login, so prefer the tunnel to `--bind`.
- **What to expect:** press `StartRun`. The chamber follows the setpoint through preheat, soak and reflow, then cools. Pointing at the chart shows time, chamber, setpoint, element and duty together.
- **How to break it** (tab *Faults & Safety*; after each one press *Restore Sensor / Oven*, then `ResetFault`, and start again):
  1. `open` during a run: `RunAborted`, `F1` and `F2`, SSR OFF. `ResetFault` before *Restore* must not clear them.
  2. `runaway` during a run: `F3`. `ClearFault` must not clear it; `ResetFault` must.
  3. `fallout`, then `StartRun` with a cold oven: `F15` after one to two minutes of oven time.
  4. `stuck` while idle: `F16`, which needs up to 60 s of oven time first (the allowance for leftover heat).
- **Also try:** as `OPERATOR`, start a *Tuning Run*: refused. As `ADMIN` it starts, and only the PID gains can be changed.
- **Good to know:** *Reset* is a power cycle with a cold oven, so settings and the custom profile are lost, as on the board. After `stall` the loop comes back so that `F5` can be seen; on the board the watchdog resets the MCU first. Roles are only checked for tuning runs until sign-in exists (P6).

### S3-HW-4: Boot Regression with `oven_control` (`P3.S2.T2`, SELV bench only)

Nothing on the board can start a run yet, so the heater must stay OFF throughout.

- **How to run:** `scripts/build.sh target-debug`, `scripts/flash.sh target-debug`, `scripts/monitor.sh`, then press RESET. `scripts/test.sh --sim-ui --board` can replace `scripts/monitor.sh`: it shows the same lines and draws them in the browser.
- **What to expect:** the usual 1 Hz sensing line with `state=VALID faults=0x0000 ssr=OFF`, and `D1` dark. Leave it for 10 minutes: no unexpected `last reset` line may appear.
- **How to break it:** press `B1` a few times. Nothing changes, because there is no run to stop.
- **Fails if:** `ssr=ON` or `phase=` ever appears, `D1` lights, or the board resets by itself.

### S3-HW-5: Host Link on the Board (`P3.S3.T1`, SELV bench only)

**From here on a computer can switch the heater output on.** No mains anywhere near the setup, and nothing on the output side of the SSR. `D1` shows what the heater would do. Keep a hand near `B1`.

- **How to run:** `scripts/build.sh target-debug`, `scripts/flash.sh target-debug`, then `scripts/test.sh --sim-ui --board --control` and open the address it prints (through your tunnel, if you work from another computer). Close `scripts/monitor.sh` first: only one program can use the port.
- **What to expect:** the tag *REAL BOARD · CONTROL*, live values, no faults, blue `LD2` lit.
- **Steps:**
  1. Press *StartRun* and confirm. The state becomes `PREHEAT`, *SSR* goes ON, and `D1` lights up in time with it. Nothing heats the thermocouple, so after one to two minutes the run stops by itself: `F15 NO_TEMP_RISE`, or `TOO_SLOW`. That is the correct result.
  2. *ResetFault*, start again, then *AbortRun*. `D1` goes dark within a moment and stays dark.
  3. Start again, then close the program with Ctrl-C. `LD2` goes out, and after 3 s red `LD3` blinks while `D1` keeps working. Press `B1`: `D1` goes dark and `LD3` stops.
  4. Start the program again. It reports how the run ended (`RunAborted`, `REQUESTED`, by `SYSTEM`).
  5. Start a run and pull one thermocouple wire. The run aborts with `F1`, `D1` goes dark, `LD3` is steady.
- **Also try:** `scripts/test.sh --link` in a terminal: `start sac305`, `abort`, `role admin`, `quit`. `scripts/monitor.sh` still shows the 1 Hz text when nothing else is connected.
- **Fails if:** `D1` lights without a run, stays lit more than a second after an abort, `B1` or a fault, or the board restarts by itself.
- **Without a board:** run `build/host-debug/reflow_board_sim`, and give the name it prints to `scripts/test.sh --link <name>` or to `--sim-ui --board --control --device <name>`.
