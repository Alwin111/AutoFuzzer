# Wiring tables — transcribed from MASTER_SPECIFICATION §8.5 and §20.7

Status: CANDIDATE wiring maps, not permission to connect (§20.7). Nothing here has been built or measured. Evidence state: `DESIGNED`.
Tags: CONFIRMED / CONDITIONAL / UNKNOWN as defined in `pin_map.md`. "Gate" = what must be CLOSED before this row may be wired. Rows marked `SUPERSEDED` contradict a later normative correction (NC-xx) and must not be built as written.
Only ONE DUT may be wired at a time. Disconnect every signal wire of one DUT before connecting another (keep only a common ground if the layout requires it).

Revision label for evidence records: `wiring_rev = W0-UNBUILT` (no DUT wiring exists yet).

## 8.5.E User interface (Stage 0, controller only)

| Part | Controller pin | Destination | Circuitry | Tag | Gate |
|---|---|---|---|---|---|
| OLED | 3V3, GND, GPIO21, GPIO22 | VCC, GND, SDA, SCL | module pull-ups UNKNOWN | CONDITIONAL | OLED variant/address/pull-ups UNKNOWN (U-12); VCC range of the module UNKNOWN |
| Button UP | GPIO12 | other side GND | internal pull-up only | CONDITIONAL | strapping pin; datasheet check (U-18) |
| Button DOWN/BACK/SELECT | GPIO13 / 14 / 25 | other side GND | internal pull-up only | CONFIRMED | - |
| LED PASS | GPIO2 -> 100 Ohm -> green anode | cathode GND | I=(3.3-Vf)/R, Vf of the actual LED UNKNOWN | CONDITIONAL | U-18 (<= ~10 mA); LED colours/Vf UNKNOWN |
| LED FAIL | GPIO4 -> 220 Ohm -> red anode | cathode GND | same | CONFIRMED (design) | U-18 |
| LED ACTIVE | GPIO15 -> 100 Ohm -> blue anode | cathode GND | same | CONDITIONAL | strapping pin |
| Buzzer | GPIO32 | per §8.7 | not built | UNKNOWN | U-03; leave disconnected, `AF_BUZZER=NONE` |

Resistor stock actually available: UNKNOWN (ST0-01).

## 8.5.G Controller self-test (AT-01 only, Stage 0)

| Wire | From | To | Tag | Note |
|---|---|---|---|---|
| Loopback | GPIO17 (TX2) | GPIO16 (RX2) | CONDITIONAL on U-05 | 3.3 V only, no DUT, no heartbeat. Validates only the controller TX/RX path; never a robustness result. Remove after test. |

## Stage-0 additions (§8.8 step 3, controller side only)

| Item | Detail | Tag | Gate |
|---|---|---|---|
| DUT_RST FET | gate = GPIO33, 10 kOhm gate-to-GND, drain left UNCONNECTED, source GND | CONDITIONAL | FET part UNKNOWN (BSS138 or 2N7002; NOT 2N7000); Vgs(th) UNVERIFIED |
| MISO pull-up | 10 kOhm GPIO19 -> 3V3 | CONDITIONAL | resistor stock UNKNOWN |
| I²C pull-ups | value "from U-12" | UNKNOWN | U-12 (measure unpowered Rp first; do not add parallel resistors blindly - NC-06). Note U-12 is "needed by Stage 1" but §8.8 step 3 places the pull-ups in Stage 0 (DL-003 item 4) |
| Analyzer tap header | 1x8 male + GND | CONDITIONAL | U-01 |

## 8.5.A Controller <-> STM32 Nucleo-F446RE (TARGET CHANGED 2026-12-10, lead; DL-NUC01) — identity UNVERIFIED (NC-01), U-06/U-07/U-08/U-11 OPEN

Replaces the earlier transcribed 8.5.A (USART1/PB3/PA4/PB7-PB6). Tags: CONFIRMED = lead-stated wiring decision (not built, not measured); CORRECTED = differs from the lead's table (see WARNING in pin_map 3.1); UNVERIFIED = nothing known. All links 3.3 V direct; NO 5 V divider, translator or level shifter on the Nucleo link (the divider rules in 8.5.B/8.5.C are Uno-only). Controller and Nucleo each on its own USB, common GND only; never join their 3V3 or 5V.

