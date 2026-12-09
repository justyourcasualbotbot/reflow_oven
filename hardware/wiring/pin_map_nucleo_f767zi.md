# pin_map_nucleo_f767zi.md — Reflow Oven Controller (`reflow_oven`) · NUCLEO-F767ZI

**Status:** **VERIFIED (2026-12-09 — `P2.S4.T1` Active Board Pivot)** · **Task:** `P2.S4.T1` · **Board:** `NUCLEO-F767ZI` (`MB1137`, `STM32F767ZIT6` LQFP144) · **Primary authorities:** `UM1974 Rev 11` (STM32 Nucleo-144 User Manual, §7.4–§7.12, Tables 6–12, 19, 21), `DS11532` (STM32F767xx Datasheet, Tables 11 & 13), `RM0410 Rev 5` (STM32F76xxx Reference Manual, §6.4.1 / §6.4.4 GPIO reset states), `ES0334` (STM32F76xxx/77xxx Errata) — all in `$WS_ROOT/ws-docs/`.

**Companion pin map:** [pin_map.md](file:///srv/ai/projects/embedded_core/reflow_oven/hardware/wiring/pin_map.md) (`STM32F746G-DISCO`, kept intact for Phase 6 on-oven display).

**Rule (`embedded_system_spec.md` §4):** Every pin allocated here matches `boards/nucleo_f767zi/board_pins.h` and feeds HAL config tables (`k_<periph>_cfg`) verbatim. **A pin not on this map is not allocated.**

---

## A. On-Board Fixed Connections (Not Allocatable as External GPIO)

| Function | MCU Pins | Peripheral / State | Verification Source | Notes |
|---|---|---|---|---|
| ST-Link VCP console | `PD8` (TX), `PD9` (RX) | `USART3` (**AF7**, **APB1 = 54 MHz**, 115200 8N1) | UM1974 §7.9 Table 9 (`SB5`/`SB6` ON, `SB4`/`SB7` OFF); DS11532 Table 13 | Active console & Phase 3/4 `host_link` (`scripts/monitor.sh`) |
| External 8 MHz clock | `PH0` (`OSC_IN`) | RCC HSE Bypass (`8 MHz` MCO from ST-Link) | UM1974 §7.8.1 (`SB112`/`SB149` ON, `SB148`/`SB8`/`SB9` OFF) | `k_rcc_cfg`: `PLLM=8, PLLN=432, PLLP=2` → 216 MHz SYSCLK, 54 MHz APB1, 108 MHz APB2 |
| User LED `LD1` (green) | `PB0` | GPIO output PP (active HIGH) | UM1974 §7.5 & Table 12 (`SB120` ON, `SB119` OFF by default) | Heartbeat / run-active status; **leaves `PA5` (`D13`) completely free of LED load!** |
| User LED `LD2` (blue) | `PB7` | GPIO output PP (active HIGH) | UM1974 §7.5 & Table 12 (`SB139` ON) | Host link / telemetry status |
| User LED `LD3` (red) | `PB14` | GPIO output PP (active HIGH) | UM1974 §7.5 & Table 12 (`SB118` ON) | Safety fault / `LINK_LOST` alert (**do NOT use `PB14` for SPI!**) |
| User button `B1` (blue) | `PC13` | GPIO input (pull-down, **active HIGH**) | UM1974 §7.6 & Table 12 (`SB173` ON, `SB180` OFF); STM32CubeF7 `stm32f7xx_nucleo_144.c` | Authoritative physical abort button (`ws_board_abort_button_pressed()`) |
| SWD debug | `PA13` (SWDIO), `PA14` (SWCLK), `PB3` (SWO), `NRST` | SWD (`CN4` ON) | UM1974 Table 4, Table 12 (`SB110`/`SB111` ON), Table 21 | Do not repurpose `PA13`/`PA14`/`PB3` |
| Ethernet RMII (`U9` `LAN8742A`) | `PA1`, `PA2`, `PA7` (`JP6`), `PC1`, `PC4`, `PC5`, `PB13` (`JP7`), `PG11`, `PG13` | `ETH` (unused in v1) | UM1974 §7.11 Table 11 & Table 12 | Avoid all listed RMII pins (notably `PA7`/`D11` & `PB13`!) |
| USB OTG FS (`CN13`) | `PA8`, `PA9`, `PA10`, `PA11`, `PA12`, `PG6`, `PG7` (`JP4`) | `USB_OTG_FS` (unused in v1) | UM1974 §7.10 Table 10 | Do not power board from `CN13` (see UM1974 §7.10 warning) |

---

## B. Project Allocations (Verified Against UM1974 Rev 11, DS11532 & RM0410 Rev 5)

| Component Signal | Board Connector / Pin | MCU Pin | Peripheral / AF | Level | Dir | Owning System | Feeds Config | Verification Status |
|---|---|---|---|---|---|---|---|---|
| **External 5 V power in** | **`CN11` pin 6 (`E5V`)** + **`JP3` on pins 1–2 (`E5V`)** + **`JP1` OFF** | Power rail | On-board 3.3 V LDO (`U6` `LD39050PU33R`, 500 mA max) | `4.75–5.25 V` (5.10 V from Stage 2 Alt C buck) | power in | `ws_board` | n/a | **VERIFIED** — UM1974 §7.4.2 Tables 6–8 & Table 21 (`CN11.6 = E5V`, `CN11.8/19/20/22 = GND`). **Mandatory power sequence (UM1974 §7.4.2):** set `JP3` to `E5V` (pins 1–2) & `JP1` OFF → turn ON external 5 V supply first (confirm green `LD6` PWR LED ON) → THEN plug ST-Link USB `CN1`. *(For USB-only bench flashing without external 5 V, keep `JP3` on `U5V` pins 3–4.)* |
| **MAX31855 `VCC` / `GND`** | **`CN8` pin 7 (`+3.3 V`)** / **`CN8` pin 11 (`GND`)** *(or `CN8.13`, `CN7.8`)* | Power rail | On-board 3.3 V (`U6`) | **3.3 V ONLY** | power out | — | n/a | **VERIFIED** — UM1974 §7.4.3 & Table 19 (`CN8.7 = +3.3 V`, `CN8.11/13 = GND`). MAX31855 Abs Max `VCC = 4.0 V` — **NEVER connect to 5 V!** |
| **MAX31855 `SCK`** | **`CN7` pin 10 (`D13`)** | **`PA5`** | `SPI1_SCK` (**AF5**, **APB2 = 108 MHz** → `/32 = 3.375 MHz <= 5 MHz`) | **3.3 V ONLY (`TTa`)** | out | `temp_sampling` | `WS_BOARD_MAX31855_*` | **VERIFIED** — UM1974 Table 19 (`CN7.10 = D13 = PA5 = SPI1_SCK`), DS11532 Table 11 (`PA5` = `TTa`, 3.3 V only — matches MAX31855 3.3 V bus) & Table 13 (`PA5 AF5 = SPI1_SCK`). Default `SB119 OFF / SB120 ON` keeps `LD1` on `PB0`, so `PA5` has **zero LED loading**. |
| **MAX31855 `SO` (data out)** | **`CN7` pin 12 (`D12`)** | **`PA6`** | `SPI1_MISO` (**AF5**) | 3.3 V (`FT`) | in | `temp_sampling` | `WS_BOARD_MAX31855_*` | **VERIFIED** — UM1974 Table 19 (`CN7.12 = D12 = PA6 = SPI1_MISO`) & DS11532 Table 13 (`PA6 AF5 = SPI1_MISO`). Zero board conflicts. |
| MAX31855 `SI` *(unused)* | `CN7` pin 14 (`D11`) | `PA7` | *(unconnected)* | — | n/c | — | n/a | **VERIFIED (N/C)** — MAX31855 is read-only (`use_mosi = false`). Leaving `PA7` unconnected also completely avoids its Ethernet `RMII_DV` (`JP6`) conflict (UM1974 Table 19 note 2). |
| **MAX31855 `CS` (active low)** | **`CN7` pin 16 (`D10`)** | **`PD14`** | GPIO output PP | 3.3 V (`FT`) | out | `temp_sampling` | `WS_BOARD_MAX31855_CS_*` | **VERIFIED** — UM1974 Table 19 (`CN7.16 = D10 = PD14 = SPI_A_CS`). Resets Hi-Z (`RM0410` §6.4.1 `GPIOD_MODER=0`, §6.4.4 `PUPDR=0`); external `R3 = 10 kΩ` pull-up to `+3.3 V` keeps chip deselected across reset. |
| **SSR drive (`BC547B` base via `R1 = 2.2 kΩ`)** | **`CN7` pin 20 (`D8`)** | **`PF12`** | GPIO output PP | 3.3 V (`FT`) | out | `oven_control` (`ws_board`) | `WS_BOARD_SSR_*` | **VERIFIED (FAIL-SAFE HI-Z AT RESET)** — UM1974 Table 19 (`CN7.20 = D8 = PF12`, plain I/O, zero Ethernet/USB/LED/debug conflict) & RM0410 §6.4.1 / §6.4.4 (`GPIOF_MODER=0x00000000`, `GPIOF_PUPDR=0x00000000`). External `R2 = 10 kΩ` pull-down holds BC547B OFF and SSR strictly OFF across reset/boot/crash (H3 fail-safe rule 1). Same Arduino `D8` silkscreen position as DISCO (`PI2`). |
| SSR drive spare fallback | `CN10` pin 2 (`D7`) | `PF13` | GPIO output PP | 3.3 V (`FT`) | out | — | reserve | **VERIFIED** — UM1974 Table 19 (`CN10.2 = D7 = PF13`, plain I/O, Hi-Z at reset, zero conflicts). |
| **K-type Thermocouple** | Screw terminal `J1` on MAX31855 eval | — | Analog mV | mV | in | `temp_sampling` | n/a | **VERIFIED** — Ungrounded K-type probe (`T+` Yellow/Chromel, `T-` Red/Alumel) with `C2 = 10 nF` filter cap per `max31855_datasheet.pdf`. |
| **Physical Abort Button (`B1`)** | On-board blue button `B1` | **`PC13`** | GPIO input (pull-down, **active HIGH**) | 3.3 V | in | `safety_monitor` (`ws_board`) | `WS_BOARD_ABORT_*` | **VERIFIED** — UM1974 §7.6 & Table 12 (`SB173` ON, `SB180` OFF); `stm32f7xx_nucleo_144.c` configures `PC13` as input pull-down (pressed = `1`, released = `0`). Zero external wiring. |
| **Reserved Phase 5 ESP32 UART TX** | **`CN10` pin 14 (`D1`)** | **`PG14`** | `USART6_TX` (**AF8**, APB2 = 108 MHz) | 3.3 V (`FT`) | out | `host_link` (Phase 5) | `WS_BOARD_ESP32_UART_*` | **VERIFIED (RESERVED FOR P5)** — UM1974 Table 19 (`CN10.14 = D1 = PG14 = USART6_TX`), DS11532 Table 13 (`PG14 AF8 = USART6_TX`). Zero Ethernet conflict (Nucleo-144 RMII uses `PG11`/`PG13`, not `PG14`). |
| **Reserved Phase 5 ESP32 UART RX** | **`CN10` pin 16 (`D0`)** | **`PG9`** | `USART6_RX` (**AF8**, APB2 = 108 MHz) | 3.3 V (`FT`) | in | `host_link` (Phase 5) | `WS_BOARD_ESP32_UART_*` | **VERIFIED (RESERVED FOR P5)** — UM1974 Table 19 (`CN10.16 = D0 = PG9 = USART6_RX`), DS11532 Table 13 (`PG9 AF8 = USART6_RX`). Zero Ethernet conflict. |

---

## C. Side-by-Side Board Comparison (`STM32F746G-DISCO` vs `NUCLEO-F767ZI`)

| Function | `stm32f746g_disco` (Phase 6 display target) | `nucleo_f767zi` (Active Phases 1–5 target) |
|---|---|---|
| MCU / Package | `STM32F746NGH6` (TFBGA216, ports A–K) | `STM32F767ZIT6` (LQFP144, ports A–G + PH0/1) |
| Flash / RAM | 1024 KB Flash / 320 KB SRAM (DTCM 64 + SRAM1 240 + SRAM2 16) | 2048 KB Flash / 512 KB SRAM (DTCM 128 + SRAM1 368 + SRAM2 16) |
| HSE Clock | 25 MHz active osc (`PH0`, bypass = true) → 216 MHz | 8 MHz ST-Link MCO (`PH0`, bypass = true) → 216 MHz |
| ST-Link VCP | `USART1` (`PA9`/`PB7` AF7, APB2 108 MHz) | `USART3` (`PD8`/`PD9` AF7, APB1 54 MHz) |
| MAX31855 SPI | `SPI2` (`PI1` SCK / `PB14` MISO AF5, APB1 54 MHz `/16 = 3.375 MHz`) + `PA8` CS (`D13`/`D12`/`D10`) | `SPI1` (`PA5` SCK / `PA6` MISO AF5, APB2 108 MHz `/32 = 3.375 MHz`) + `PD14` CS (`D13`/`D12`/`D10`) |
| SSR Drive | `PI2` (`CN7.1` / `D8`, Hi-Z at reset) | `PF12` (`CN7.20` / `D8`, Hi-Z at reset) |
| Physical Abort `B1` | `PI11` (active HIGH) | `PC13` (active HIGH, pull-down) |
| User LEDs | `LD1` green (`PI1`, shared with `SPI2_SCK` — unused during SPI) | `LD1` green (`PB0`), `LD2` blue (`PB7`), `LD3` red (`PB14`) |
| Secondary UART | `USART6` (`PC6`/`PC7` AF8, `D1`/`D0`) | `USART6` (`PG14`/`PG9` AF8, `D1`/`D0`) — Phase 5 ESP32 bridge |
| External 5 V Input | `JP2` + `JP1` on `5V ext` | `CN11.6` (`E5V`) + `JP3` on `1–2` (`E5V`) + `JP1` OFF |
| Gate-1 Budget | ≤ 800 KB Flash / ≤ 240 KB RAM | ≤ 800 KB Flash / ≤ 240 KB RAM *(kept conservative for Phase 6 parity)* |

---

## D. Allocation & Freeze Rules (`embedded_system_spec.md` §4)

1. All Verify rows above are cleared against `UM1974 Rev 11`, `DS11532`, `RM0410 Rev 5`, and `STM32CubeF7 Nucleo-144 BSP`.
2. Notice that the external breadboard signals (`D13` SCK, `D12` MISO, `D10` CS, `D8` SSR, `+3.3 V`, `GND`) preserve the **exact same Arduino silkscreen labels** across both boards, minimizing wiring error while routing cleanly to the Nucleo's `CN7`/`CN8`/`CN11` pins.
3. Firmware (`boards/nucleo_f767zi/board_pins.h`, `board_init.c`, and `src/drivers/max31855/max31855.c`) reads its pin/AF/instance assignments directly from §B above — never hardcoded to DISCO.
