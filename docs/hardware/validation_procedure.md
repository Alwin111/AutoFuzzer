# Hardware validation procedure: NUCLEO-F446RE (default) or Uno R3 over UART, I2C, SPI (tools/hw_validate.py)

Target: `--target nucleo` (DEFAULT, 3.3 V both sides, identity 'NUCLEO-F446RE (lead-stated, UNVERIFIED until U-06 closes)', DL-NUC01) or `--target uno` (the original 5 V plan, kept; sections marked Uno). Nucleo and Uno records, summaries and evidence are never pooled: a record carries `target` (records without it are Uno records) and the gate refuses a record of the other target.

Status: procedure and tool are HOST_TESTED on a synthetic (SIM) controller only. Nothing has run on hardware; no result exists.
The tool never opens a serial port unless `--port` is given without `--sim`. Spec anchors: 10.4, 10.5, 11.3 (HW-02/04/10/11), 13.1, 19.4-19.6, 19.10, 20.3, 20.4, 22, 24.

## 0. Nucleo target (`--target nucleo`): wiring and gate

Wiring (lead-stated, I2C CORRECTED; nothing is built or measured): UART USART3 GPIO17->PC11, GPIO16<-PC10, 9600 8N1 (profile `nucleo_uart_9600`); SPI GPIO23->PA7, GPIO19<-PA6, GPIO18->PA5, GPIO5->PB6 (soft CS), mode 0, 100 kHz (`nucleo_spi`);
I2C addr 0x10, 100 kHz (`nucleo_i2c`), **GPIO21 (SDA)->PB9 (D14), GPIO22 (SCL)->PB8 (D15)** (the lead's original table had them swapped); heartbeat PB5 (D4)->GPIO26; common GND only. No divider/translator: the Uno 5 V checks do not apply.

| line id | ESP32 | Nucleo | direction | gates transmission |
|---|---|---|---|---|
| HB_PB5_GPIO26 | GPIO26 | PB5 (D4) | Nucleo -> ESP32 | yes (all protocols) |
| PC10_GPIO16 / GPIO17_PC11 | GPIO16 RX2 / GPIO17 TX2 | PC10 / PC11 | in / out | PC10_GPIO16 yes (UART); GPIO17_PC11 ELECTRICAL only |
| GPIO21_PB9 / GPIO22_PB8 | SDA / SCL | PB9 / PB8 | bidirectional | yes (I2C) |
| PA6_GPIO19 | GPIO19 MISO | PA6 | Nucleo -> ESP32 | yes (SPI) |
| GPIO23_PA7, GPIO18_PA5, GPIO5_PB6 | MOSI, SCK, CS | PA7, PA5, PB6 | ESP32 -> Nucleo | no |

The gate for protocol P (Nucleo) is open only if ALL hold (code: `evaluate_electrical`, `_nucleo_rails_and_extras`):
1. Record valid, hash-checked, attested (`I MEASURED THESE VALUES`), younger than 24 h, `target == nucleo`, `wiring_rev` matches if given.
2. Two photos exist and are sha256-hashed: wiring/DMM photo and IDENTITY photo (board sticker + MCU marking), plus the typed MCU marking. The photos are evidence for the human; identity stays UNVERIFIED until U-06 closes.
3. Ground Nucleo<->ESP32 <= 1 ohm.
4. Rails not joined: unpowered Nucleo 3V3<->ESP32 3V3 and Nucleo 5V<->ESP32 3V3 both OL or >= 100 kOhm; Nucleo alone powered: ESP32 3V3 pin <= 0.5 V (no back-feed); Nucleo 5V and ESP32 3V3 >= 1 V apart; ESP32 3V3 3.0-3.6 V; Nucleo 3V3 and IOREF 3.0-3.6 V (IOREF outside = safety failure).
5. Typed jumper answers: ST-LINK CN2 (ON/OFF; OFF is an advisory) and JP5 (must be U5V; E5V/NONE = safety failure; UNKNOWN blocks).
6. Every ESP32 input pin of P (DUT->ESP32 lines), measured with the Nucleo powered alone, has max_v <= 3.3 V and high_v in [2.5 V, max_v]. The measurement is still required although 3.3 V is expected: unknown/missing blocks only that protocol; a measured violation is a safety failure. Heartbeat gates every protocol.
7. I2C only: typed wiring-swap confirmation exactly `SDA GPIO21 PB9 D14 SCL GPIO22 PB8 D15` (case/punctuation-insensitive; anything else blocks I2C); NC-06 pull-up to 3V3 per line measured, 2-5 kOhm accepted, < 1.5 kOhm = safety failure (STOP), 1.5-2 kOhm or > 5 kOhm/open/unmeasured blocks; idle level of SDA and SCL >= 2.8 V with both boards powered (> 3.6 V = safety failure).
8. SPI only: MISO 10 kOhm pull-up status typed (FITTED_10K / NOT_FITTED / OTHER). UNKNOWN blocks SPI; NOT_FITTED/OTHER does not block but keeps ELECTRICAL_MEASURED at PARTIAL.
ESP32->Nucleo lines count for ELECTRICAL only (high_v >= 0.7 x measured Nucleo 3V3 as a working value from memory, max <= 3.6 V). All STM32 limits are from memory (UM1724/datasheet not read). Status rules, levels and result classes (sections 4-6) are unchanged and target-independent. Plans: `tools/plans/hwval/hwval_nucleo_{uart,i2c,spi}.yaml`.
Flow: `hw_validate.py instructions --target nucleo`, `confirm --target nucleo`, `run --target nucleo ...`; the SIM controller has the same `--target` (`BOARD`/`PROFILE` must match the target).

Everything below this line in sections 1-2 describes the **Uno** path (`--target uno`).

## 1. What this validates, in order (Uno table)

UART, then I2C, then SPI, one protocol phase at a time (`hw_validate.py run --protocol all` keeps that order). Wiring (the lead's plan):

| line id | ESP32 | Uno | direction | gates transmission |
|---|---|---|---|---|
| D3_GPIO17 | GPIO17 TX2 | D3 | ESP32 -> Uno | no (measured for ELECTRICAL level only) |
| D2_GPIO16 | GPIO16 RX2 | D2 | Uno -> ESP32 | yes (UART) |
| D4_GPIO26 | GPIO26 heartbeat | D4 | Uno -> ESP32 | yes (all protocols) |
| A4_GPIO21 / A5_GPIO22 | SDA / SCL | A4 / A5 | bidirectional, Uno can pull to 5 V | yes (I2C) |
| D12_GPIO19 | GPIO19 MISO | D12 | Uno -> ESP32 | yes (SPI) |
| GPIO23_D11, GPIO18_D13, GPIO5_D10 | MOSI, SCK, CS | D11, D13, D10 | ESP32 -> Uno | no |

"Grounds only" means no divider, buffer or translator is between the boards. An Uno output is 5 V logic. Expect the Uno -> ESP32 lines to FAIL the 3.3 V
check; the tool then keeps that protocol BLOCKED BY HARDWARE. Spec 20.3 requires a measured divider and a verified 3.3 V -> 5 V buffer; spec 20.4 a bidirectional translator.

## 2. Preflight gate (nothing transmits to the Uno without it)

1. `python tools/hw_validate.py instructions` prints exactly what to measure and where (also printed by `confirm`).
2. Human measures with a DMM and photographs the setup. The photo goes in `docs/hardware/photos/`.
3. `python tools/hw_validate.py confirm --out results/hardware_validation/confirmations` asks for the readings. The tool writes the JSON itself
   (`tool_written`, sha256 over the content, photo sha256). `UNKNOWN` is a legal answer and blocks the line. Typing `ABORT` stops.
4. The gate for protocol P is open only if ALL hold: record schema/hash valid and attested with the token `I MEASURED THESE VALUES`; photo file exists;
   record younger than 24 h; `wiring_rev` matches `--wiring-rev` if given; Uno GND <-> ESP32 GND <= 1.0 ohm; unpowered 5V<->3V3 resistance is OL or >= 100 kOhm;
   Uno 5V and ESP32 3V3 read different voltages (>= 1 V apart) and 3V3 is 3.0-3.6 V; every gating line of P has a measured `max_v` <= 3.3 V at the ESP32 pin
   and a measured `high_v` in [2.5 V, max_v]. Heartbeat D4->GPIO26 gates every protocol.
5. Missing or unknown values close the gate for the affected protocol only (others continue). A measured violation is a safety failure: status BLOCKED BY HARDWARE.
6. Enforcement is in code: `ControllerLink` raises `GateRefused` for START/DIAG/DUTRST/REPLAY/MINIMISE unless a passing gate is bound; the gate is re-checked immediately before each START.
   Non-transmitting CLI commands (VERSION, HELP, BOARD, PROTO, PROFILE, config, HBRAW, STATUS) are allowed before the gate. MODE wiring is never planned (it transmits on GPIO17).

## 3. Software-observable checks (never electrical)

Pin-map consistency (plan vs `firmware/esp32/src/config/pins.h`), CLI reachable, VERSION, BOARD/PROTO/PROFILE accepted, firmware capability audit (source reading: profile present,
transport not a stub, Uno DUT build present), heartbeat edge presence (HBRAW sampled 4 times; edge count must rise, overflow 0). Each result carries the note
"software-observable only; NOT electrical verification". `HBRAW` edges show the firmware saw toggling on GPIO26, nothing about its voltage.

## 4. Evidence levels and promotion rules (code: `compute_levels`, `compute_status`; tests: `tests/host/test_hw_validate.py`)

States per level: NOT_TESTED, PARTIAL, VERIFIED, FAILED. A level changes only on its own evidence.

| level | VERIFIED when | PARTIAL when | FAILED when |
|---|---|---|---|
| CONFIG_VERIFIED | pins.h matches plan AND controller accepted BOARD/PROTO/PROFILE AND VERSION read AND no firmware blocker | some, not all, of those | pin mismatch, controller rejected the config, or a firmware blocker exists |
| ELECTRICAL_MEASURED | gate open AND every line of the protocol (including ESP32->Uno lines, >= 0.6 x Uno 5V) measured and inside limits | some lines measured, others UNKNOWN | any measured violation (3.3 V, 2.5 V margin, grounds, rails) |
| COMMUNICATION_VERIFIED | >= 100 VALID-class frames in structurally valid runs, ALL PASS (ACK, matching SEQ), at least one gated valid run, not SIM | some VALID frames, but fewer than 100 or any loss | never set (loss is PARTIAL, reported with a Wilson interval) |
| FUNCTIONAL_VERIFIED | COMMUNICATION verified AND every category has FULL CLI coverage, state CLEAN (>= min trials confirmed, no anomaly) AND heartbeat edges observed | any category executed | never set (anomalies are listed, state ANOMALOUS) |

Final status, first matching rule:

1. measured safety limit failed -> BLOCKED BY HARDWARE
2. gate closed and nothing was transmitted -> BLOCKED BY HARDWARE
3. firmware blocker (or controller rejected the config) and communication not verified -> BLOCKED BY FIRMWARE
4. all four VERIFIED -> HARDWARE VERIFIED
5. CONFIG, COMMUNICATION, FUNCTIONAL verified (electrical not) -> FUNCTIONAL TESTING COMPLETED
6. CONFIG, COMMUNICATION verified -> COMMUNICATION VERIFIED
7. otherwise -> PARTIALLY VALIDATED

SIM runs never contribute to COMMUNICATION or FUNCTIONAL, their summaries carry `sim: true`, status `SIM - NOT A HARDWARE STATUS`.
"HARDWARE VERIFIED" here does NOT include logic-analyzer evidence; gates G1/G2 (spec 23) additionally need analyzer captures (HW-07, HW-10, HW-11).
A single hardware sign-off by this tool replaces none of them.

## 5. Test categories and what the CURRENT controller CLI can express

The controller CLI has no raw-frame command. Categories map to mutation classes drawn by `MODE valid_only | fuzz | random_bytes` (phase weights, spec 9.6.1).

| category | mapped to | CLI coverage |
|---|---|---|
| valid | VALID | FULL |
| invalid command byte | none | NONE (needs `TX <hex>`) |
| zero length | EMPTY | FULL |
| max length | MAX_LEN | FULL |
| oversize | OVERLENGTH (profile 45 B UART/SPI, 24 B I2C; within 19.4) | FULL |
| truncated | TRUNCATED | FULL |
| bad checksum | BAD_CHECKSUM | FULL |
| repeat | same seed re-run, tx byte streams compared | PARTIAL (needs `TX <hex> <count>` for same-frame repeat) |
| back-to-back | consecutive frames at profile interval | PARTIAL (needs `INTERVAL <ms>`) |
| random | RANDOM + MODE random_bytes | FULL |

BAD_HEADER, BAD_LEN, SEQ_JUMP also occur in fuzz runs and are recorded as extra classes. With the current firmware FUNCTIONAL_VERIFIED is therefore unreachable
(two categories not FULL): the best achievable status is COMMUNICATION VERIFIED. The other CLI gaps are listed in `FIRMWARE_CLI_GAPS` and `docs/agent_notes.md`.

## 6. Result classes (controller oracle -> lead's vocabulary)

| controller outcome | result | note |
|---|---|---|
| CONFORMS, expect ACK | PASS | |
| CONFORMS, expect NAK_* | REJECTED | detail NAK_LENGTH / NAK_CHECKSUM from the reply status. A NAK on malformed input is not a failure |
| EXPECTED_SILENCE | REJECTED | detail SILENT_DISCARD |
| SILENT_GAP | TIMEOUT | a timeout is not a crash; no hang is claimed without HEARTBEAT_LOSS |
| UNEXPECTED_REPLY / WRONG_STATUS / WRONG_SEQUENCE | UNEXPECTED_RESPONSE | original label kept in detail |
| TRANSPORT_ERROR | COMMUNICATION_ERROR | transport code kept (e.g. I2C address NACK); never a DUT verdict |
| HEARTBEAT_LOSS | TARGET_HANG | UNCONFIRMED if the run has heartbeat ISR overflow |
| RESET_DETECTED | TARGET_RESET | |
| AMBIGUOUS | UNCONFIRMED | reason kept: `AMBIGUOUS:SEQ_CONTAINS_SYNC` |
| LOGGER_INVALID, unknown label, missing outcome | UNCONFIRMED | |

Runs with structural invalidity (counter gap, flags without MEASUREMENT, log/heartbeat overflow, logger exit != 0, manifest mismatch) turn all their observations UNCONFIRMED
(`RUN_INVALID:...`). Transport-only invalidity (ABORTED_NO_DUT, >= 5 consecutive transport errors) keeps COMMUNICATION_ERROR results but contributes no promotion.

## 7. Run and persistence

```
. .venv/bin/activate
python tools/hw_validate.py audit [--target uno]         # static: pin map, firmware blockers (Nucleo: STM32 DUT sources), CLI gaps
python tools/hw_validate.py instructions                # what to measure
python tools/hw_validate.py confirm [--target uno]           # human step (default target nucleo), writes results/hardware_validation/confirmations/HWC-*.json
python tools/hw_validate.py run --protocol all --port /dev/ttyUSB0 --operator <name> --wiring-rev <label> --dut-fw "<DUT image id>" [--target uno]
python tools/hw_report.py --write                       # deliverables A-F from stored data
python tools/hw_validate.py run --sim --protocol all [--target uno]   # SIM only: results/simulation/hwval/
```
Before each protocol the tool asks you to type `CONFIRM DUT <proto>` once the matching DUT build is flashed (`tools/build_dut.py --board <nucleo|uno> --if <p> --fault 0 --upload`); it flashes nothing itself.
Raw runs: `data/raw/<run folder>` + `data/MANIFEST.csv` via `run_matrix` helpers (experiment id `HWVAL-<PROTO>-<run>`). Summaries and links: `results/hardware_validation/` (see its README), unique timestamped names,
never overwritten. Plans: `tools/plans/hwval/hwval_{uart,i2c,spi}.yaml` (a subdirectory, because `run_matrix.list_plans()` globs `tools/plans/*.yaml` and its tests require every file there to be a run_matrix plan).
Opening the controller port toggles DTR/RTS on common USB-UART bridges and resets the ESP32; the tool waits 2.5 s per open.

## 8. Known limits

No firmware was changed. Nucleo: the static audit reads firmware/dut/stm32/src and reports a blocker for any protocol with no source there (on 2026-12-11 the audit found none; a name match, not proof the DUT code works). Uno: SPI on the Uno currently stops at the controller: no `uno_spi` profile, SPI transport stub (see `audit`). Replay and minimisation are not run (reset path HW-06 unvalidated). No analyzer capture,
no scope. Heartbeat is checked for edges, not period (HW-01/HW-05 are analyzer tests). `tools/run_matrix.py exchange()` cannot read the controller's `#`-prefixed idle replies (see agent_notes); hw_validate has its own parser.