| # | Source | Pin | Destination | Pin | Level | Circuitry | Tag | Notes |
|---|---|---|---|---|---|---|---|---|
| A1 | ESP32 | GPIO17 | Nucleo | PC11 USART3_RX | 3.3 V | none | CONFIRMED | 9600 8N1; Morpho CN7 (from memory, verify) |
| A2 | Nucleo | PC10 USART3_TX | ESP32 | GPIO16 | 3.3 V | none | CONFIRMED | |
| A3 | Nucleo | PB5 (D4) | ESP32 | GPIO26 | 3.3 V | none | CONFIRMED | heartbeat |
| A5 | ESP32 | GPIO23 | Nucleo | PA7 SPI1_MOSI (D11) | 3.3 V | none | CONFIRMED | mode 0, MSB first, 100 kHz |
| A6 | Nucleo | PA6 SPI1_MISO (D12) | ESP32 | GPIO19 | 3.3 V | 10 kOhm to ESP32 3V3 (spec A6; lead did not mention it: fit it) | CONFIRMED (wire) / pull-up UNVERIFIED | HW-10 |
| A7 | ESP32 | GPIO18 | Nucleo | PA5 SPI1_SCK (D13) | 3.3 V | none | CONFIRMED | PA5 also LD2 (load) |
| A8 | ESP32 | GPIO5 | Nucleo | PB6 (D10), GPIO input + EXTI, soft CS | 3.3 V | external pull-up to 3V3 recommended (GPIO5 is a strapping pin: slave must not pull it low at ESP32 reset) | CONFIRMED | not HW NSS |
| A9 | ESP32 | GPIO21 SDA | Nucleo | **PB9 I2C1_SDA (D14)** | 3.3 V | bus pull-up per NC-06 (calculated, see below) | **CORRECTED** (lead's table: PB8) | I2C addr 0x10, 100 kHz |
| A10 | ESP32 | GPIO22 SCL | Nucleo | **PB8 I2C1_SCL (D15)** | 3.3 V | idem | **CORRECTED** (lead's table: PB9) | |
| A11 | ESP32 | GND | Nucleo | GND | 0 V | common | CONFIRMED | continuity check, unpowered |
| (A4) | ESP32 | GPIO33 | FET -> NRST | - | - | not in the lead's new wiring; not wired | NOT WIRED | HW-06 NOT TESTED |

Wire one subsystem at a time (UART, heartbeat, SPI, then I2C), analyzer check after each (§8.8 step 8). Wiring with the wrong I2C pair (lead's original table) is a probable error: do not connect A9/A10 until pin_map 3.1 WARNING is resolved by the lead/DUT agent and confirmed with the analyzer (U-11).

### NC-06 I2C pull-up calculation for the Nucleo link (3.3 V both sides, no translator)
- The Nucleo I2C1 pins PB8/PB9 have no on-board pull-up that I know of (from memory, verify in UM1724/schematic); STM32 internal pull-ups (~40 kOhm, from memory) must be OFF in the DUT firmware, otherwise they add in parallel. The ESP32 OLED module (shared bus, NC-05) has its own pull-ups (value UNKNOWN, U-12), the ESP32 devkit may have none.
- Method: Req = 1/(1/R1 + 1/R2 + ...). Bounds at 3.3 V: Rp,min = (3.3 - 0.4)/3 mA = 0.97 kOhm; Rp,max = 1000 ns/(0.8473 x Cb) (Cb UNMEASURED; 100 pF -> 11.8 kOhm). At 100 kHz standard mode a target Req of 2-5 kOhm is used (§8.6). Worked example only: two 4.7 kOhm modules in parallel = 2.35 kOhm (OK); 4.7 k + 10 k + 4.7 k = 1.99 kOhm (borderline, below 2 k target); never go below 1 kOhm.
- Required multimeter checks (all with BOTH boards unpowered unless stated; DMM sanity U-02 first):
  1. SDA(GPIO21 net) to 3V3: resistance R_sda; SCL(GPIO22 net) to 3V3: R_scl. With OLED fitted and Nucleo wires DISCONNECTED. Record in measured-value fields. Compute Req for each; accept 2-5 kOhm, STOP below 1.5 kOhm or if no reading (floating bus).
  2. SDA to GND and SCL to GND: no short (> 100 kOhm; a few k means a wrong part).
  3. SDA-to-SCL: > 100 kOhm (no bridge).
  4. After connecting A9/A10 (still unpowered): repeat 1 and 3; Req must not drop by more than the Nucleo's contribution (should be ~unchanged unless a Nucleo pull-up exists; if it drops, the Nucleo has a pull-up: recompute Req).
  5. Powered idle (ESP32 only, then both): SDA and SCL at 3.0-3.4 V working window, never above 3.45 V; if lower, a pin is being held low.
  6. Continuity SDA wire: GPIO21 <-> PB9 (D14) pin and SCL: GPIO22 <-> PB8 (D15) pin; and NOT crossed (GPIO21 must not beep to PB8).

## 8.5.B Controller <-> Arduino Uno, UART (Stage 1) — CONDITIONAL on U-20 (Uno R3), U-02 (DMM), U-01, U-18, and NC-03/NC-04

| # | Source | Pin | Destination | Pin | Level at dest | Circuitry | Tag | Notes |
|---|---|---|---|---|---|---|---|---|
| B1+B2 | ESP32 | GPIO17 | Uno | D3 (SoftwareSerial RX) | 5 V | spec text: BSS138 module LV1->HV1. **SUPERSEDED by NC-03/§20.3** | SUPERSEDED / UNKNOWN | Required: unidirectional buffer whose datasheet guarantees VIH at 3.3 V input when powered at 5 V (e.g. 74AHCT125, from memory, verify; part availability UNKNOWN). A resistor divider is NOT valid for 3.3->5 V. If no verified buffer: STOP. |
| B3 | Uno | D2 (SoftwareSerial TX) | divider | 1 kOhm series, 2 kOhm to GND | 5 V -> ~3.33 V | measured before connection | CONDITIONAL | 1 kOhm / 2 kOhm resistor stock UNKNOWN; measure actual values |
| B4 | divider node | - | ESP32 | GPIO16 | 3.33 V ideal | - | CONDITIONAL | pass only if measured below ESP32 abs-max and above VIH (U-18) |
| B5/B6 | Uno | D4 | **its own** 1 kOhm/2 kOhm divider | -> ESP32 GPIO26 | 3.33 V ideal | spec says "same divider" (ambiguous; DL-003 item 5) | CONDITIONAL | one divider per signal (§20.3 "independent dividers") |
| B7 | ESP32 | GPIO33 | FET gate | drain -> Uno RESET, source -> GND | 3.3 V | low-side only | CONDITIONAL | HW-06; Uno RESET semantics via measurement; never drive RESET high |
| B8/B9 | translator references | LV from ESP32 3V3, HV from Uno 5V pin | - | - | - | HV must be the MEASURED Uno 5 V | CONDITIONAL | U-20 step 5 |
| B10 | common GND | ESP32 GND, Uno GND, translator GND | - | - | 0 V | - | CONDITIONAL | continuity first |

Profile: SoftwareSerial D2/D3, 9600 8N1 only (NC-04). Do not use D0/D1.

## 8.5.C Controller <-> Arduino Uno, I²C (Stage 1, separate firmware) — CONDITIONAL on U-12, U-17, NC-05, NC-06

| # | Source | Pin | Destination | Pin | Circuitry | Tag | Notes |
|---|---|---|---|---|---|---|---|
| C1 | ESP32 | GPIO21 SDA | I²C translator | LV2 | LV pull-up (typ. 10 kOhm, UNMEASURED) || OLED pull-ups (UNKNOWN) || any added | CONDITIONAL | compute Req = 1/sum(1/Ri); target 2-5 kOhm total (§8.6) |
| C2 | translator | HV2 | Uno | A4 SDA | HV pull-up to MEASURED 5 V; AVR internal pull-ups off | CONDITIONAL | |
| C3 | ESP32 | GPIO22 SCL | translator | LV3 | idem | CONDITIONAL | |
| C4 | translator | HV3 | Uno | A5 SCL | idem | CONDITIONAL | |
| C5 | Uno D4 | - | own divider -> GPIO26 | - | as B5/B6 | CONDITIONAL | |
| C6 | reset + GND | as B7, B10 | - | - | - | CONDITIONAL | reset optional for I²C per §20.7 |

DUT I²C address 0x10; OLED at 0x3C/0x3D (UNKNOWN which). OLED load must be isolated or documented (NC-05).

## 8.5.D Controller <-> second ESP32 (optional) — UNKNOWN: existence of second board (U-04). Not wired.

D1 GPIO17->DUT GPIO16; D2 DUT GPIO17->GPIO16; D3 DUT GPIO18->GPIO26; D4 GPIO33 FET -> DUT EN; D5 GND.

## 8.5.F Logic-analyzer tap — CONDITIONAL on U-01

See `pin_map.md` section 3.4. Connect analyzer GND first. Threshold set per manual (UNKNOWN). Never tap a 5 V node unless 5 V tolerance is confirmed from the manual AND measurement (§20.2); tap the divided node.

## Measured-value fields (to be filled by the builder during ST0-02/ST0-03; every cell is UNKNOWN until measured)

| Node | Expected | Measured high (V) | Measured low (V) | Instrument | Date/UTC | Photo | Pass/fail limit source |
|---|---|---|---|---|---|---|---|
| ESP32 3V3 pin (USB powered, no load) | ~3.3 | UNKNOWN | - | DMM model UNKNOWN | | | UNVERIFIED (U-18) |
| ESP32 VIN/5V pin | ~5 | UNKNOWN | - | | | | |
| Uno 5V pin (USB powered) | ~5 | UNKNOWN | - | | | | |
| Nucleo 3V3 / 5V | ~3.3 / ~5 | UNKNOWN | - | | | | |
| Uno D2 divider node | ~3.33 | UNKNOWN | UNKNOWN | | | | |
| Uno D4 divider node | ~3.33 | UNKNOWN | UNKNOWN | | | | |
| 3.3->5 V translator output (D3 side) | >= 0.6*measured Uno VCC (value UNVERIFIED) | UNKNOWN | UNKNOWN | | | | |
| SDA idle (3.3 V side) | ~3.3 | UNKNOWN | - | | | | |
| SDA idle (5 V side) | ~5 | UNKNOWN | - | | | | |
