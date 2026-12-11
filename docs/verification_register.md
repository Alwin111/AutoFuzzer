# Verification register (from MASTER_SPECIFICATION §14, U-01..U-20)

Created: 2026-12-10 (Stage 0). Status values: OPEN = not yet closed, work can proceed; BLOCKED = cannot progress until a named person/hardware/stage condition is met; CLOSED = evidence file exists and was reviewed. **No item is CLOSED.** Items needing physical evidence cannot be closed by software or by an approval (DL-001 limit). Each closure must record: date (UTC), evidence file path, decision taken, reviewer.

Closing procedures below are the spec §14 steps, restated exactly enough to execute; deviations are flagged. "Human" = builder action; "Agent" = software-only action.

Summary: 0 CLOSED, 13 OPEN (U-01..U-05, U-09, U-10, U-13, U-15, U-16, U-18, U-19, U-20), 7 BLOCKED (U-06, U-07, U-08, U-11, U-12, U-14, U-17).

| ID | Topic | Needed by | Status | Who | Blocking reason / current state |
|---|---|---|---|---|---|
| U-01 | Logic analyzer model/capabilities | Stage 0 | OPEN | Human then Agent | model UNKNOWN; only "8 ch, advertised 24 MHz" known |
| U-02 | Multimeter | Stage 0 | OPEN | Human | builder says available; sanity photo missing |
| U-03 | Buzzer type | Stage 1 (optional) | OPEN | Human | unidentified; `AF_BUZZER=NONE` |
| U-04 | Second ESP32 exists? | optional | OPEN | Human | question unanswered |
| U-05 | Controller is WROOM-32 | Stage 0 | OPEN | Human (+ Agent esptool) | CP2102 seen on host only; module UNKNOWN |
| U-06 | Nucleo health / ST-LINK | Stage 2 | BLOCKED | Human | Stage 2 gate; Nucleo model UNKNOWN. 2026-12-10: target is now the Nucleo (DL-NUC01). Host sees ST-LINK/V2.1 0483:374b (serial 066CFF525282494867244536) but the USB device is unconfigured (no ttyACM, openocd/st-info cannot open it): probe presence only, target MCU/board identity NOT established. Still BLOCKED |
| U-07 | Nucleo header pin positions | Stage 2 | BLOCKED | Human + analyzer | needs Nucleo identity, U-01, U-06. 2026-12-10: pin set CHANGED by lead to PC10/PC11 (USART3), PA5/6/7, PB6, PB5, PB8/PB9: all PC10/PC11 header positions (Morpho, no Arduino label) must be toggle-tested; I2C pair swap warning (pin_map 3.1) |
| U-08 | STM32F446 SPI1 AF / SPI slave | Stage 2 | BLOCKED | Agent (datasheet) + Human | datasheet lookup is software-only, but conclusion needs board + capture. 2026-12-10: SPI1 now PA5/PA6/PA7 (AF5, from memory), 100 kHz; PA5 doubles as LD2; USART3 PC10/PC11 AF7 and I2C1 PB8=SCL/PB9=SDA also to be checked in the AF table (DS-24) |
| U-09 | 45 legacy tests | Stage 0 | OPEN | Agent | software only; result not yet recorded in `results/test_evidence/UT-14/` |
| U-10 | Arduino-ESP32 core behaviour | Stage 0 (Wire) / Stage 2 (SPI) | OPEN | Agent (Wire), Human+analyzer (SPI clock) | depends on U-16 build |
| U-11 | STM32duino Wire pins/buffer | Stage 2 | BLOCKED | Human + analyzer | Stage 2 hardware. 2026-12-10: lead's table put SDA on PB8/SCL on PB9; F446 I2C1 is SCL=PB8/SDA=PB9 (from memory, verify): probable wiring error flagged |
| U-12 | OLED address, pull-ups, bus capacitance | Stage 1 (but §8.8 step 3 uses it in Stage 0) | BLOCKED | Human | needs assembled OLED bus, DMM, scanner firmware |
| U-13 | Arduino Nano | optional | OPEN | Human | optional; not on critical path |
| U-14 | `.noinit` retention | Stage 1, 2 | BLOCKED | Human + Agent | needs DUT, reset wiring, firmware |
| U-15 | TP4056 protection ICs | Stage 3 optional | OPEN | Human | optional (NC-14) |
| U-16 | Clean build, pinned versions | Stage 0 | OPEN | Agent | partial logs exist in `results/test_evidence/ST0-04/` (not reviewed here); not closed |
| U-17 | BSS138 module pinout/pull-ups | Stage 1 | BLOCKED | Human | module in hand? UNKNOWN |
| U-18 | Datasheet limits | Stage 0 | OPEN | Agent (if internet) / Human (PDFs) | `docs/hardware/datasheet_values.md` all UNVERIFIED |
| U-19 | Reference authenticity | Stage 3 (start earlier) | OPEN | Agent | software/online only |
| U-20 | Uno exact model/availability | Stage 0 answer, Stage 1 start | OPEN | Human | availability UNKNOWN |

