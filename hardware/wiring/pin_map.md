# pin_map.md — Reflow Oven Controller (`reflow_oven`) · STM32F746G-DISCO

**Status:** **VERIFIED (2026-11-24 — Schematic Freeze Gate Passed)** · **Task:** `P1.S1.T3` · **Primary authorities:** `UM1907 Rev 8` (STM32F746G-DISCO User Manual, Tables 6 & 11, §6.4–§6.5), `DS10916 Rev 5` (STM32F746NG Datasheet, Table 12 Alternate Functions), `RM0385` (STM32F746 Reference Manual, §7.4.4 GPIO reset states) — all in `$WS_ROOT/ws-docs/`.

**Rule (`embedded_system_spec.md` §4):** Every pin allocated here matches `hardware/schematics/control_side.kicad_sch` and feeds HAL config tables (`k_<periph>_cfg`) verbatim. **A pin not on this map is not allocated.**

---

## A. On-board Fixed Connections (Not Allocatable)

| Function | MCU Pins | Peripheral | Verification Source | Notes |
|---|---|---|---|---|
| ST-Link VCP console | `PA9` (TX), `PB7` (RX) | `USART1` (AF7, 115200 8N1) | UM1907 §6.3 / Table 11 · Verified on silicon (Phase 0) | Active console (`scripts/monitor.sh`) |
| External 25 MHz clock | `PH0` (`OSC_IN`) | RCC HSE Bypass | UM1907 §6.6 (X2 active osc) · Verified on silicon (Phase 0) | `k_rcc_cfg` (216 MHz SYSCLK) |
| User LED `LD1` (green) | `PI1` | GPIO | UM1907 Table 6 & Table 11 | Shared with Arduino `D13` / `SPI2_SCK` (see §B note) |
| User button `B1` (`B_USER`) | `PI11` | GPIO in | UM1907 Table 11 (`PI11 = B_USER`) | Candidate hardware abort / fault-ack input |
| Touch panel (`FT5336` @ `0x38`) | `PH7` (SCL), `PH8` (SDA), `PI13` (INT) | `I2C3` | UM1907 Table 11 | Phase 5 GUI |
| Display 480×272 RGB888 | `PI9/10/14/15`, `PJ0–15`, `PK0–7`, `PI12` (`DISP`), `PK3` (`BL`) | `LTDC` + `DMA2D` | UM1907 Table 11 | Phase 5 GUI; framebuffers in SDRAM |
| SDRAM (8 MB usable) | 32 FMC pins | `FMC` | UM1907 Table 11 | LVGL framebuffers |
| microSD slot (`CN3`) | `PC8–PC12` (`D0–D3, CK`), `PD2` (`CMD`), `PC13` (`CD`, active low) | `SDMMC1` | UM1907 §6.16 / Table 11 | Phase 4 profiles + run logs |
| QSPI NOR (16 MB) | `PB2`, `PB6`, `PD11–PD13`, `PE2` | `QUADSPI` | UM1907 Table 11 | Reserve (unused in v1) |
| Ethernet RMII + RJ45 (`CN9`) | `PA1`, `PA2`, `PA7`, `PC1`, `PC4`, `PC5`, `PG11`, `PG13`, `PG14` | `ETH` | UM1907 Table 11 | Reserve (Phase 8 remote access) |
| USB OTG FS / HS | `PA11/PA12` (`CN13`), ULPI (`CN12`) | `USB` | UM1907 Table 11 | Reserve |
| Arduino `D0`/`D1` | `PC7` (RX), `PC6` (TX) | `USART6` (AF8) | UM1907 Table 6 | Spare serial |

---

## B. Project Allocations (Verified — Schematic Freeze Ready)

