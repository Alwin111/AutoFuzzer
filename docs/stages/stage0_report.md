# Stage 0 report (template §15.4) — Preparation, no DUT

Report status: DRAFT / first report requested by the project lead. Date: 2026-12-10. Gate G0: NOT PASSED, not requested.
Honesty rule: every item is NOT TESTED / BLOCKED unless an evidence file is named. A "YES" without a path is invalid. Builder approval (DL-001) does not create physical evidence.

## 0. First report to the project lead

### 0.1 Confirmed facts (with basis)
| Fact | Basis | Physically verified? |
|---|---|---|
| ESP32 is the controller, never a DUT in the required sequence | spec Executive directive, Appendix A | n/a (design) |
| A USB device "Silicon Labs CP2102 USB to UART Bridge" (VID 10c4, PID ea60, serial 0001, driver cp210x) is attached as `/dev/ttyUSB0` on the host | host `udevadm info -q property -n /dev/ttyUSB0` | yes, for the USB bridge only. It does NOT identify the board model, the ESP32 module variant or the DevKit revision |
| Uno R3 is the mandatory first DUT; Nano optional and separate | spec Appendix A, NC-02 | design only; availability UNKNOWN |
| An STM32 Nucleo is available (model UNKNOWN) | builder statement via spec Appendix A, NC-01 | no |
| A DMM is available | builder statement (Appendix A) | no (no sanity photo) |
| A logic analyzer with 8 channels and advertised 24 MHz exists | builder statement | no (model, verified rate, 5 V tolerance UNKNOWN) |
| Oscilloscope availability unconfirmed; buzzer type unknown (`AF_BUZZER=NONE`) | builder statement | no |
| No firmware has been written/flashed by this task; no hardware was touched | this report | - |

### 0.2 Unknown physical facts (all UNKNOWN until evidence)
ESP32 module (WROOM-32 or not, PSRAM) and DevKit revision; whether GPIO16/17 are usable; on-board LED on GPIO2; Uno: availability, R3 vs R4, MCU, USB chip, physical header positions, measured 5 V; Nucleo: exact SKU, MCU marking, revision, ST-LINK state, header mapping; analyzer: model, verified sample rate, voltage tolerance, threshold, isolation; DMM model; buzzer type; OLED address and pull-ups; resistor stock and measured values; level-shifter/buffer parts (a 3.3->5 V buffer such as 74AHCT125 is NOT known to exist); second ESP32; USB supplies/ports and cables; all datasheet limits (U-18).

### 0.3 Blocked work
- All of Stage 1 hardware (5 V interface): blocked by U-02 (DMM sanity), U-20 (Uno), U-18 (limits), NC-03 (verified UART TX buffer part), U-01.
- Stage 1 UART TX path: the spec's BSS138 module is superseded (NC-03); no buffer chosen. BLOCKED.
- HW-14/U-01 capture: needs analyzer model and a 1 MHz source (spec says Nucleo; see DL-003 item 12).
- I²C pull-up fitting: blocked by U-12 measurement.
- Stage 2 entirely (NC-01, U-06, U-07, U-08, U-11).
- Buzzer: disconnected until U-03.
- Battery option: out of critical path (NC-14).
- Software tasks are NOT blocked: see 0.5.

### 0.4 Evidence requested from the human
See the HI-1 questionnaire (section 12) and the photo/measurement list below.
Photos (before any wiring): ESP32 module shield + whole DevKit front/back; Uno both sides (MCU, USB chip, silkscreen R3/R4); Nucleo both sides incl. sticker and MCU print and jumpers (CN2, JP5); logic analyzer body label and software "about" screen; multimeter label; buzzer; any level-shifter / buffer chip markings; resistor values (or band colours).
Measurements (DMM, each board alone on its own USB): controller 3V3 and VIN/5V; Uno 5V and 3.3V; Nucleo 3V3 and 5V; unpowered continuity of the GND bus; value of each resistor to be used in dividers.
Documents: logic analyzer manual/model number; datasheets (or confirm internet access for the agent) for the ESP32, ATmega328P, STM32F446, chosen buffer, FET.

### 0.5 First safe software tasks (no hardware, no firmware flashing needed)
1. Run the 45 legacy tests in a clean venv and store output (U-09, `results/test_evidence/UT-14/pytest.txt`).
2. Clean builds and `pio pkg list` logs (U-16, ST0-04) - review the existing logs in `results/test_evidence/ST0-04/` first.
3. Python reference model + golden vectors following §19 (xorshift32-reject-v2), UT-01..UT-03, UT-16 pin-table check.
4. Host tests of `af_dut_protocol.h` (UT-18); logger/schema tests (UT-12, IT-05, IT-06); `analysis_plan.md` implementation skeleton.
5. Fill `datasheet_values.md` if internet/PDFs are available (U-18).
6. Reference audit (U-19).
7. Read-only `esptool chip_id`/`flash_id` on `/dev/ttyUSB0` after builder consent (U-05; it does not write flash).