---

## U-01 Logic analyzer model and capabilities — OPEN
- Needed by: Stage 0 (before first Stage 1 capture). Note spec conflict: HW-14 (the 1 MHz test) needs a Nucleo (U-06) -> see DL-003 item 12; HW-14 needs a lead-approved alternate source if the Nucleo is not yet usable.
- Known: 8 channels, "advertised 24 MHz" (builder). Everything else UNKNOWN. Advertised rate is not verified rate (§20.2).
- Closing procedure: (1) Human: give brand/model, a photo of the body label, and the manual/software name. Agent reads the manual for channels, max sample rate per channel count, input voltage range, threshold options, USB isolation. (2) HW-14: a known 1 MHz square wave on a 3.3 V pin (Nucleo PA9 per spec; alternatives need approval), captured at the intended rate; measured frequency within 5 %. (3) Capture a 115200-baud UART frame from the controller (TX only, loopback jumper off) and decode it.
- Evidence: manual excerpt (page), capture file, measured frequency, decoded UART bytes.
- Decision depending: max SPI clock `floor(f_s/4)` in {1,2,4} MHz (§10.3), channel plan, whether 5 V taps allowed, whether EV-05(b) fits.
- After: write `f_s`, channel count, voltage tolerance into `docs/hardware/datasheet_values.md`.
- Closure record: date ____ evidence ____ decision ____

## U-02 Multimeter availability — OPEN
- Known: builder states a DMM is available (model UNKNOWN). Not yet sanity checked.
- Closing procedure: Human: photo of meter model; photo of the meter reading the controller `3V3` pin (~3.3 V) and a USB 5 V rail. Both with only that board powered.
- Evidence: photos.
- Decision: HW-02, HW-03, U-12, U-15. Without it the Uno level interface and the battery option must NOT be built.
- If absent: Stage 1 cannot start; need a meter or written approval of Nucleo-first order (decision log).
- Closure record: ____

## U-03 Buzzer type — OPEN (optional)
- Closing procedure: §8.7 steps 1-4: photograph markings; unpowered resistance; tone test with 100 ohm from 3V3 for 1 s; record in `docs/hardware/buzzer_identification.md` (type, rated V, polarity, coil resistance); then set `AF_BUZZER`. Until done: disconnected, `AF_BUZZER=NONE`.
- Closure record: ____

## U-04 Second ESP32 exists? — OPEN (optional)
- Closing procedure: Human answers "Do you have a second ESP32 DevKit (not the controller)?" Yes/no recorded. No -> `dut/esp32` and cell `esp32_uart` omitted, acceptance unaffected.