| Component Signal | Board Connector / Pin | MCU Pin | Peripheral / AF | Level | Dir | Owning System | Feeds Config | Verification Status |
|---|---|---|---|---|---|---|---|---|
| **External 5 V power in** | **`JP2` (`5V` / `GND`)** + **`JP1` on `5V ext`** | Power rail | On-board 3.3 V LDO | 5.0 V | power in | `ws_board` | n/a | **VERIFIED** — UM1907 Rev 8 §6.4 Fig. 7 & §6.5 (feed 5.03 V from LM2596 to `JP2`; power 5 V BEFORE plugging ST-Link USB) |
| **MAX31855 `VCC` / `GND`** | `CN6` pin 4 (`+3V3`) / `CN6` pin 6 (`GND`) | Power rail | On-board 3.3 V | **3.3 V ONLY** | power out | — | n/a | **VERIFIED** — UM1907 Table 6 (`CN6.4 = +3V3`, `CN6.6 = GND`); MAX31855 Abs Max `VCC = 4.0 V` (NOT 5 V tolerant) |
| **MAX31855 `SCK`** | `CN7` pin 6 (`D13`) | **`PI1`** | `SPI2_SCK` (**AF5**) | 3.3 V | out | `temp_sampling` | `k_spi2_cfg` | **VERIFIED** — UM1907 Table 6 (`CN7.6 = D13 = PI1 = SPI2_SCK`) & DS10916 Rev 5 Table 12 (`PI1 AF5 = SPI2_SCK`). Shared with green LED `LD1` via series resistor; harmless for push-pull ≤ 5 MHz SPI clock (verified on scope/bench in `P2.S2.T3`). |
| **MAX31855 `SO` (data out)** | `CN7` pin 5 (`D12`) | **`PB14`** | `SPI2_MISO` (**AF5**) | 3.3 V | in | `temp_sampling` | `k_spi2_cfg` | **VERIFIED** — UM1907 Table 6 (`CN7.5 = D12 = PB14 = SPI2_MISO`) & DS10916 Rev 5 Table 12 (`PB14 AF5 = SPI2_MISO`). |
| MAX31855 `SI` *(unused)* | `CN7` pin 4 (`D11`) | `PB15` | `SPI2_MOSI` (AF5) | — | n/c | — | n/a | **VERIFIED (N/C)** — MAX31855 is read-only; `PB15` left unconnected (`D11` free). |
| **MAX31855 `CS` (active low)** | `CN7` pin 3 (`D10`) | **`PA8`** | GPIO output (PP) | 3.3 V | out | `temp_sampling` | `k_max31855_cs_cfg` | **VERIFIED** — UM1907 Table 6 (`CN7.3 = D10 = PA8`); resets Hi-Z → external `R3 = 10 kΩ` pull-up to `+3V3` keeps chip deselected at reset. |
| **SSR drive (`BC547B` base via `R1 = 2.2 kΩ`)** | **`CN7` pin 1 (`D8`)** | **`PI2`** | GPIO output (PP) | 3.3 V | out | `oven_control` | `k_ssr_gpio_cfg` | **VERIFIED (PROMOTED FROM FALLBACK)** — UM1907 Table 6 (`CN7.1 = D8 = PI2`). Resets cleanly to Hi-Z floating input (`MODER=0, PUPDR=0`), so external `R2 = 10 kΩ` pull-down holds SSR strictly OFF across reset/boot/crash. **Draft `PB4` (`D3`) REJECTED** because RM0385 §7.4.4 confirms `PB4 = NJTRST` enables its internal pull-up at reset (violates H3 fail-safe rule 1). 2 s window PWM runs in software (0.5 Hz); hardware timer pin unnecessary. |
| SSR drive spare fallback | `CN4` pin 8 (`D7`) | `PI3` | GPIO output (PP) | 3.3 V | out | — | reserve | **VERIFIED** — UM1907 Table 6 (`CN4.8 = D7 = PI3`, Hi-Z at reset, no conflicts). |
| **K-type Thermocouple** | Screw terminal `J1` on MAX31855 eval | — | Analog mV | mV | in | `temp_sampling` | n/a | **VERIFIED** — Ungrounded K-type probe (`T+` Yellow/Chromel, `T-` Red/Alumel) with `C2 = 10 nF` filter cap per `max31855_datasheet.pdf`. |
| **Hardware Abort / Fault-Ack** *(optional)* | On-board push-button `B1` | **`PI11`** | GPIO input | 3.3 V | in | `safety_monitor` | `k_abort_btn_cfg` | **VERIFIED** — UM1907 Table 11 (`PI11 = B_USER`, active HIGH with on-board RC/pull-down; zero external wiring). |

---

## C. Allocation & Freeze Rules (`embedded_system_spec.md` §4)

1. All Verify rows above are cleared against `UM1907 Rev 8`, `DS10916 Rev 5`, and `RM0385`; **Phase 1 control-side schematic freeze gate is satisfied.**
2. Any pin change during Phase 1 breadboard bring-up (`S1.2`) requires updating this file, `hardware/schematics/control_side.kicad_sch`, and `hardware/wiring/breadboard_wiring.md` together, plus an as-built note in `hardware/notes/`.
3. Firmware Phase 2 (`P2.S1.T1` `spi.h`, `P2.S2.T1` MAX31855) and Phase 3 (`oven_control`) read their pin/AF assignments directly from §B above — never re-derived from memory.