## 1. Scope and DUT identity
Stage 0 has no DUT. Controller identity: UNKNOWN (CP2102 bridge only). Uno (U-20): NOT TESTED. Nucleo (U-06): NOT TESTED / BLOCKED. Inventory: `docs/hardware/inventory.csv`; evidence folder `results/test_evidence/ST0-01..03` (templates only).

## 2. Hardware as built
Nothing built. Wiring revision W0-UNBUILT. Target maps: `docs/hardware/pin_map.md`, `wiring_tables.md` (CANDIDATE, tags CONFIRMED/CONDITIONAL/UNKNOWN). Measured values: none. Photo: none.

## 3. Software versions
Git hash: UNKNOWN (AutoFuzzer is not a git repository at the time of writing). Flags: UNKNOWN. Library pins: UNKNOWN (U-16 OPEN).

## 4. SC-1 ... SC-10
G0 uses SC-1, SC-2 (controller subset), SC-6, SC-7 (§15.2). Others are not part of G0; recorded as NOT APPLICABLE to G0 / NOT TESTED.

| SC | Requirement | G0 scope? | Status | Evidence path | Honest note |
|---|---|---|---|---|---|
| SC-1 | Clean-clone builds, pinned versions, CI green, host tests pass | yes | NOT TESTED | - (partial legacy logs `results/test_evidence/ST0-04/`, not reviewed for closure) | U-16 OPEN |
| SC-2 | Actual hardware execution (controller subset: HW-08 UI, AT-01 loopback) | yes (controller) | NOT TESTED / BLOCKED | - | needs U-05 and a bring-up firmware build; loopback is not a DUT result |
| SC-3 | Protocol signal verification (analyzer) | no | NOT TESTED | - | U-01 OPEN |
| SC-4 | Fault injection validation | no | NOT TESTED | - | no DUT |
| SC-5 | Correct result detection | no | NOT TESTED | - | no DUT |
| SC-6 | Data logging, manifest | yes (items in scope) | NOT TESTED | - | `data/MANIFEST.csv` exists; contents not reviewed here |
| SC-7 | Debugging of failures (debug_log) | yes | NOT TESTED | - | `docs/debug_log.md` not present at time of writing |
| SC-8 | Repeated experiments | no | NOT TESTED | - | |
| SC-9 | Performance evaluation | no | NOT TESTED | - | |
| SC-10 | Documented evidence, register, tag, sign-off | partly | NOT TESTED | this file | no builder sign-off; no git tag |

Gate G0 conditions (§23) status: Inventory (NOT DONE) / verified voltage limits (NOT DONE, U-18) / safe level-interface bench tests (NOT DONE, ST0-03 BLOCKED) / pinned toolchain and clean build (NOT DONE) / host-unit tests (NOT DONE) / controller self-test (NOT DONE) / Uno identity (UNKNOWN) / Nucleo identity or blocked status (UNKNOWN, recorded as BLOCKED here).
Stage-0 test catalogue (§22): ST0-01 NOT TESTED; ST0-02 NOT TESTED; ST0-03 BLOCKED; ST0-04 see U-16; ST0-05 NOT TESTED.

## 5. Results summary
No results exist. No experimental data. Legacy numbers are not evidence (§24.3).

## 6. Defects found and fixed
Spec defects/ambiguities logged (not fixed in the spec): `docs/decision_log.md` DL-003 items 1-14 (UART translator conflict with NC-03; GPIO12 rationale; strapping pins; OLED isolation; shared divider; analyzer channel plan; PB7 label; DIAG length; PRNG contract; naming; heartbeat filter; Stage-0 gate dependencies; HW-08 naming; controller identity). Firmware defects: none found (no firmware reviewed).

## 7. Open issues and impact
All register items U-01..U-20 are open or blocked: `docs/verification_register.md`. Impact: Stage 1 hardware cannot start; G0 cannot be claimed.

## 8. Register items closed / changed
Closed: none. Changed: none (status assigned OPEN/BLOCKED on 2026-12-10).

## 9. Deviations from the specification
None applied to hardware. Documentation follows normative corrections over inherited §8 (DL-003 item 1). Proposed (needs lead approval): removable OLED header (DL-003 item 4); alternative 1 MHz source for HW-14 (item 12).

## 10. Go / no-go recommendation
NO-GO for G0 and for any Stage 1 hardware. GO for the software tasks in 0.5 and for non-electrical identification (photos, DMM sanity, questionnaire).

## 11. Builder sign-off
Sign-off line: ______________________  (date ______)  — NOT SIGNED.

## 12. HI-1 questionnaire for the builder
Please answer each with a photo or a measured value where marked [P]/[M]; "I don't know" is an acceptable answer.