## U-05 Controller module is WROOM-32 — OPEN
- Known: host sees a Silicon Labs CP2102 bridge on /dev/ttyUSB0. NOT proof of module (WROOM-32 vs WROVER).
- Closing procedure: (a) Human: photo of module shield marking. (b) `esptool.py --port /dev/ttyUSB0 chip_id` and `flash_id` (read-only commands; installing esptool needs `pip install esptool` or the PlatformIO tool package). Output must show ESP32-D0WD... and no "Embedded PSRAM".
- Evidence: command output file + photo.
- If PSRAM present: stop, report, remap Serial2, update `pins.h`, pin tables, this register, repeat.
- Closure record: ____

## U-06 Nucleo health (ST-LINK identification fault) — BLOCKED (Stage 2)
- Blocking: Nucleo model UNKNOWN; Stage 2 gate; hardware needed.
- Procedure: (1) plug in alone; expect USB mass-storage + COM port. (2) `pio run -d firmware/dut/stm32 -e nucleo_uart -t upload` (stlink). On failure: update ST-LINK drivers/firmware, another cable/port. (3) Check jumpers: both CN2 fitted, JP5 per UM1724 (verify; spec cross-ref "[U-07]"). (4) Toggle sketch on PB5 captured on analyzer.
- Evidence: upload log + capture. Fail -> Stage 2 stops; builder chooses per §8.1 (repair/replace; approve Uno-SPI addendum; close at Stage 1+3 with SPI not validated). Agent never chooses silently.

## U-07 Nucleo header pin positions — BLOCKED (Stage 2)
- Procedure: read silkscreen D2/D4/D8, RESET; one-pin toggle (`firmware/tools/level_test/nucleo`) for PA9, PA10, PB5, PA7, PA6, PB3, PA4, PB7, PB6, each observed on the analyzer at the intended header pin; NRST: jumper header pin to GND, board must reset (jumper only to GND, never to a supply).
- Evidence: table in `docs/hardware/pin_map.md` (signal, MCU pin, header label, capture file). Update 8.5.A; never connect a signal whose test failed.
- Note: PB7 label UNKNOWN (DL-003 item 7).

## U-08 STM32F446 SPI1 AF on PB3 etc. — BLOCKED (Stage 2)
- Procedure: locate PB3, PA4, PA6, PA7 in the STM32F446 datasheet AF table (expect SPI1 AF5) [Agent, needs datasheet]; build the SPI slave; drive at 1 MHz; capture CS/SCK/MOSI/MISO [Human/hardware].
- Fallback if a pin lacks SPI1 AF: PA5 as SCK, accept LED flicker, document.

## U-09 Do the 45 legacy tests pass? — OPEN (software only)
- Procedure: clean venv; `pytest tests -v`; save output to `results/test_evidence/UT-14/pytest.txt`. Failures triaged (fix model or test, never drop silently). The spec path `tests/` is the legacy test location only if still present after repo reorganisation - state the exact command and path used.
- Closure requires the saved output; not done.

## U-10 Arduino-ESP32 core behaviour — OPEN
- Procedure: after first clean build `pio pkg list`; read `Wire.endTransmission` return code docs for that core version; for SPI run HW-10 and measure clock per `SPISettings` (Stage 2, needs analyzer).
- Evidence: `docs/build_info.md`, captures. Decision: I²C error codes logged, allowed SPI rates, LEDC wrapper (core 2.x vs 3.x API).

## U-11 STM32duino Wire pins and slave buffer — BLOCKED (Stage 2)
- Procedure: `Wire.setSDA(PB7); Wire.setSCL(PB6);` before `Wire.begin(0x10)` (default for nucleo_f446re is PB9/PB8 per spec - to verify); analyzer ACK on header pins; 30-byte frame fully received. Evidence: capture of address ACK and 30 data bytes. Decision D-18.

## U-12 OLED address, pull-ups, bus capacitance — BLOCKED (needs assembled bus)
- Procedure: (1) ALL power off, resistance SDA->3V3 and SCL->3V3 on the assembled bus (OLED connected, DUT disconnected). (2) I²C scanner sketch: record OLED address. (3) Compute `Req = 1/sum(1/Ri)`; target 2-5 kohm total; >10 kohm add 4.7 kohm per line to 3V3; <1.5 kohm remove/lift module pull-ups. (4) Analyzer on SDA/SCL at 100 kHz: rise edges square.
- Evidence: table of measured values, scanner output. Decision: pull-up resistors, address constant. Update `pins.h`, wiring_tables.md.
- Spec conflict: Needed-by Stage 1 vs §8.8 step 3 (Stage 0). Until measured: do not fit I²C pull-ups.

