# MAX31855 Sensing & Safety On-Target Bring-Up Record (`P2.S2.T3`)

**Status:** **READY FOR LEAD BENCH EXECUTION** (escalated — depends on `P1.S2.T1` breadboard assembly & `hardware/safety/verification_record_power.md` PASS) · **Hazard Class:** H1 (3.3 V logic/sensor only — **no mains connected**)

> [!IMPORTANT]
> Do **not** power or connect the MAX31855 breakout until `P1.S2.T1` unpowered check confirms the breakout `VCC` rail is wired strictly to **`CN6.4` (+3.3 V)** — MAX31855 absolute maximum supply is **4.0 V** (5 V destroys the IC!).

---

## 1. Prerequisites

- [ ] `hardware/safety/verification_record_power.md` (`P1.S2.T1`) signed PASS (at minimum control-side 3.3 V & SPI2 wiring verified; USB ST-Link 5 V power is sufficient for this H1 sensing bench check if `JP1` is set to `5V STLK` and mains/12 V are disconnected).
- [ ] MAX31855 breakout wired per `hardware/wiring/pin_map.md`:
  - `VCC` → `CN6.4` (`+3.3 V`)
  - `GND` → `CN6.6` (`GND`)
  - `SCK` → `PI1` (`CN7.6` / Arduino `D13`, SPI2 AF5)
  - `SO` (`MISO`) → `PB14` (`CN7.5` / Arduino `D12`, SPI2 AF5)
  - `CS` → `PA8` (`CN7.3` / Arduino `D10`, external `10 kΩ` pull-up `R3` to `+3.3 V`)
  - K-type thermocouple connected to MAX31855 screw terminal (`T+` yellow/chromel, `T-` red/alumel per ANSI — or verify polarity in Step 3 below!)
- [ ] SSR drive pin `PI2` (`CN7.1` / Arduino `D8`) reachable with multimeter probe (no mains connected to `D2410PG`).

---

## 2. Flash & Console Startup

```bash
scripts/build.sh target-debug
scripts/flash.sh target-debug
scripts/monitor.sh
```

Press the black **RESET** button on the STM32F746G-DISCO. You should see:
1. `reflow_oven: hello world`
2. Once per second:
   `sensing: t=<ms>ms tc=<xx.xx>C cjc=<xx.xx>C state=<VALID|OPEN|SHORT|NOISE|SPI_COMM> faults=0x<hex> ssr=OFF`

---

## 3. Bench Measurements (Lead Fills In — Do Not Fabricate)

| # | Test Step | Pass Criteria | Observed Reading / VCP Line | Pass / Fail |
|---|---|---|---|---|
| **B1** | **Cold boot & SPI2 communication** | `state=VALID`, `faults=0x0000`, `ssr=OFF` within 1 s of reset; `PI2` voltage `< 0.1 V` | | [ ] |
| **B2** | **Room-temperature plausibility** | `tc=` within ±3 °C of independent room thermometer; `cjc=` within ±3 °C of ambient | Ambient: `___ °C`, `tc=___ °C`, `cjc=___ °C` | [ ] |
| **B3** | **Warm response & polarity check** | Pinch K-type bead with fingers for 10–15 s; `tc=` **rises** cleanly (if it drops, thermocouple `T+`/`T-` leads are reversed!) | Peak `tc=___ °C` (Δ = `___ °C`) | [ ] |
| **B4** | **F1 Open-thermocouple trip (`P2.S3.T2` spot-check)** | Disconnect one thermocouple lead from terminal block → internal trip fires within 100 ms; within 1 s (1 Hz VCP cadence) console reports `state=OPEN`, `faults=0x0002` (or **`0x0022`** once disconnected `>= 1 s` as F2 `SENSOR_STALE` bit `0x0020` also latches), `ssr=OFF`; `PI2` voltage remains `0.0 V` | Observed `state=___`, `faults=___`, `V(PI2)=___ V` | [ ] |
| **B5** | **Reconnect stability** | Reconnect thermocouple lead → `state=VALID` returns cleanly (`faults=` retains the latched bitmask — e.g. `0x0002` or `0x0022` — until cleared/reset, proving safety latch invariant!) | Observed `state=___`, `faults=___` | [ ] |
| **B6** | **F1 Short-to-GND spot-check (optional)** | Press board **RESET** first (clears prior B4 latch), then briefly touch `T-` to `GND` (3.3 V logic GND only) → `state=SHORT`, `faults=0x0004` (or `0x0024` if held `>= 1 s`; without prior RESET, prior bits remain set e.g. `0x0026`), `ssr=OFF` | Observed `state=___`, `faults=___` | [ ] |

---

## 4. Deviations & Sign-Off

- **Observed wiring / SPI / noise notes (e.g. breadboard jumper length, 10 nF `C_TC` needed across `T+`/`T-`):**
  *(Lead notes here)*
- **Lead signature & date:** `______________________________` · Date: `____-__-__`