1. Logic analyzer: brand and model number? [P of label] Which software do you use (name/version)? Does the manual state its maximum sample rate with 8 channels, input voltage range, and whether it tolerates 5 V? Is it USB-isolated?
2. Multimeter: model? [P] Can you photograph it reading the ESP32 `3V3` pin and a USB 5 V rail? [M]
3. Arduino Uno: do you physically have an Uno R3 (not R4)? [P both sides]. What is printed on the big chip? What is the USB chip (square 16U2-looking chip near the USB-B, or a CH340)? Is it original or a clone?
4. STM32 Nucleo: which exact board? [P of the sticker and the board silkscreen, MCU print]. Do you know if its ST-LINK ever worked? Is the CN2 jumper fitted?
5. ESP32 controller: [P] of the module shield print and the whole board both sides. Do you know it is a "DevKit V1" with ESP32-WROOM-32? May the agent run read-only `esptool chip_id/flash_id` on `/dev/ttyUSB0`?
6. Buzzer: [P] markings; is there a "+" mark or a sticker? Any printed voltage? (Optional; leave disconnected.)
7. Do you have a second ESP32 DevKit (not the controller)? yes/no
8. Do you have an oscilloscope? model?
9. Parts: do you have any 74AHCT125 / 74LVC / other 3.3->5 V buffer ICs or a plain unidirectional level shifter? [P of markings] Do you have the 4-channel BSS138 module? Which FET for DUT_RST (BSS138 / 2N7002 / 2N7000 / other)? Resistor stock: which values of 1 k, 2 k, 10 k, 4.7 k, 100, 220? Do you have a USB meter?
10. USB: how many free PC USB ports or a powered hub? Is a Type-B and a micro/mini cable available for each board?
11. Do you have internet access for the agent to download datasheets (U-18), or can you provide PDFs?
12. May the project change the OLED to a removable header on SDA/SCL (DL-003 item 4)? May the HW-14 1 MHz source be a controller GPIO instead of the Nucleo (DL-003 item 12)?
13. Is there any existing wiring on the ESP32 controller right now (what is connected)? Please photograph before power-up.

## 13. Evidence index
| Claim | File |
|---|---|
| CP2102 on /dev/ttyUSB0 | host `udevadm` output (recorded in `docs/hardware/inventory.csv` INV-01; no stored file) |
| Pin/wiring maps (DESIGNED) | `docs/hardware/pin_map.md`, `wiring_tables.md` |
| Spec defects | `docs/decision_log.md` DL-003 |
| Register | `docs/verification_register.md` |
| Safety procedure | `docs/hardware/safety_checklist.md` |
| Datasheet limits (all UNVERIFIED) | `docs/hardware/datasheet_values.md` |
| Test templates | `results/test_evidence/ST0-01..03/` |

## 14. 2026-12-10 - Target changed to Nucleo (lead direction; DL-NUC01)
- The lead replaced the Arduino Uno with a NUCLEO-F446RE as the DUT. This is a stage-order deviation: the spec puts the Uno first (Stage 1) and the Nucleo in Stage 2. The Stage 1 (Uno) gate stays UNCLAIMED; no Uno evidence exists and none is implied. All new evidence is labelled Nucleo (board `nucleo`, profiles `nucleo_*`). The Uno-SPI extension builds (DL-SPI01) are retained but unused; NC-13 (Uno has no SPI) remains true and `uno_*` profiles still reject SPI.
- New wiring (3.3 V direct, no dividers): UART USART3 PC11/PC10 at 9600 8N1; SPI1 PA7/PA6/PA5 mode 0 MSB 100 kHz, soft CS on PB6 (EXTI); I2C addr 0x10 100 kHz; heartbeat PB5 (D4); common GND only. See `docs/hardware/pin_map.md` 3.1 and `wiring_tables.md` 8.5.A.
- PROBABLE WIRING ERROR to fix before powering I2C: the lead's table has SDA->PB8, SCL->PB9; F446 I2C1 is SCL=PB8, SDA=PB9 (from memory, verify), so GPIO21(SDA)->PB9(D14) and GPIO22(SCL)->PB8(D15).
- Target identity: still UNVERIFIED. Host `lsusb`: `0483:374b STMicroelectronics ST-LINK/V2.1`, iProduct "STM32 STLink", iSerial 066CFF525282494867244536, bcdDevice 1.00. The USB device is unconfigured (no /dev/ttyACM*), so openocd/st-info cannot open it. This shows an ST-LINK/V2.1 probe is on the bus, not that the target is an STM32F446RE (NC-01, U-06, U-07, U-08, U-11 stay BLOCKED).
- Software: `nucleo_spi` profile rate 1 MHz -> 100 kHz (Python model and golden vectors regenerated, parity re-checked); run_start now logs the transport's actual clock (DL-C04 resolved). Nothing flashed, no hardware touched, no capture.