## U-13 Arduino Nano — OPEN (optional)
- Procedure: try `board = nanoatmega328new` then `nanoatmega328`; record USB-serial chip; measure 5V pin. Evidence: upload log, photo, reading. Not on critical path.

## U-14 `.noinit` retention — BLOCKED (needs DUT, reset wiring)
- Procedure (HW-13): flash F0, read DIAG (`boot=n`), pulse `DUT_RST`, read DIAG again, repeat 20 times; also after a power cycle. Evidence: boot +1 per reset, `fcount` retained, boot reset to 1 after power loss. If not retained on AVR: EEPROM wear-aware fallback, report limitation.

## U-15 TP4056 module protection ICs — OPEN (optional, NC-14)
- Procedure: photo showing DW01 and 8205 ICs; confirm OUT+/OUT- separate from BAT+/BAT-. Unprotected -> do not use with a bare cell.

## U-16 Clean build and resolved versions — OPEN
- Procedure: fresh clone; `pio run -e measurement` and each DUT env; `pio pkg list > docs/build_info.md`; pin versions in ini files; rebuild. Evidence: build logs, pinned files. Fix compile errors (LEDC API, Preferences) first.
- Existing partial logs: `results/test_evidence/ST0-04/*.log` (legacy builds; reviewer must decide if they count; not closed here).

## U-17 BSS138 level-shifter module pinout/pull-ups — BLOCKED (module not confirmed)
- Procedure: read silkscreen (LV, HV, GND, LV1..4, HV1..4); power OFF: resistance each LV channel to LV and each HV channel to HV (expect ~10 kohm). Evidence: table. Add 10 kohm on any channel lacking a pull-up.

## U-18 Datasheet limits used for pass/fail — OPEN
- Procedure: obtain PDFs (ESP32 DC characteristics: abs-max input voltage, VIH/VIL, source/sink current; ATmega328P VIH at VCC=5 V; AMS1117-3.3 dropout; STM32/Nucleo as needed; 74AHCT125-class buffer; BSS138; SSD1306); copy exact values with page numbers into `docs/hardware/datasheet_values.md`; update HW-02 thresholds if they differ from the working values (3.6 V max, 0.75xVDD VIH, 0.6xVCC AVR VIH, ~1.1 V dropout, ~10 mA/LED pin).
- Current: every value UNVERIFIED. If any value stricter than assumed: redesign before powering.

## U-19 Reference authenticity — OPEN (software/online)
- Procedure: resolve each of the 31 references via doi.org/Crossref/publisher; check arXiv `2102.12345`; confirm 2026 conference citations; remove unverifiable. Evidence: `docs/paper/reference_audit.csv`. Not started by this task.

## U-20 Arduino Uno exact model and availability — OPEN
- Procedure: (1) Human: "Do you physically have an Arduino Uno R3?" (2) Photograph both sides; read silkscreen UNO/R3|R4 and MCU marking (ATmega328P). (3) Identify USB-serial chip (ATmega16U2 or CH340). (4) Plug in alone; `pio device list`; upload Blink with `board = uno`. (5) DMM on the 5V pin, USB powered, record. (6) Record physical positions of D2, D3, D4, A4, A5, RESET, 5V, GND in `pin_map.md`. (7) One-pin toggle test (`firmware/tools/level_test/uno`) on D2 and D4 observed on the analyzer.
- R4 or non-ATmega328P: stop and ask. No Uno: ask; Nano only with written approval after U-13, relabelled `nano`.
- Note: steps 4 and 7 involve uploading firmware - these are Agent/human tasks later, not part of this documentation task.
