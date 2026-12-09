# MAX31855 Sensing & Safety On-Target Bring-Up Record (`P2.S2.T3` / `P2.S4.T3`)

**Status:** **READY FOR LEAD BENCH EXECUTION** (escalated — depends on `NUCLEO-F767ZI` Stage 3–4 breadboard checks in `hardware/safety/bench_bringup_workbook.md`) · **Active Board:** **`NUCLEO-F767ZI`** (`MB1137`, `STM32F767ZIT6`) · **Hazard Class:** H1 (3.3 V logic/sensor only — **no mains connected**)

> [!IMPORTANT]
> Do **not** power or connect the MAX31855 breakout until unpowered check **`N-U4`** confirms the breakout `VCC` rail is wired strictly to **`CN8` pin 7 (`+3.3 V`)** and reads `> 100 kΩ` to `+5V` and `+12V` — MAX31855 absolute maximum supply is **4.0 V** (5 V destroys the IC!).

---

## 1. Prerequisites (`NUCLEO-F767ZI` Active Pin Map)

- [ ] `hardware/safety/bench_bringup_workbook.md` Nucleo Stage 3 (`N-U3/U9/U10/U12`, `N-P7..P10`, `N-F1..F5`) PASS — OR standalone USB `U5V` (`JP3` on pins 3–4, external 12 V/5 V disconnected) if testing H1 sensing standalone.
- [ ] MAX31855 breakout wired per [pin_map_nucleo_f767zi.md](file:///srv/ai/projects/embedded_core/reflow_oven/hardware/wiring/pin_map_nucleo_f767zi.md) and [stage4_nucleo_max31855.pdf](file:///srv/ai/projects/embedded_core/reflow_oven/hardware/schematics/bringup/render/stage4_nucleo_max31855.pdf):
  - `VCC` → **`CN8` pin 7** (`+3.3 V`, with `100 nF` decoupling cap `C1` to `GND`)
  - `GND` → **`CN8` pin 11** (`GND`)
  - `SCK` → **`PA5`** (`CN7` pin 10 / Arduino **`D13`**, `SPI1_SCK` AF5, zero LED load)
  - `SO` (`MISO`) → **`PA6`** (`CN7` pin 12 / Arduino **`D12`**, `SPI1_MISO` AF5)
  - `CS` → **`PD14`** (`CN7` pin 16 / Arduino **`D10`**, external `10 kΩ` pull-up `R3` to `+3.3 V`)
  - K-type thermocouple connected to MAX31855 screw terminal (`T+` yellow/chromel, `T-` red/alumel per ANSI — verify polarity in `B3` below; `C2 = 10 nF` across `T+`/`T-`)
- [ ] SSR drive pin **`PF12`** (`CN7` pin 20 / Arduino **`D8`**) reachable with DMM probe (no mains connected to `D2410PG`).

*(Phase 6 `STM32F746G-DISCO` reference: `SPI2` `PI1`/`PB14` + `PA8` CS + `PI2` SSR + `CN6.4` `+3.3 V` via `scripts/build.sh target-disco-debug`.)*

---

## 2. Flash & Console Startup

```bash
scripts/build.sh target-debug
scripts/flash.sh target-debug
scripts/monitor.sh
```

Press the black **`B2` (RESET)** button on the `NUCLEO-F767ZI`. You should see:
1. `reflow_oven: hello world` (over ST-Link VCP **`USART3`** `PD8`/`PD9`)
2. Green **`LD1` (`PB0`)** ON; red **`LD3` (`PB14`)** OFF when sensor is valid (`faults=0x0000`) and ON whenever any safety fault is latched.
3. Once per second:
   `sensing: t=<ms>ms tc=<xx.xx>C cjc=<xx.xx>C state=<VALID|OPEN|SHORT|NOISE|SPI_COMM> faults=0x<hex> ssr=OFF`

---

## 3. Bench Measurements (Lead Fills In — Do Not Fabricate)

| # | Test Step | Pass Criteria | Observed Reading / VCP Line | Pass / Fail |
|---|---|---|---|---|
| **B1** | **Cold boot & `SPI1` communication** | `state=VALID`, `faults=0x0000`, `ssr=OFF` within 1 s of reset; `LD1` green ON, `LD3` red OFF; `V(PF12) < 0.1 V` | | `[ ]` |
| **B2** | **Room-temperature plausibility** | `tc=` within ±3 °C of independent room thermometer; `cjc=` within ±3 °C of ambient | Ambient: `___ °C`, `tc=___ °C`, `cjc=___ °C` | `[ ]` |
| **B3** | **Warm response & polarity check** | Pinch K-type bead with fingers for 10–15 s; `tc=` **rises** cleanly (if it drops, thermocouple `T+`/`T-` leads are reversed!) | Peak `tc=___ °C` (Δ = `___ °C`) | `[ ]` |
| **B4** | **F1 Open-thermocouple trip (`P2.S3.T2` spot-check)** | Disconnect one thermocouple lead from terminal block → internal trip fires within 100 ms; within 1 s (1 Hz VCP cadence) console reports `state=OPEN`, `faults=0x0002` (or **`0x0022`** once disconnected `>= 1 s` as F2 `SENSOR_STALE` bit `0x0020` also latches), `ssr=OFF`, **`LD3` red ON**; `V(PF12)` remains `0.0 V` | Observed `state=___`, `faults=___`, `V(PF12)=___ V` | `[ ]` |
| **B5** | **Reconnect stability** | Reconnect thermocouple lead → `state=VALID` returns cleanly (`faults=` & **`LD3` red** retain the latched bitmask — e.g. `0x0002` or `0x0022` — until cleared/reset, proving safety latch invariant!) | Observed `state=___`, `faults=___` | `[ ]` |
| **B6** | **F1 Short-to-GND spot-check (optional)** | Press board **`B2` RESET** first (clears prior B4 latch), then briefly touch `T-` to `GND` (3.3 V logic GND only) → `state=SHORT`, `faults=0x0004` (or `0x0024` if held `>= 1 s`; without prior RESET, prior bits remain set e.g. `0x0026`), `ssr=OFF`, `LD3` red ON | Observed `state=___`, `faults=___` | `[ ]` |

---

## 4. Deviations & Sign-Off

- **Observed wiring / SPI / noise notes (e.g., breadboard jumper length, 10 nF `C2` effect):**
  *(Lead notes here)*
- **Lead signature & date:** `______________________________` · Date: `____-__-__`
