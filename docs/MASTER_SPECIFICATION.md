# AUTOFUZZER — FINAL MASTER DEVELOPMENT SPECIFICATION

**Version 3.0 | 10 December 2026 | Normative implementation handover**  
**Status:** Design specification. No firmware build, physical experiment, datasheet verification, or hardware validation is claimed by this document.

> **Authority and precedence.** This document consolidates v2.1 and the project requirements supplied with this handover. The normative clarifications in Sections 19–25 override any conflicting statement in the inherited v2.1 material. The inherited sections remain useful design detail, but must be read through these corrections. Unknown physical facts remain conditional gates; they are not guessed.

## Executive implementation directive

Build a real ESP32-based hardware-in-the-loop protocol fuzzer. The ESP32 DevKit V1 / ESP32-WROOM-32 is the controller, never a DUT in the required campaign sequence. Test one external DUT at a time in this order: **Stage 0 preparation → Stage 1 Arduino Uno R3 (UART, I²C) → Stage 2 STM32 Nucleo (UART, SPI, I²C) → Stage 3 integrated controller regression → optional Stage 4 Arduino Nano.** Do not substitute Nano for Uno without written approval. Do not declare an interface hardware-validated from compilation, simulation, loopback, or a logic-analyzer screenshot alone.

### Non-negotiable engineering rules

1. The physical board marking and MCU part number govern the pin map, not a guessed product name. In particular, the Nucleo-F446RE pin table inherited below is conditional until its exact model and header mapping are verified.
2. ESP32 GPIOs are 3.3 V domain and must never receive a 5 V signal directly. Every DUT-to-controller 5 V signal must be divided or level-shifted and measured before connection.
3. Power the controller and DUT independently from their own regulated USB supplies during measurement. Join grounds. Do not power one board from the other. Portable battery operation is optional and excluded from the validation critical path.
4. TP4056 is a single-cell charger, not a 5 V boost converter. Its battery/output node is cell voltage. A separate regulated boost stage is required if a portable 5 V rail is built.
5. The original frame check is an XOR checksum, not a CRC. Use the term `XOR_CHECKSUM` in new code and logs; retain `BAD_CRC` only as a compatibility alias if required.
6. A bus-level ACK is not proof of application-level correctness. Record physical transport status and parsed application reply separately.
7. Exact replay sends stored bytes exactly as captured. Minimisation creates a derived candidate and must never overwrite the original failure record.
8. The heartbeat indicates liveness only. It does not prove correct execution, data integrity, or absence of silent corruption.
9. Seeded faults are synthetic diagnostic stimuli. They measure detection sensitivity against known injected conditions, not real-world vulnerability prevalence.
10. Any missing instrument, unknown part, unsafe voltage, or failed stage gate blocks only the dependent activity; do not silently bypass it.

## Normative correction register (overrides v2.1 where noted)

| ID | Topic | Normative resolution | Consequence |
|---|---|---|---|
| NC-01 | Nucleo identity | “STM32 Nucleo” is confirmed available; exact Nucleo SKU, MCU marking, board revision, ST-LINK and header mapping are unknown until Stage 0 inventory. | Use the F446RE mapping only if the board is confirmed NUCLEO-F446RE and every alternate function is checked. Otherwise generate a board-specific verified pin map before wiring. |
| NC-02 | Uno identity | Uno R3 is the mandatory first DUT. Confirm ATmega328P and R3; Uno R4 is unsupported by this plan. | If no R3 is physically available, stop and ask. Nano is not a silent replacement. |
| NC-03 | Uno UART level shift | The BSS138 bidirectional MOSFET module is principally intended for open-drain buses; it is not the preferred push-pull UART translator. | Use a 5 V-tolerant unidirectional buffer/translator (e.g. 74AHCT125 for 3.3 V→5 V if its selected part datasheet guarantees VIH; divider or 5 V-tolerant buffer for 5 V→3.3 V) or the specified resistor divider on each 5 V→ESP32 line. Confirm exact device limits. Reserve BSS138 for I²C. |
| NC-04 | Uno UART profile | SoftwareSerial on D2/D3 at 9600 8N1 is the baseline. Do not assume 115200 reliability on AVR SoftwareSerial. | Uno profile fixed at 9600; no Uno UART comparison at 115200. Use Nucleo 9600 matched profile for board comparison. |
| NC-05 | I²C shared OLED bus | OLED at 0x3C/0x3D can load/ACK the shared bus even if UI refresh is paused. | DUT address remains 0x10; record OLED address, isolate OLED electrically during DUT I²C validation if it changes bus loading or creates ambiguity. Do not treat display pause as electrical disconnect. |
| NC-06 | I²C pullups | Never parallel arbitrary pullups without calculating effective resistance. | Measure unpowered resistance and powered idle levels; calculate equivalent Rp and verify rise time at 100 kHz. Use 3.3 V pullups on ESP32 side and 5 V pullups only on the isolated high side of a suitable bidirectional translator. |
| NC-07 | SPI reply | The write-then-read transaction model is retained, but response-ready state must be explicitly implemented in DUT firmware. | Slave must stage the response after CS rising edge and expose it on the following read transaction; include a bounded inter-transaction gap and stale-response clearing. |
| NC-08 | Frame parsing | A parser must bound LEN before indexing/copying and must recover after malformed/truncated input. | No unbounded allocation; reject `LEN > maxPayload` immediately; parser timeout and resynchronisation are explicit. |
| NC-09 | Heartbeat ISR | ISR ring buffer can overflow and GPIO edge filtering must not hide legitimate edges. | ISR only timestamps/updates atomic state; use overflow counter; foreground computes liveness. Report overflow as invalid instrumentation, not DUT failure. |
| NC-10 | Recovery/reset | Reset assertion polarity and pulse width are board-specific. | Verify with board manual and measurement; use open-drain/low-side pull-down only when reset pin semantics are confirmed. Never drive NRST/RESET high from ESP32. |
| NC-11 | Failure event | A timeout is not automatically a DUT failure when the transaction class expects silence or transport failed. | Classify expected silence, transport fault, parser timeout, application nonconformance, heartbeat loss and reset separately. |
| NC-12 | `BAD_LEN` | A `LEN=0xFF` test must not transmit an arbitrary payload/XOR and then assume one universal NAK. | Expected response is specified per DUT parser contract: NAK-length if parser reaches semantic validation; otherwise timeout/close is recorded as implementation outcome. Ground-truth and oracle table must match the exact test vector. |
| NC-13 | SPI/I²C on Uno | Required Stage 1 interfaces are UART and I²C only. | SPI claims belong to Stage 2 Nucleo only. |
| NC-14 | Portable power | Optional and non-critical. | Omit until protected cell, charger protection, boost regulator, thermal/current limits and power-path behaviour are verified. A Schottky diode alone does not prove safe USB/boost power OR-ing. |
| NC-15 | Evidence vocabulary | Separate `DESIGNED`, `COMPILED`, `HOST_TESTED`, `LOOPBACK_TESTED`, `HARDWARE_TESTED`, `EXPERIMENTALLY_EVALUATED`. | Each claim in README/report must carry one of these states and evidence path. |


# Inherited v2.1 technical baseline (read subject to Sections 19–25)

# Table of contents

- **1. Document control and how to use this document**
    - 1.1 Evidence tags
    - 1.2 Audit coverage and honesty statement
    - 1.3 Reading order for Agent 2
- **2. Project understanding, final problem statement, objectives**
    - 2.1 In simple language
    - 2.2 Technical summary
    - 2.3 Final problem statement
    - 2.4 Objectives
    - 2.5 Research contribution (defensible framing)
- **3. Repository audit**
    - 3.1 Inventory and verdicts
    - 3.2 Per-file audit (ESP32 firmware and DUTs)
    - 3.3 Dependency and data flow
- **4. Paper and dataset audit — inconsistency register**
- **5. Additional repository features**
- **6. Final design decisions**
- **7. Final system architecture**
    - 7.1 Control flow
    - 7.2 Per-test-case data flow
    - 7.3 Block responsibilities
    - 7.4 Working principle
- **8. Hardware specification**
    - 8.1 Board roles and implementation stages (final)
    - 8.2 Bill of materials
    - 8.3 Power architecture (final)
    - 8.4 Controller pin map (target `config/pins.h`)
    - 8.5 Connection tables
    - 8.6 Level translation and protection (final)
    - 8.7 Buzzer: identification and implementation (U-03)
    - 8.8 Assembly procedure (staged)
- **9. Software and firmware specification**
    - 9.1 Toolchain, environments, build commands
    - 9.2 Shared definitions (reference API; names are normative)
    - 9.3 File-by-file specification: ESP32 controller (`firmware/esp32/`)
    - 9.4 DUT reference firmware (`firmware/dut/`)
    - 9.5 Host tools and Python reference model
    - 9.6 Algorithm specifications
    - 9.7 Log schema (JSONL, one object per line; `n` strictly increasing; `t_us` controller time)
    - 9.8 Serial CLI
    - 9.9 Firmware execution sequence
- **10. Test equipment and logic-analyzer procedures**
    - 10.1 Equipment and roles
    - 10.2 Logic-analyzer capture procedure (vendor-neutral)
    - 10.3 Verified-bandwidth rule
    - 10.4 What can and cannot be established
    - 10.5 Static level test (HW-02) — procedure without an oscilloscope
- **11. Test plan: unit, integration, algorithm and hardware tests**
    - 11.1 Unit tests
    - 11.2 Integration and algorithm tests
    - 11.3 Hardware tests
    - 11.4 End-to-end tests
    - 11.5 Pipeline verification tests (result-generation chain)
    - 11.6 Test-to-stage mapping
- **12. Experiments (real hardware only, executed stage by stage)**
    - 12.1 Interface validation (EV-00), run first in each stage
    - 12.2 EV-01 seeded-fault sensitivity (per stage, own cells)
    - 12.3 EV-02 baselines (full in Stage 1 on U1; reduced replication in Stage 2 on S1)
    - 12.4 EV-03 reference campaigns on clean DUTs
    - 12.5 EV-04 determinism and replay exactness
    - 12.6 EV-05 oracle quality
    - 12.7 EV-06 cross-board comparison (Stage 2)
    - 12.8 EV-R regression (Stage 3)
    - 12.9 What may enter a research paper
- **13. Data collection, storage and repository**
    - 13.1 Data policy
    - 13.2 Repository structure
    - 13.3 README requirements
- **14. Unresolved Verification Register**
- **15. Staged execution plan and Agent 2 workflow**
    - 15.1 Principles
    - 15.2 Stage overview
    - 15.3 Universal stage-completion requirements (apply to G1, G2, G3; G0 uses the subset marked in 15.2)
    - 15.6 Stage 0 — Preparation (no DUT)
    - 15.7 Stage 1 — Arduino Uno (UART + I²C)
    - 15.8 Failure handling, regression rule, optimisation
    - 15.9 Stage 2 — STM32 Nucleo (UART + SPI + I²C)
    - 15.10 Stage 3 — ESP32 controller integration
    - 15.11 Human interaction points
    - 15.12 Rules and handover instructions for Agent 2 — AUTONOMOUS PROJECT DEVELOPMENT
- **16. Final technical write-up (to be produced by Agent 2)**
- **17. Acceptance criteria, limitations, risks**
    - 17.1 Stage gates (each requires SC-1…SC-10 of Section 15.3 and builder sign-off)
    - 17.2 Known limitations
    - 17.3 Risks
- **18. Final self-audit (as Agent 2 reading this document)**


# 1. Document control and how to use this document

**Audience.** Agent 2, an autonomous AI engineering agent, plus the human builder. **Authority.** This document is the primary technical reference. `AutoFuzzer.pdf` and `AutoFuzzer-main.zip` are supporting references only; where they disagree with this document, follow this document and record the disagreement in `docs/decision_log.md`.

**What changed from v1.0** (the earlier draft): the builder's answers are incorporated (no original raw logs exist; buzzer type unknown; physical boards = Arduino Nano [later clarified: the first DUT is to be an Arduino Uno, U-20], ESP32, STM32 Nucleo; a logic analyzer is available, an oscilloscope is not confirmed). Every remaining decision that could be closed by analysis has been closed. Every item that genuinely needs a physical check is in the **Unresolved Verification Register (Section 14)** with exact steps.

**What changed in v2.1 (this version).** (1) Development and validation are now **strictly sequential, one DUT board at a time**: Stage 0 preparation → **Stage 1 Arduino Uno** (UART + I²C) → **Stage 2 STM32 Nucleo** (UART + SPI + I²C, compared with the Uno) → **Stage 3 ESP32 controller integration**. Each stage has a gate that cannot be passed by compilation alone (Section 15). (2) The **Arduino Uno and Arduino Nano are distinct boards** and are never treated as interchangeable (Section 8.1.1); the Uno is the Stage 1 target subject to confirming its exact model (U-20); the Nano becomes an optional supplementary DUT outside the stages. (3) This is still **one** consolidated specification: all three board configurations, hardware, software, tests, experiments, acceptance criteria and handover instructions are in this document; there are no per-board documents. (4) Every unresolved item (U-01…U-20) is retained with its verification procedure; each now carries a "Needed by" stage and updated dependencies.

## 1.1 Evidence tags

| Tag | Meaning |
|---|---|
| **[V]** | Verified by reading the repository source |
| **[R]** | Reported only in paper/README, not reproducible |
| **[X]** | Contradicted by another input |
| **[D]** | Design decision made by this specification |
| **[U-nn]** | Unresolved; see register entry U-nn (cause, equipment, steps, evidence, dependent decision, follow-up) |

## 1.2 Audit coverage and honesty statement

Read in full or in the relevant parts: ESP32 `core/`, `protocols/`, `monitoring/`, `main.cpp` logic; Nano and STM32 DUT firmware; `tests/test_core.py` (structure; 45 test functions counted); all 106 report files (parsed programmatically); `research_validation/`, `docs/*.md`, `docs/hardware/*.md`. Skimmed only: UI rendering code, PC companion and web dashboard, repository PDFs, generated guides. **Not done in this analysis:** compiling any firmware, executing the 45 tests, reading datasheets online, verifying references. These are Agent 2 tasks (Section 15) and are tracked in Section 14.

## 1.3 Reading order for Agent 2

Sections 2–6 (what and why) → **15 (staged plan; this controls the order of all other work)** → 8 (hardware) → 9 (software) → 10–12 (tests and experiments) → 14 (register). Section 4 explains why nothing from the old dataset may be reused.

# 2. Project understanding, final problem statement, objectives

## 2.1 In simple language

Devices such as sensor boards and motor controllers contain firmware that reads messages over three common wire protocols: UART, SPI and I²C. Normal testing sends only correct messages. AutoFuzzer is a small ESP32-based box that is wired to a chip under test (the **DUT**) and automatically sends thousands of deliberately damaged messages. It watches whether the DUT answers the way a correct parser should and whether a "heartbeat" wire from the DUT keeps toggling. If the heartbeat stops, the DUT's main loop has hung; the box saves the exact message sequence, can replay it, and can shrink it to a minimal trigger.

## 2.2 Technical summary

- **Controller:** ESP32 DevKit V1 (WROOM-32), Arduino framework, PlatformIO. **[V]**
- **Frame:** `0xA5 | CMD | LEN | SEQ_L | SEQ_H | PAYLOAD[LEN] | XOR`, reply `0x5A | SEQ_L | SEQ_H | STATUS` (0x00 ACK, 0x02 NAK-length, 0x03 NAK-checksum). **[V]**
- **Test generation:** xorshift32 PRNG; 10 mutation classes; 7 time phases (6 × 5 s then freeform); optional adaptive weights. **[V]**
- **Oracles (final):** (1) conformance of reply against the expected reply per class, (2) heartbeat liveness (GPIO edge timing), (3) DUT diagnostic frame (`CMD 0x02`) reporting boot counter and seeded-fault ground truth. **[D]**
- **Post-failure workflow:** exact byte replay (cold and warm) and delta-debugging (ddmin) minimisation. **[D]**
- **Implemented end to end today:** UART only. SPI and I²C transmit code exists but there is no SPI target firmware and no reply handling. **[V]**

## 2.3 Final problem statement

Provide a self-contained, low-cost hardware tool that injects deterministic malformed frames into a **real** target over UART, SPI and I²C, detects loss of liveness, resets and protocol non-conformance, and preserves enough information to replay and minimise each event — and **measure**, on real hardware with seeded faults, how well it does so.

## 2.4 Objectives

| ID | Objective | Verified by |
|---|---|---|
| O1 | Same seed + same build ⇒ byte-identical frame stream | UT-01/02, IT-01, EV-04 |
| O2 | Replay transmits the stored bytes exactly | UT-10, HW-07, EV-04 |
| O3 | Oracle separates expected NAKs from unexpected behaviour | UT-08, AT-03 |
| O4 | Measured trigger rate, detection rate and time-to-detection for seeded faults on physical DUTs with confidence intervals | EV-01 |
| O5 | Comparison against valid-only and random-byte baselines | EV-02 |
| O6 | Every reported number traceable to a raw log with commit hash | Section 13 |
| O7 | SPI and I²C validated against real DUT firmware that returns application-level replies | HW-10, HW-11, E2E-03/04 |
| O8 | Development and validation proceed one DUT at a time (Uno → Nucleo → integration), each stage closed by a gate with documented evidence | Section 15 |

## 2.5 Research contribution (defensible framing)

(1) A standalone ESP32 hardware-in-the-loop harness with deterministic, replayable cases; (2) an oracle combining conformance, liveness and a diagnostic channel, with its false-event rate and latency measured; (3) measured sensitivity on seeded faults (synthetic; disclosed as such); (4) an explicit limitations section (no coverage, no silent-corruption detection). The paper must **not** claim efficiency or security assurance.

# 3. Repository audit

## 3.1 Inventory and verdicts

| Path | Content | Verdict |
|---|---|---|
| `firmware/esp32/` | Controller (PlatformIO, Arduino) | Core; reusable with fixes |
| `firmware/nano/`, `firmware/stm32/` | DUT firmware | Nano reusable with changes; STM32 incorrect |
| `tests/test_core.py` | 45 pytest functions over a Python re-implementation | Valid as model tests only |
| `reports/` | 41 UART + 37 SPI + 28 I²C reports | **Unusable as evidence** (Section 4) |
| `research_validation/` | Simulator, run templates, corrected paper draft | Scaffolding only; contains errors |
| `docs/` | Wiring, protocol, hardware spec, challenges, plans, PDFs | Mixed accuracy |
| `tools/pc_companion`, `tools/web_dashboard` | Reporting/dashboard | Optional (class C) |
| `ssi_diagnostics/` | MPU6050/EMG sketches for an unrelated silent-speech project | Delete |
| Root PDFs, `testing commands.txt\` | Earlier drafts; stray file | Move to `legacy/` / delete |

## 3.2 Per-file audit (ESP32 firmware and DUTs)

| File | Current purpose | Status | Problems | Action |
|---|---|---|---|---|
| `core/types.h` | Pins, enums, structs, profiles | Reusable with modification | `kProfiles` (baud/interval/timeouts) never used; `mutationCounts` is `uint8_t` | Replace by `config/pins.h`, `config/profiles.*` |
| `core/prng.*` | xorshift32 | **Correct** | modulo bias (documented) | Keep |
| `core/campaign.*` | Phases, adaptive weights | Reusable with modification | Seed hard-coded; `kPhaseWeights[s_phase]` / `kPhaseNames[s_phase]` out of bounds at `PHASE_DONE`; adaptive boost rewards expected NAKs/timeouts (positive feedback); unbounded weights | Rewrite per D-06 |
| `core/testcase.*` | Packet metadata | Reusable | `campaignSeed` hard-coded | Pass real seed |
| `core/failure.*` | Classification + 10-slot buffer | Reusable with modification | Only 4 of 9 failure types ever emitted; capacity 10 vs store 20; `POWER_FAILURE` unreachable | Replace by `failure/*` |
| `core/result.*` | Score + verdict | **Incorrect** | `s_demoMode=true` default: no failures ⇒ score 100 and PASS without any DUT reply; comm. score counts expected NAKs as bad | Remove; D-02/D-03 |
| `protocols/uart_fuzzer.*` | Builder + TX | Reusable with modification | `Serial2.begin(9600)` hard-coded; replay overwrites SEQ without recomputing XOR; PRNG drawn twice for OVERLENGTH; BAD_HEADER can pick 0xA5 | Rewrite as `core/mutation.*` + `transport/uart_transport.*` |
| `protocols/uart_parser.*` | Reply parser | Reusable with modification | No SEQ correlation; phantom replies in loopback | Add matching |
| `protocols/spi_fuzzer.*` | SPI TX | **Incomplete** | MISO never read; no frame; 3 classes fall to `default` | Rewrite |
| `protocols/i2c_fuzzer.*` | I²C writes | Incomplete | Random addresses include OLED 0x3C; BAD_CRC = register 0xFF (different semantics) | Rewrite |
| `monitoring/heartbeat.*` | Polled edges | Reusable with modification | Polling jitter; adaptive threshold only grows; 2 s grace from init | ISR rewrite |
| `monitoring/crash_detector.*` | Heartbeat → failure | Reusable with modification | First failure stops campaign (so "34/120/270 failures per campaign" is impossible) | D-04 |
| `storage/failure_store.*` | 20 records | Incomplete | RAM only (paper says persistent) | Add NVS |
| `ui/*` | Menu, buttons, LEDs, buzzer | Reusable | Debounce 50 ms (paper: 25); PWM tone assumes passive buzzer | Keep; buzzer per Section 8.7 |
| `main.cpp` (1482 lines) | Everything else | Reusable after refactor | Demo-mode branches; minimiser builds a new frame (length-only, `payLen` underflow for `tryLen<6`) | Split (Section 9.3) |
| `nano/src/main.cpp` | Nano DUT | Reusable with modification | Debug prints per frame/heartbeat; stale comments (GPIO25/26/33); AVR `Wire` enables 5 V pull-ups | Section 9.4 |
| `stm32/src/main.cpp` | Nucleo DUT | **Incorrect** | Baud 9600 (profile and every report say 115200); parser needs ≥7 bytes but empty frame is 6; no inter-byte timeout; `LEN=0xFF` wedges a 64-byte buffer; no SPI/I²C slave | Rewrite |
| `research_validation/simulation` | Fault simulator | Unvalidated | Clean DUT F0 yields 1 ACK / 49 no-response of 50 (model bug) | Do not cite |
| `docs/wiring.md` | Wiring | **Error** | Claims ESP32 GPIOs "5 V tolerant"; heartbeat 50 ms (code 100 ms) | Superseded by Section 8 |
| `docs/hardware/autofuzzer_design_spec.md` | Dot-board netlist | **Errors** | TP4056 `OUT+` called a "5 V boost"; button on GPIO27 (firmware 25; GPIO27 had a short) | Superseded by Section 8 |

## 3.3 Dependency and data flow

```
buttons ─▶ main state machine ◀─ serial CLI
              ├─▶ campaign ─▶ prng
              ├─▶ {uart|spi|i2c}_fuzzer ─▶ testcase ─▶ failure freeze
              │        │ TX                                     ▲
              │        ▼                                        │
              │      DUT ─▶ uart_parser (ACK/NAK)               │
              │        └─ heartbeat (GPIO26) ─▶ crash_detector ─┘
              ├─▶ result (score/verdict) ◀─ stats + failure records
              └─▶ oled_ui / indicators ; failure_store ─▶ serial EXPORT
```

# 4. Paper and dataset audit — inconsistency register

**Headline:** the experimental dataset is not evidence of hardware testing. The repository's own `docs/paper-investigation-report.md` records that 40 of 41 UART reports were added in one commit titled "Generate historical test report data"; all 65 SPI/I²C reports are self-labelled "SIMULATED"/"illustrative"; the builder confirms no original raw logs exist. **All reported numbers are discarded.** What may be relied on: quantities derivable from code (frame sizes, thresholds, class lists) and from arithmetic.

| ID | Location | Statement / implementation | Problem | Correction | New work |
|---|---|---|---|---|---|
| IR-01 | Abstract, §III-L, §IV; `reports/2026-*` | 41 UART campaigns on Nano/STM32/loopback | Bulk-generated commit; mutation counts sum to ≈30 % of `total_packets` in all 41; 41 distinct seeds versus fixed `0xC0DEC0DE`; failing packets show CMD 0x02–0x0F while firmware sends CMD 0x01 **[X]** | Discard; archive as `legacy/` marked synthetic | EV-03 |
| IR-02 | §III-L, §IV-C; `reports/report /spi,/i2c` | 37 SPI + 28 I²C "Deep" campaigns | Every file says SIMULATED/illustrative; SPI DUT "illustrative"; no SPI DUT firmware exists **[X]** | Remove | SPI DUT, E2E-03 |
| IR-03 | `research_validation/README.md` vs paper | Hardware campaigns | Same repo states no AutoFuzzer/DUT hardware was available **[X]** | Treat hardware as never validated | HW tests |
| IR-04 | §IV-A; Table III | 14,190 UART packets: 818 ACK, 536 NAK, 12,836 silent | Totals recompute, but 90.5 % of packets had no reply; a working DUT answers all complete frames except TRUNCATED/BAD_HEADER (≈ 20 % of the phase mix) | Report reply rate per class | HW-04 |
| IR-05 | README; §III-C | 30 s ≈ 300 packets; README 600 packets/30 s | Code paces at 100 ms (profile interval unused): ≤300/30 s; 5 reports exceed it; Deep averages 319 packets vs Quick 284 **[X]** | Pacing per D-11 (Section 6) | Re-measure |
| IR-06 | §III-D | All campaigns use seed `0xC0DEC0DE` | True in firmware, false in reports | Seed recorded in every log | — |
| IR-07 | §III-E | "10 failure reasons", "20 persistent" | 9 real types, 4 emitted; RAM only; two different capacities | Implement NVS; list only implemented types | — |
| IR-08 | §III-E eq. (2) | Liveness at `t−t_hb > 350 ms` | Code raises threshold adaptively up to 5 s and never lowers it; 2 s boot grace | Fixed `T_hb`, adaptive off by default (D-07) | — |
| IR-09 | §III-F, §IV-B | No individual case entries; "all reproduced 3×… 8 reproducible, 5 intermittent" | JSON reports contain per-failure `replay`/`minimal_length` blocks; sentence self-contradictory | Define classes (D-05) | — |
| IR-10 | §IV-B | 13 UART failures, none a DUT bug | 6 of 13 on ESP32 loopback (no DUT) | Do not attribute | — |
| IR-11 | §IV-C SPI | 10 MHz, "valid/failed/silent", 0.91 s per transaction | Firmware never reads MISO, keeps no such counters; transfers take µs; a 24 MHz logic analyzer cannot verify 10 MHz | Delete; new SPI design | HW-10 |
| IR-12 | §IV-C I²C | "1,943 unacknowledged" | 40 % of transactions use random addresses (NACK is correct); includes OLED 0x3C | Address policy (Section 9.6.4) | HW-11 |
| IR-13 | §III-I | I²C shares bus with OLED; display "paused" | Paused SSD1306 still ACKs | Exclude 0x3C; document | HW-11 |
| IR-14 | Table II | "Loopback": GPIO17→GPIO16 and a row with HB GPIO18 | Ambiguous; self-loop parses own bytes; no heartbeat source | Loopback = controller self-test only (AT-01) | — |
| IR-15 | §III-G | Score = weighted sum, text of category formulas corrupted | Code: boundary/malformed/random = 100 − 33·fails (0 if >3); heartbeat 100/75/50/0; no failures ⇒ S = 75 + ⌊s_comm/4⌋, i.e. an ACK-ratio that **falls** as more malformed input is sent | Replace (D-02) | — |
| IR-16 | `result.cpp` | PASS/FAIL | Demo mode default ⇒ forced 100/PASS | Remove (D-03) | — |
| IR-17 | §III-I | Debounce 25 ms | Code 50 ms | Use 50 ms, update text | — |
| IR-18 | §III-I; reports | STM32 UART 115200 | STM32 DUT and ESP32 force 9600; README: ST-LINK cannot identify MCU | Re-validate board (U-06) | HW-01 |
| IR-19 | §III-H; wiring.md | Nano 5 V; "ESP32 GPIOs 5 V tolerant" | False (absolute max ≈ 3.6 V **[U-18]**); no voltage ever measured | Mandatory level translation (Section 8.6) | HW-02 |
| IR-20 | §III-K | Seeded faults F0–F4 (software only) | No numbers in paper; simulator's clean case is wrong | Real DUT faults F0–F5 (Section 9.4) | EV-01 |
| IR-21 | §III-J | 45 tests pass | 45 functions counted; not executed here; tests port the logic, not the firmware | Add cross-check | IT-01 |
| IR-22 | Fig. 1 / README | SD card | No SD hardware/code | Remove | — |
| IR-23 | §III-C | SEQ_JUMP "rejected", EMPTY/RANDOM "DUT-defined" | Neither DUT checks sequence numbers; Nano ACKs EMPTY, STM32 cannot parse it | Fixed expected-reply table (Section 9.6.1) | — |
| IR-24 | References | `arXiv:2102.12345`; unresolved `\cite` keys; unrelated self-citations | Unverifiable offline | Verify each (U-19) | Reference audit |

# 5. Additional repository features

| Feature | Class | Reasoning |
|---|---|---|
| 7-phase schedule, 10 mutation classes, xorshift32 + state snapshot | **A. Retain** | Core, deterministic |
| Heartbeat oracle, replay state machine | **A** (with fixes) | Only oracle available without instrumentation |
| Wiring probe | **A** | Renamed `WIRING_CHECK`; cannot produce a verdict |
| OLED menu, buttons, LEDs, serial CLI | **A** | Standalone operation, automation |
| 45-test Python model | **A** | Becomes golden reference |
| Minimiser | **B** | Redesign as ddmin |
| Adaptive weights | **B** | Only if EV-02 shows benefit |
| PC companion (`connection.py`, `database.py`), logic-analyzer plan | **B** | Reuse ideas; unify schema |
| Legacy 0–100 score | **C** | Display only, never a metric |
| `fixer.py` (heuristic, mislabelled "AI"), web dashboard, SD logging | **C** | Out of scope |
| Demo mode, fake heartbeat, SIMFAIL | **D in measurement builds** | Compile out; test builds only |
| CAN, "AutoFuzzer-AI" TinyML, `ssi_diagnostics/` | **D** | Not implementable/unrelated |

# 6. Final design decisions

Each decision states the problem, the alternatives considered, the choice, and the reason. Agent 2 follows these unless Section 15 (deviation procedure) is used.

| ID | Problem | Alternatives | Decision | Reason |
|---|---|---|---|---|
| **D-01 Oracle** | Heartbeat from the DUT main loop cannot see resets shorter than `T_hb`, wrong replies, or which frame triggered a fault | (a) heartbeat only; (b) + reply conformance; (c) b + DUT diagnostic frame; (d) SWD probe | **(c)**. DIAG (`CMD 0x02`) returns boot counter and seeded-fault ground truth (Section 9.4.2) | Cheap, needs one DUT command, gives ground truth for EV-01 without extra hardware. (d) is not required |
| **D-02 Metrics** | 0–100 score tracks traffic mix (IR-15) | keep / per-class conformance / composite | **Per-class conformance + event counts.** Legacy "conformance index" display only | Defined as observed reply = expected reply for the class |
| **D-03 Demo mode** | Auto-PASS, fake heartbeat | keep / remove | **Removed from measurement builds.** `WIRING_CHECK` cannot emit a verdict. Fake heartbeat and SIMFAIL exist only under `AF_TEST_BUILD`. Every log records build flags | Measurement integrity |
| **D-04 Failure policy** | First failure halts campaign | stop-on-first / continue-after-recovery | **Continue-after-recovery** default for evaluation; stop-on-first selectable | Counts events per run. After liveness loss: freeze record, pulse `DUT_RST`, wait up to `T_rec` = 3 s for heartbeat, log recovery time |
| **D-05 Replay** | "3 attempts" ambiguous; replay corrupted checksum | fixed 3 / configurable R / warm vs cold | **R configurable (UI 3, evaluation 5); cold (after `DUT_RST`) and warm (in-campaign) reported separately.** Classes: DETERMINISTIC (k=R), INTERMITTENT (0<k<R), NOT_REPRODUCED (k=0). Stored bytes sent verbatim | State-dependent faults reproduce warm only |
| **D-06 Scheduling** | Adaptive rule rewards correct behaviour; hidden 10 % random pick | static / bounded ε-greedy on unexpected outcomes / coverage-guided (impossible) | **Static phases by default (B2).** Adaptive layer (B3): reward only on unexpected reply, silent gap, liveness loss, reset; weight cap `Wmax = 4 × base`, ε = 0.10, both logged. Keep only if EV-02 shows benefit | `Wmax`, ε are starting values; EV-02 is their test, not an assumption of benefit |
| **D-07 Heartbeat sampling** | Polling jitter; threshold never shrinks | polling / GPIO ISR timestamps / PCNT | **GPIO ISR with `esp_timer_get_time()` µs timestamps into a ring buffer.** `T_hb` = 350 ms (≈3.5 edge intervals); adaptive off | Accurate and simple |
| **D-08 PRNG** | Parity with Python | xorshift32 / xorshift128+ / PCG | **xorshift32** (shifts 13, 17, 5), explicit non-zero seed | Existing and tested |
| **D-09 Minimiser** | Length-only search | current / ddmin / none | **ddmin over payload bytes**, only after a DETERMINISTIC cold replay, `DUT_RST` before each probe, budget 64 probes | Valid delta debugging |
| **D-10 Reply correlation** | Single "last reply" flag | seq-matched | **Match SEQ**; labels MATCHED, LATE, DUPLICATE, UNSOLICITED, MALFORMED | Conformance and loopback artefacts |
| **D-11 Pacing** | Constant 100 ms | fixed / derived | **Per-profile intervals** (table below). 8N1 = 10 bits/byte; 51-byte frame = 53.1 ms at 9600, 4.4 ms at 115200; 4-byte reply = 4.2 ms / 0.35 ms. Interval ≥ DUT inter-byte timeout (30 ms) + frame time + margin | Prevents desynchronisation after TRUNCATED |
| **D-12 MCU** | Replace ESP32? | S3, RP2040, STM32 | **Keep ESP32 DevKit V1 (WROOM-32)** | Existing code and pin budget |
| **D-13 UART buffers** | Overflow | default / sized | `Serial2.setRxBufferSize(512)` **before** `begin(baud)`; baud from profile | Profile table was ignored |
| **D-14 SPI/I²C semantics** | Bus ACK ≠ validation | bus-level / application frame | **Same frame and reply on all interfaces** (Sections 9.6.3, 9.6.4) | One oracle |
| **D-15 CAN** | Needs transceiver | — | Excluded | No hardware |
| **D-16 Logging** | No storage path for raw logs | SD / LittleFS / host stream | **Primary: JSONL over USB serial to `tools/logger.py` (mandatory for measurement runs). Secondary: summary + failure records in NVS** | "Standalone" refers to operation, not raw-log capture |
| **D-17 SPI clock** | 10 MHz unverifiable with a logic analyzer | 10 MHz / measured max | **Default 1 MHz; permitted {1, 2, 4} MHz;** max = ⌊f_s/4⌋ of the logic analyzer's *verified* sample rate (Section 10.3). 10 MHz only if an oscilloscope verifies it | Verifiability |
| **D-18 I²C frame size** | AVR `Wire` buffers 32 B; STM32 Wire similar | HAL custom slave / restricted profile for all | **I²C uses `maxPayload=16`, `overlengthLen=24` on every DUT** (frame ≤ 30 B ≤ 32 B) | One profile, works with stock `Wire` |
| **D-19 Fault ground truth** | How to know a fault was triggered | external probe / DUT-side counter | **DUT keeps `fault_count`, `last_fault_seq`, `boot_count` in `.noinit` memory; DIAG reports them** | Separates *reaching* a fault from *detecting* it. Retention verified in HW-12 (U-14) |
| **D-20 Power** | TP4056 mislabeled as boost | USB only / battery option | **USB bench power is the default measurement configuration.** Portable option per Section 8.3 (protected TP4056 → switch → 5.00 V boost → Schottky → VIN); optional, off the critical path | Reliability first |
| **D-21 Buzzer** | Type unknown | assume / identify | **Build flag `AF_BUZZER=NONE|PASSIVE|ACTIVE`, default NONE**; identification procedure and both circuits in Section 8.7 (U-03) | No assumption |
| **D-22 Sequential development** | Validating three boards at once hides board-specific defects and mixes causes | all at once / sequential with gates | **Sequential: Stage 0 → Stage 1 (Uno) → Stage 2 (Nucleo) → Stage 3 (integration).** One DUT physically connected at a time. Each stage ends at a gate (SC-1…SC-10, Section 15.3) with builder sign-off. A change to `core/` after the Stage 1 gate triggers the regression rule of Section 15.8 | Isolates causes, produces reusable frozen evidence, lets the Uno pipeline be debugged before the more complex Nucleo work |
| **D-23 Uno ≠ Nano** | The builder first named a Nano; the Uno is the intended first DUT | treat as the same ATmega328P target / distinct boards | **Distinct boards with distinct profile ids, PlatformIO environments, manifest `board` values and result sets** (Section 8.1.1). No result from one is ever reported as the other. Substituting the Nano for an unavailable Uno needs written builder approval and the U-20/U-13 checklist | Different USB-serial chips, bootloaders and header layouts can change reset, upload and level behaviour |

**Final per-profile parameters** (config/profiles.cpp):

| Profile id | DUT (stage) | Interface | Rate | Interval | Reply timeout | maxPayload / overlength | `T_hb` |
|---|---|---|---|---|---|---|---|
| `uno_uart` | Uno (1) | UART (SoftwareSerial) | 9600 8N1 | 100 ms | 40 ms | 32 / 45 | 350 ms |
| `uno_i2c` | Uno (1) | I²C 7-bit 0x10 | 100 kHz | 50 ms | 20 ms | **16 / 24** | 350 ms |
| `nucleo_uart` | Nucleo (2) | UART | 115200 8N1 | 50 ms | 20 ms | 32 / 45 | 350 ms |
| `nucleo_uart_9600` | Nucleo (2) | UART, matched to the Uno for EV-06 | 9600 8N1 | 100 ms | 40 ms | 32 / 45 | 350 ms |
| `nucleo_spi` | Nucleo (2) | SPI mode 0 | 1 MHz | 50 ms | 20 ms (read-back gap 1 ms) | 32 / 45 | 350 ms |
| `nucleo_i2c` | Nucleo (2) | I²C 7-bit 0x10 | 100 kHz | 50 ms | 20 ms | **16 / 24** | 350 ms |
| `nano_uart`, `nano_i2c` | Nano (optional, outside the stages) | as `uno_*` | as `uno_*` | as `uno_*` | as `uno_*` | as `uno_*` | 350 ms |
| `esp32_uart` | second ESP32 (optional) | UART | 115200 8N1 | 50 ms | 20 ms | 32 / 45 | 350 ms |

Derived frame-count ceilings (duration ÷ interval): Quick 30 s: 300 (9600/100 ms) or 600 (50 ms); Standard 60 s: 600 / 1,200; Deep 300 s: 3,000 / 6,000. Reports must never exceed these.

# 7. Final system architecture

![System architecture](fig/fig1_architecture.png)

## 7.1 Control flow

![Application state machine](fig/fig4_state_machine.png)

Text equivalent of Figure 4 (for readers who cannot view images):

```
BOOT -> MENU
MENU -> WIRING_CHECK            (board, protocol, profile selected)
WIRING_CHECK -> READY           (heartbeat edges seen AND probe reply AND DIAG reply)
WIRING_CHECK -> MENU            (BACK, or 10 s timeout => ABORTED_NO_DUT)
READY -> RUN                    (SELECT or serial START)
RUN -> RESULT                   (duration elapsed)
RUN -> RECOVERY                 (liveness loss or reset, policy = continue)
RECOVERY -> RUN                 (heartbeat returns within T_rec = 3 s)
RECOVERY -> FAILURE_MENU        (no heartbeat within T_rec => ABORTED_DUT_DEAD)
RUN -> FAILURE_MENU             (liveness loss, policy = stop)
FAILURE_MENU -> REPLAY | MINIMISE | EXPORT | MENU
RESULT -> MENU
```

Verdict vocabulary (replaces PASS/FAIL in research outputs): **COMPLETED**, **EVENTS_FOUND** (≥1 liveness loss, reset or unexpected reply), **ABORTED_NO_DUT** (no heartbeat/reply evidence), **ABORTED_DUT_DEAD** (no recovery within `T_rec`).

## 7.2 Per-test-case data flow

![One test case](fig/fig5_testcase_flow.png)

## 7.3 Block responsibilities

| Block | Does | Why | Input | Output | Talks to | If it fails |
|---|---|---|---|---|---|---|
| App state machine | UI, campaign, recovery orchestration | Standalone use | Buttons, CLI, events | State, screens | all | Watchdog resets; run marked aborted |
| Campaign | Phase timing, seed, duration | Determinism | config, clock | phase id | mutation | UT-05 detects |
| Mutation engine | Class selection, frame bytes | Test generation | PRNG state | bytes + metadata | transport, logger | Non-determinism invalidates replay |
| Transport | Puts bytes on the wire | Injection | frame | wire activity | DUT | Shows as silence (HW-04) |
| Reply parser | Reassembles and matches replies | Conformance | RX bytes | reply struct | oracle | Phantom replies |
| Heartbeat ISR | Timestamp edges | Liveness | GPIO26 | edge ring | oracle | False loss if edges missed |
| Oracle | Expected vs observed, liveness, DIAG | Decisions | reply, edges, diag | outcome | logger, failure | False events (EV-05) |
| DIAG poller | Reads boot/fault counters | Fast-reset detection, ground truth | `CMD 0x02` | counters | oracle | Resets < `T_hb` unseen |
| `DUT_RST` driver | Resets DUT | Cold replay, recovery | GPIO33 | reset pulse | DUT | Manual recovery needed |
| Failure store | Records (RAM + NVS) | Replay/export | events | records | UI, CLI | Records lost at power-off |
| Logger | JSONL events | Reproducibility | all events | serial stream | host | Gap ⇒ run invalid |
| UI | OLED, LEDs, buzzer | Standalone | state | feedback | app | Cosmetic |

## 7.4 Working principle

1. Operator wires the DUT (Section 8), powers both boards, selects board/protocol/profile (OLED or CLI).
2. `WIRING_CHECK` confirms heartbeat edges at ≈100 ms and a valid reply to one probe and one DIAG request. No verdict can result.
3. `RUN`: every `interval` the engine picks a class for the current phase, builds the frame, logs metadata, transmits.
4. The parser matches the reply SEQ; the oracle compares with the class's expected reply and checks heartbeat age.
5. On liveness loss: freeze last 16 cases, pulse `DUT_RST`, wait for heartbeat, read DIAG, continue (policy b).
6. After the run: replay (cold/warm), minimise, export JSONL; the host pipeline computes statistics.

# 8. Hardware specification

## 8.1 Board roles and implementation stages (final)

Only **one DUT is physically connected at any time**. The controller's UART, heartbeat, I²C, SPI and reset lines are shared by all DUT configurations, so two DUTs must never be wired together (bus contention, and 5 V lines onto 3.3 V devices).

| Board | Stage | Role | Interfaces validated | Notes |
|---|---|---|---|---|
| **ESP32 DevKit V1** (existing prototype) | all | **AutoFuzzer controller** | — | Controller features are delivered incrementally (Section 15.2); never a DUT in the same run |
| **Arduino Uno R3** (model and availability: **U-20**) | **Stage 1** | **First DUT** | UART (SoftwareSerial 9600, D2/D3), I²C slave 0x10 (A4/A5), heartbeat D4, reset | 5 V logic ⇒ level interface (Section 8.6). No SPI: an ATmega328P SPI slave would need three more translated lines and adds no information beyond the Nucleo SPI work |
| **STM32 Nucleo-F446RE** | **Stage 2** | **Second DUT** | UART (USART1, 115200 and 9600), SPI slave (SPI1), I²C slave (I2C1) | 3.3 V logic, direct wiring. Gate: U-06 (ST-LINK) |
| **ESP32 controller integration** | **Stage 3** | Integration, automation, regression, standalone UI flows | all validated interfaces | Not a new DUT; see Section 15.7 |
| Arduino Nano | optional, outside the stages | Supplementary DUT after Stage 3 only if the builder asks | UART, I²C | Not interchangeable with the Uno (8.1.1); own profiles and results |
| Second ESP32 | optional, outside the stages | Extra DUT for UART/I²C cross-checks | UART, I²C | Whether it exists: U-04 |

**Why this order.** The Uno exercises the hardest electrical case (5 V logic, level translation) with the simplest firmware target and no debugger complications, so the complete pipeline (build → hardware run → analyzer capture → fault injection → logs → statistics) is debugged on the smallest system. The Nucleo adds three hardware peripherals and a different timing regime and is compared with the Uno on matched settings (EV-06). Stage 3 verifies that the integrated controller reproduces both stages' behaviour under automation.

**Fallback if the Nucleo is unusable (U-06 fails):** Stage 2 cannot be completed. The builder chooses (a) repair/replace the board, (b) approve a Uno-based SPI-slave design (three extra level-translated lines; needs written approval and its own design addendum), or (c) close the project at Stage 1 + Stage 3 with SPI reported as *not validated*. Agent 2 does not choose silently.

**Test-equipment roles:** the logic analyzer observes all signals independently of the controller; a multimeter (required, U-02) measures static voltages and resistances.

### 8.1.1 Arduino Uno vs Arduino Nano (not interchangeable)

The typical differences below must be **confirmed on the physical boards** by U-20 (Uno) and U-13 (Nano); none may be assumed.

| Property | Uno R3 (Stage 1) | Nano (optional) | Consequence |
|---|---|---|---|
| MCU / clock / logic | ATmega328P, 16 MHz, 5 V (typical) | ATmega328P, 16 MHz, 5 V (typical) | Same CPU family; same 32-byte `Wire` buffer; same `.noinit` question (U-14) |
| USB-serial bridge | ATmega16U2 (genuine) or CH340 (clones) | FT232 or CH340 | Driver, port naming, reset-on-open behaviour differ |
| Bootloader / PlatformIO board id | Optiboot, `board = uno` (115200 upload) | `nanoatmega328` (old, 57600) or `nanoatmega328new` | Wrong id ⇒ upload failure; separate envs `uno_*`, `nano_*` |
| Header / pin labels used here | D2, D3, D4, A4 (SDA), A5 (SCL), RESET (power header), 5V, GND | same logical pins, different physical positions; extra A6/A7 analog-only | Wiring tables name logical pins; U-20/U-13 record the physical positions |
| Reset circuit | auto-reset capacitor from USB-serial DTR | similar but implementation differs | HW-06 tests `DUT_RST` per board |
| Power | USB Type-B or barrel jack | mini/micro USB | Power from its own USB |
| **Uno R4 (Renesas RA4M1)** | **Not supported by this specification** (different MCU and core) | — | If the board is an R4, stop and ask (U-20) |

**Substitution rule.** If no Uno exists, Agent 2 asks the builder. Only with written approval may the Nano take the Stage 1 slot, in which case: all artefacts, profile ids, manifest `board` fields and the stage report say `nano`; the U-20 checklist is repeated for the Nano (U-13); and the results are never labelled Uno.

### 8.1.2 Hardware present at each stage

| Stage | Hardware to build / connect |
|---|---|
| 0 | Controller with OLED, buttons, LEDs, `DUT_RST` FET, MISO pull-up, I²C pull-ups, analyzer tap header; **no DUT** |
| 1 | + 5 V level interface (BSS138 module, two dividers), Uno wiring 8.5.B (UART) and 8.5.C (I²C) |
| 2 | Disconnect the Uno signal wires (keep GND bus); connect the Nucleo per 8.5.A |
| 3 | Both wiring sets available for swapping; optional portable power (8.3); final UI/automation checks |


## 8.2 Bill of materials

| # | Component | Part / model | Key specs | Purpose | Notes / alternatives | Datasheet to cite |
|---|---|---|---|---|---|---|
| 1 | Controller | ESP32 DevKit V1, ESP32-WROOM-32 | 3.3 V logic; GPIO34–39 input-only | Fuzzer | Must be WROOM (GPIO16/17 free), U-05 | Espressif ESP32 datasheet |
| 2 | OLED | 0.96″ SSD1306 128×64 I²C | 3.3 V OK; address 0x3C (or 0x3D) | UI | U-12 measures pull-ups and address | SSD1306 datasheet |
| 3 | Buttons ×4 | 6×6 mm tactile | to GND, internal pull-ups | Up/Down/Back/Select | — | — |
| 4 | LEDs ×3 | 5 mm red, green, blue | red Vf≈2 V; InGaN ≈3 V | Status | — | — |
| 5 | LED resistors ×3 | 220 Ω (red); 100 Ω (green, blue) | I = (3.3 − Vf)/R | Current limit | Adjust only after measuring brightness; keep ≤ ≈10 mA per pin (U-18) | — |
| 6 | Buzzer | **Unknown type — identify per Section 8.7** | — | Alert | Optional for all tests | Marking / datasheet |
| 7 | NPN transistor | BC547 (or 2N2222) | Ic ≥ 100 mA | Buzzer driver | Only if required by 8.7 | Part datasheet |
| 8 | Resistors | 1 kΩ ×4 (two for dividers, one buzzer base, one spare), 2 kΩ ×2 (dividers), 10 kΩ ×3 (FET gate pull-down, MISO pull-up, spare), 4.7 kΩ ×2 (I²C), 100 Ω ×1 | 1 %/5 % | Dividers, pulls | — | — |
| 9 | Level shifter | 4-channel BSS138 bidirectional module (LV/HV pins) | Typically 10 kΩ pull-ups both sides | Uno TX, SDA, SCL | Must show LV, HV, GND pins; U-17 checks pull-up presence | BSS138 datasheet |
| 10 | Reset FET | BSS138 (SOT-23 breakout) or 2N7002 | Vgs(th) well below 3.3 V | `DUT_RST` | **Not** a 2N7000 (threshold can reach 3 V) | BSS138 datasheet |
| 11 | Diode | 1N4148 (buzzer coil only) and 1N5819 Schottky (battery option) | — | Flyback; back-feed block | — | — |
| 12 | Charger | TP4056 module **with DW01 + 8205 protection ICs (U-15)** | 5 V in; OUT = cell | Battery option | Without the two protection ICs it must not be used | TP4056 datasheet |
| 13 | Cell | 1S LiPo 3.7 V, protected | — | Battery option | — | — |
| 14 | Boost | MT3608 or fixed-5 V boost, ≥1 A | Set to 5.00 V with the multimeter first | Battery option | — | MT3608 datasheet |
| 15 | Switch | SPDT slide switch | — | Battery path | — | — |
| 16 | Headers, perf board, jumper wires | 1×12 female target header, 1×8 male LA header | — | Assembly | — | — |
| 17 | DUT boards | Arduino Uno R3 (Stage 1), Nucleo-F446RE (Stage 2); optional Arduino Nano, second ESP32 | — | Targets | — | ST UM1724 + STM32F446RE datasheet; ATmega328P datasheet |
| 18 | Instruments | Logic analyzer (model U-01), multimeter (U-02) | — | Verification | Oscilloscope optional | — |

## 8.3 Power architecture (final)

**Default (all measurement runs): USB.** Controller powered from its USB port; each DUT powered from its **own** USB port; the only electrical link between boards is **GND** and the signal lines. No board powers another.

**Optional portable build** (off the critical path; tests HW-03/HW-09 only):

```
USB 5 V ─▶ TP4056 module (IN+/IN−) ─▶ BAT+/BAT− ◀─▶ 1S LiPo
                                      OUT of module (cell voltage, 3.0–4.2 V)
                                      ─▶ SPDT switch ─▶ boost IN
boost OUT (5.00 V, adjusted and measured BEFORE connecting) ─▶ 1N5819 Schottky (anode on boost) ─▶ DevKit VIN
GND bus common to cell, TP4056, boost, DevKit
```

Rules: (1) the TP4056 OUT terminals carry **cell voltage, not 5 V**; they never go straight to `VIN` or to a DUT. (2) The Schottky blocks back-feed so USB and the boost may both be connected; it drops ≈0.3–0.5 V, so with the boost at 5.00 V `VIN` ≈ 4.5–4.7 V, enough for the 3.3 V regulator (typical AMS1117 dropout ≈ 1.1 V, **[U-18]**). (3) Measure the `3V3` pin under campaign load (HW-03); a reading below 3.2 V means the boost must be raised to 5.2 V maximum. (4) The cell charges only through the TP4056 module; do not leave a charging cell unattended. (5) WiFi/Bluetooth are never started in firmware, keeping current low; no runtime figure is claimed until HW-09 measures it.

![Power, level interface and reset circuits](fig/fig3_power_levels.png)

## 8.4 Controller pin map (target `config/pins.h`)

| Function | GPIO | Dir | Source | Notes |
|---|---|---|---|---|
| OLED + I²C SDA | 21 | I/O | [V] | Shared with DUT I²C (baseline); 4.7 kΩ pull-up to 3V3 (U-12) |
| OLED + I²C SCL | 22 | I/O | [V] | idem |
| UART TX2 → DUT RX | 17 | out | [V] | `Serial2` default pins |
| UART RX2 ← DUT TX | 16 | in | [V] | Requires WROOM module (U-05) |
| Heartbeat in | 26 | in (internal pull-down) | [V] | README says 25 (wrong); code is 26 |
| SPI SCK / MISO / MOSI / CS | 18 / 19 / 23 / 5 | out / in / out / out | [V] | VSPI; MISO has 10 kΩ pull-up to 3V3; GPIO5 is a strapping pin (idle high output is fine) |
| LED PASS (green) / FAIL (red) / ACTIVE (blue) | 2 / 4 / 15 | out | [V] | GPIO2 and 15 are strapping pins: LED + resistor to GND only |
| Buzzer drive | 32 | out | [V] | Circuit per Section 8.7 |
| Buttons UP / DOWN / BACK / SELECT | 12 / 13 / 14 / 25 | in, internal pull-up | [V] | GPIO12 strapping pin: no external pull-up; do not hold UP while resetting |
| **DUT_RST** | **33** | out | **[D]** | Gate of BSS138, 10 kΩ gate-to-GND; idle LOW = DUT running |
| Avoid | 0, 1, 3, 6–11, 27, 34–39 | — | — | 0/1/3 USB-UART/boot; 6–11 flash; 27 had a ground-short on the prototype; 34–39 input-only without pull-ups |

## 8.5 Connection tables

Notation: **Dir** = signal direction from source to destination. All voltages are the logic-high level at the *destination pin* after the stated circuitry.

### 8.5.A Controller ↔ STM32 Nucleo-F446RE (Stage 2 DUT; all 3.3 V; direct wiring)

Pin labels use the ST Arduino-header names; their physical positions are verified by U-07 before the first connection, using a one-pin-at-a-time test.

| # | Source | Source pin | Destination | Dest. pin | Dir | Level | Circuitry | Purpose |
|---|---|---|---|---|---|---|---|---|
| A1 | ESP32 | GPIO17 (TX2) | Nucleo | PA10 (D2, USART1_RX) | → | 3.3 V | none | UART frames |
| A2 | Nucleo | PA9 (D8, USART1_TX) | ESP32 | GPIO16 (RX2) | → | 3.3 V | none | UART replies |
| A3 | Nucleo | PB5 (D4) | ESP32 | GPIO26 | → | 3.3 V | none | Heartbeat |
| A4 | ESP32 | GPIO33 | BSS138 gate | (10 kΩ gate→GND) | → | 3.3 V | FET: drain → Nucleo NRST, source → GND | `DUT_RST` (NRST is pulled to 3.3 V internally; FET only pulls low) |
| A5 | ESP32 | GPIO23 (MOSI) | Nucleo | PA7 (SPI1_MOSI) | → | 3.3 V | none | SPI data to DUT |
| A6 | Nucleo | PA6 (SPI1_MISO) | ESP32 | GPIO19 (MISO) | → | 3.3 V | **10 kΩ pull-up to ESP32 3V3** | SPI reply; absent slave reads 0xFF |
| A7 | ESP32 | GPIO18 (SCK) | Nucleo | PB3 (SPI1_SCK, AF5) | → | 3.3 V | none | SPI clock (PA5 is the board LED) |
| A8 | ESP32 | GPIO5 (CS) | Nucleo | PA4 (SPI1 NSS, used as GPIO/EXTI in soft-NSS mode) | → | 3.3 V | none | Frame framing |
| A9 | ESP32 | GPIO21 (SDA) | Nucleo | PB7 (I2C1_SDA) | ↔ | 3.3 V | bus pull-up 4.7 kΩ to 3V3 (value set by U-12) | I²C data (shared with OLED) |
| A10 | ESP32 | GPIO22 (SCL) | Nucleo | PB6 (I2C1_SCL) | ↔ | 3.3 V | idem | I²C clock |
| A11 | ESP32 | GND | Nucleo | GND | — | 0 V | common | Reference |

Each Nucleo build uses one interface at a time (`-DAF_DUT_IF=UART|SPI|I2C`); all eleven wires may remain connected. The ST-LINK/V2-1 virtual COM port (USART2 on PA2/PA3) is **not** used.

### 8.5.B Controller ↔ Arduino Uno, UART (Stage 1; 5 V DUT)

| # | Source | Pin | Destination | Pin | Dir | Level at dest. | Circuitry | Purpose |
|---|---|---|---|---|---|---|---|---|
| B1 | ESP32 | GPIO17 (TX2) | BSS138 module | LV1 | → | 3.3 V | — | UART TX shifted up |
| B2 | BSS138 module | HV1 | Uno | D3 (SoftwareSerial RX) | → | 5 V | module HV supply from Uno 5V pin | Frames to DUT |
| B3 | Uno | D2 (SoftwareSerial TX) | divider | top of **1 kΩ** | → | 5 V | 1 kΩ in series, 2 kΩ node→GND | UART replies, reduced |
| B4 | divider | node (≈3.33 V) | ESP32 | GPIO16 (RX2) | → | **3.33 V** | — | Replies |
| B5 | Uno | D4 | divider (1 kΩ/2 kΩ) | node | → | 5 V → 3.33 V | same divider | Heartbeat |
| B6 | divider | node | ESP32 | GPIO26 | → | 3.33 V | — | Heartbeat |
| B7 | ESP32 | GPIO33 | BSS138 FET gate | — | → | 3.3 V | drain → Uno RST, source → GND | `DUT_RST` |
| B8 | ESP32 | 3V3 | BSS138 module | LV | — | 3.3 V | — | LV reference |
| B9 | Uno | 5V (USB-powered) | BSS138 module | HV | — | 5 V | — | HV reference |
| B10 | ESP32 | GND | Uno GND and module GND | — | — | 0 V | common | Reference |

Do not use Uno D0/D1 (shared with USB-serial).

### 8.5.C Controller ↔ Arduino Uno, I²C (separate firmware; UART disabled)

| # | Source | Pin | Destination | Pin | Dir | Level | Circuitry | Purpose |
|---|---|---|---|---|---|---|---|---|
| C1 | ESP32 | GPIO21 (SDA) | BSS138 module | LV2 | ↔ | 3.3 V | module LV pull-up (10 kΩ typ.) ∥ OLED pull-ups ∥ any added 4.7 kΩ; total per U-12 | I²C data |
| C2 | BSS138 module | HV2 | Uno | A4 (SDA) | ↔ | 5 V | module HV pull-up; **AVR internal pull-ups disabled in firmware** | I²C data |
| C3 | ESP32 | GPIO22 (SCL) | BSS138 module | LV3 | ↔ | 3.3 V | idem | I²C clock |
| C4 | BSS138 module | HV3 | Uno | A5 (SCL) | ↔ | 5 V | idem | I²C clock |
| C5 | Uno | D4 | 1 kΩ/2 kΩ divider → ESP32 GPIO26 | — | → | 3.33 V | as B5/B6 | Heartbeat |
| C6 | reset and ground | | as B7, B10 | | | | | |

### 8.5.D Controller ↔ second ESP32 (optional DUT, UART only)

| # | Source | Pin | Destination | Pin | Dir | Level |
|---|---|---|---|---|---|---|
| D1 | Controller | GPIO17 | DUT ESP32 | GPIO16 (RX2) | → | 3.3 V |
| D2 | DUT ESP32 | GPIO17 (TX2) | Controller | GPIO16 | → | 3.3 V |
| D3 | DUT ESP32 | GPIO18 (heartbeat) | Controller | GPIO26 | → | 3.3 V |
| D4 | Controller | GPIO33 → FET | DUT ESP32 | EN | → | drain to EN, source GND |
| D5 | Controller | GND | DUT | GND | — | common |

### 8.5.E User interface wiring

| Part | Source pin | Destination | Circuitry |
|---|---|---|---|
| OLED | 3V3, GND, GPIO21, GPIO22 | OLED VCC, GND, SDA, SCL | — |
| Button UP | GPIO12 | one side; other side GND | internal pull-up only |
| Button DOWN / BACK / SELECT | GPIO13 / GPIO14 / GPIO25 | other side GND | internal pull-up only |
| LED PASS | GPIO2 → 100 Ω → anode (green) | cathode to GND | — |
| LED FAIL | GPIO4 → 220 Ω → anode (red) | cathode to GND | — |
| LED ACTIVE | GPIO15 → 100 Ω → anode (blue) | cathode to GND | — |
| Buzzer | GPIO32 | per Section 8.7 | variant-dependent |

### 8.5.F Logic-analyzer tap header (8 channels)

| LA channel | Signal | Tapped at |
|---|---|---|
| GND | Ground | controller GND |
| CH0 | UART controller→DUT | GPIO17 |
| CH1 | UART DUT→controller | GPIO16 (for the Uno: the **divided** node) |
| CH2 | Heartbeat | GPIO26 |
| CH3 | SPI CS | GPIO5 |
| CH4 | SPI SCK | GPIO18 |
| CH5 | SPI MOSI | GPIO23 |
| CH6 | SPI MISO | GPIO19 |
| CH7 | `DUT_RST` gate or NRST | GPIO33 / DUT NRST |
| *(I²C runs)* | SDA, SCL | CH5, CH6 re-assigned (SPI idle), documented in `notes.md` |

Connect the analyzer ground **first**. Set the analyzer's logic threshold per U-01 before connecting signals; never tap a 5 V line directly unless U-01 confirms a 5 V-tolerant input (tap the divided node instead).

### 8.5.G Controller self-test ("loopback", AT-01 only)

Jumper GPIO17 → GPIO16. No DUT, no heartbeat; validates only the controller TX/RX path. Never a robustness result.

![Controller to DUT wiring](fig/fig2_wiring.png)

## 8.6 Level translation and protection (final)

| Link | Circuit | Check |
|---|---|---|
| ESP32 TX → Uno RX | BSS138 channel (LV→HV), push-pull at 9600 baud is within its capability | HW-02: HV side high ≥ 0.6 × Uno VCC (U-18) |
| Uno TX → ESP32 RX; Uno heartbeat → ESP32 | **1 kΩ series / 2 kΩ to GND**: Vout = 5 V × 2/(1+2) = 3.33 V < 3.6 V maximum | HW-02: measured ≤ 3.4 V and ≥ 2.5 V (0.75 × 3.3 V is the ESP32 VIH minimum) |
| I²C ESP32 ↔ Uno | BSS138 channels with pull-ups on both sides; AVR pull-ups off (`Wire.begin(0x10); digitalWrite(A4,LOW); digitalWrite(A5,LOW);`) | HW-02/HW-11 |
| `DUT_RST` | BSS138 low-side switch, 10 kΩ gate pull-down | HW-06 (never > 3.6 V on GPIO33) |
| SPI MISO | 10 kΩ pull-up to 3V3 | HW-10 |
| I²C pull-up total (3.3 V bus) | **Rp,min = (3.3 − 0.4 V)/3 mA ≈ 0.97 kΩ**; **Rp,max (100 kHz, rise ≤ 1000 ns) = 1000 ns / (0.8473 × Cb)**, with Cb = 100 pF → ≈ 11.8 kΩ (Cb to be measured, U-12). Target 2–5 kΩ total | U-12 procedure |
| ESP32 pin current | LEDs ≤ ≈ 10 mA; buzzer through the transistor | U-18 |
| ESD/handling | Touch ground first; do not hot-plug signal wires | — |

## 8.7 Buzzer: identification and implementation (U-03)

**Do not assume the type.** Firmware default is `AF_BUZZER=NONE` (silent). Tests do not depend on the buzzer.

**Identification procedure (human, ~5 min, multimeter + 3.3 V supply):**

1. Visual: a bare ceramic disc with two leads, or a part with an open bottom and no IC visible, is *passive* (piezo or magnetic). A sealed black cylinder with a "+" mark, often a "remove seal after washing" sticker, is usually *active*. Photograph the markings and note any voltage/frequency printed on it.
2. Multimeter (continuity/resistance, power OFF): a **magnetic passive** buzzer reads a coil resistance (single to tens of ohms); a **piezo** reads open circuit; an **active** buzzer typically reads a high or polarity-dependent resistance. Record the value.
3. Tone test: connect the **+ marked** lead (any lead if unmarked) to the 3.3 V pin of the DevKit through a **100 Ω** resistor, the other lead to GND, for 1 s. **Continuous tone ⇒ active. A single click only ⇒ passive.** (If nothing is heard, repeat with 5 V from the DevKit `VIN` pin through 100 Ω; a buzzer that only works at 5 V is a 5 V part.)
4. Record `type`, `rated voltage`, `polarity marked`, `coil resistance` in `docs/hardware/buzzer_identification.md`, then set the build flag.

**Implementation by outcome:**

| Outcome | Circuit | Firmware flag / behaviour |
|---|---|---|
| **Passive piezo disc** | GPIO32 → 100 Ω → buzzer → GND (tens of µA to a few mA) | `AF_BUZZER=PASSIVE`: LEDC 2 kHz tone for beeps |
| **Passive magnetic (coil ≥ 40 Ω)** | NPN driver below | `AF_BUZZER=PASSIVE`: LEDC tone; 1N4148 across the coil |
| **Active, rated ≤ 3.3 V** | NPN driver from 3V3 | `AF_BUZZER=ACTIVE`: **DC on/off only**; never PWM; beep patterns by timing |
| **Active, rated 5 V** | NPN driver from 5 V (`VIN` pin only with USB power) | same as above |

NPN driver: GPIO32 → 1 kΩ → base of BC547; emitter → GND; buzzer between supply rail and collector (1N4148 cathode to supply, anode to collector, for coil types). If the coil resistance (or measured current from a USB meter) is below ≈ 12 mA, the transistor may be omitted for the passive variants.

## 8.8 Assembly procedure (staged)

**Stage 0 (controller only)**
1. Power nothing. Prepare a GND bus. Verify the DevKit module is WROOM-32 (U-05) and the multimeter works (U-02).
2. Assemble OLED, buttons, LEDs (8.5.E); skip the buzzer until identified (U-03, 8.7). Flash the bring-up firmware; run HW-08 (UI) and AT-01 (jumper GPIO17→GPIO16, then remove it).
3. Add the `DUT_RST` FET (gate pull-down fitted, drain left unconnected), MISO pull-up, I²C pull-ups (values from U-12), and the analyzer tap header; verify idle levels with the multimeter.

**Stage 1 (Arduino Uno)**
4. Confirm the exact Uno model (U-20). Power the Uno **alone** from its own USB; flash the Stage 1 DUT firmware.
5. Build the Uno interface board (BSS138 module, two 1 kΩ/2 kΩ dividers). Run HW-02 (static level test, 10.5) with the Uno powered and **nothing connected to the ESP32**; confirm divided nodes ≤ 3.4 V.
6. Connect the UART wiring 8.5.B (and 8.5.C for the I²C phase), the reset FET drain to the Uno RESET pin, and the common GND. Ask for a photo before power-up of the controller; then run HW-01, HW-04, EV-00U; switch to I²C wiring for EV-00I.

**Stage 2 (STM32 Nucleo)**
7. Disconnect every Uno signal wire (leave GND). Resolve U-06 and U-07 with the Nucleo alone (upload test, one-pin toggle tests on the analyzer).
8. Connect 8.5.A one subsystem at a time (UART first, then heartbeat/reset, then SPI, then I²C), checking each on the analyzer before the next.

**Stage 3 (integration)**
9. Keep both wiring sets labelled for swapping; optional portable power build per 8.3 (U-15) with HW-03/HW-09.



# 9. Software and firmware specification

## 9.1 Toolchain, environments, build commands

| Item | Specification |
|---|---|
| Host OS | Linux/macOS/Windows with Python ≥ 3.10 (record the exact version in `docs/build_info.md`) |
| Build system | PlatformIO Core (`pip install platformio`; record version) |
| Controller | C++11/14, Arduino framework, `platform = espressif32@6.7.0`, `board = esp32dev`, `monitor_speed = 115200`; libraries `adafruit/Adafruit SSD1306 @ ^2.5.9`, `adafruit/Adafruit GFX Library @ ^1.11.9`, built-in `Wire`, `SPI`, `Preferences`. After the first clean build, pin the exact resolved versions (`pio pkg list`) in `platformio.ini` and `docs/build_info.md` (U-16) |
| AVR DUT (Uno, Stage 1; Nano optional) | `platform = atmelavr`; Uno: `board = uno` (Optiboot, 115200 upload; U-20); Nano: `board = nanoatmega328` or `nanoatmega328new` (U-13); libs `SoftwareSerial`, `Wire`. **Separate environments** `uno_uart`, `uno_i2c`, `nano_uart`, `nano_i2c`; the Uno and Nano are never built from the same environment |
| Nucleo DUT | `platform = ststm32`, `board = nucleo_f446re`, `framework = arduino` plus direct HAL calls (`stm32f4xx_hal.h`) for SPI/I²C slave |
| Host | `tools/requirements.txt`: `pyserial>=3.5`, `pytest>=7`, `numpy`, `scipy`, `pandas`, `matplotlib`, `jsonschema`, `pyyaml`, `rich` |
| Controller environments (`firmware/esp32/platformio.ini`) | `[env:measurement]` flags `-DAF_MEASUREMENT_BUILD=1`; `[env:test]` flags `-DAF_TEST_BUILD=1` (SIMFAIL, FAKEHB); `[env:native]` `platform = native`, `test_framework = unity`, `build_src_filter = +<core/*>` |
| Mandatory flags | `-DAF_BUZZER=NONE|PASSIVE|ACTIVE` (default NONE), `-DAF_FW_VERSION=\"x.y.z\"`, `-DAF_GIT_HASH=\"<hash>\"` (injected by `tools/inject_version.py` as a PlatformIO `extra_scripts` pre-script) |
| DUT builds | `python tools/build_dut.py --board {uno,nano,nucleo} --if {uart,spi,i2c} --fault {0..5} [--upload]`; wraps `pio run -d firmware/dut/<avr|stm32> -e <board>_<if>` with `PLATFORMIO_BUILD_FLAGS="-DAF_FAULT=<n> -DAF_DUT_IF=<IF> -DAF_BOARD=<UNO|NANO|NUCLEO>"` |

**Commands (all must work from a clean clone):**

```
python -m venv .venv && . .venv/bin/activate && pip install -r tools/requirements.txt platformio
pytest tests/model -v                                  # Python reference model (45 legacy + new tests)
pio test  -d firmware/esp32 -e native                  # C++ core compiled on the host (Unity)
pio run   -d firmware/esp32 -e measurement             # controller, measurement build
pio run   -d firmware/esp32 -e measurement -t upload   # flash controller
python tools/build_dut.py --board uno --if uart --fault 0 --upload        # Stage 1
python tools/build_dut.py --board nucleo --if uart --fault 0 --upload     # Stage 2
python tools/logger.py --port /dev/ttyUSB0 --out data/raw --label e2e01
python tools/run_matrix.py --plan tools/plans/ev01.yaml
python tools/analyze.py --manifest data/MANIFEST.csv --out data/processed
```

**Portability rule.** `firmware/esp32/src/core/` and `firmware/dut/common/` must contain **no Arduino or hardware headers**. They talk to hardware only through `core/platform.h` (`now_us()`, `now_ms()`, `gpio_*` not needed in core). A native implementation (`test/native_platform.cpp`) provides a virtual clock. This is what makes IT-01 (byte-for-byte equality with the Python model) possible.

## 9.2 Shared definitions (reference API; names are normative)

```cpp
// core/types.h  (Arduino-free)
enum class MutClass : uint8_t { VALID, EMPTY, MAX_LEN, OVERLENGTH, BAD_CRC, TRUNCATED, RANDOM, BAD_HEADER, BAD_LEN, SEQ_JUMP, COUNT };
enum class Expect   : uint8_t { ACK, NAK_LEN, NAK_CRC, NONE };
enum class Outcome  : uint8_t { CONFORMS, UNEXPECTED_REPLY, SILENT_GAP, LIVENESS_LOSS, RESET_DETECTED };
enum class MatchKind: uint8_t { MATCHED, LATE, DUPLICATE, UNSOLICITED, MALFORMED, NONE };
enum class Phase    : uint8_t { BASELINE, BOUNDARY, OVERLENGTH, CHECKSUM, MALFORMED, RANDOM, FREEFORM, DONE };

struct Profile { const char* id; uint32_t rate;      // baud, SPI Hz or I2C Hz
                 uint16_t interval_ms, reply_timeout_ms, t_hb_ms; uint8_t max_payload, overlength_len; uint8_t i2c_addr; };

struct TestCase { uint32_t idx; uint16_t seq; MutClass cls; Phase phase; Expect expect;
                  uint32_t prng_before, prng_after; uint8_t len_tx, len_full; uint8_t bytes[64]; uint64_t t_tx_us; };

struct Reply { bool valid; uint8_t status; uint16_t seq; uint64_t t_rx_us; MatchKind match; };
struct Diag  { bool valid; uint16_t boot; uint8_t flags, fault_count; uint16_t fault_seq; };
```

```cpp
// core/prng.h
void     prng_seed(uint32_t seed);            // seed==0 -> 0xC0DEC0DE
uint32_t prng_next();                         // x^=x<<13; x^=x>>17; x^=x<<5
uint32_t prng_state();
uint8_t  prng_byte();                         // low 8 bits of prng_next()
uint32_t prng_range(uint32_t n);              // n==0 -> 0; prng_next() % n
// core/frame.h
uint8_t  frame_xor(const uint8_t* f, uint8_t len);        // CMD^LEN^SEQ_L^SEQ_H^payload (eq. 1)
size_t   frame_build_valid(uint8_t* out, uint8_t cmd, uint16_t seq, const uint8_t* payload, uint8_t len);
Expect   frame_expected(MutClass c);                      // table 9.6.1
// core/mutation.h
void     mutation_build(TestCase& tc, MutClass c, uint16_t seq, const Profile& p);
// core/campaign.h
void     campaign_start(uint32_t seed, uint32_t duration_ms);
Phase    campaign_phase(uint32_t elapsed_ms);             // never returns an index outside tables
MutClass campaign_select(Phase ph);                       // static or adaptive per config
void     campaign_reward(MutClass c, Outcome o);          // no-op unless adaptive
// core/oracle.h
Outcome  oracle_classify(const TestCase& tc, const Reply& r, bool timeout);
bool     heartbeat_alive(uint64_t now_us, uint32_t t_hb_ms);
```

## 9.3 File-by-file specification: ESP32 controller (`firmware/esp32/`)

`Tests` column cites IDs from Section 11.

| File | Purpose and functions | Inputs → outputs; dependencies | Behaviour / algorithm; error handling | Tests |
|---|---|---|---|---|
| `platformio.ini` | Environments `measurement`, `test`, `native`; pinned libs | — | Section 9.1 | build in CI |
| `src/main.cpp` | `setup()`, `loop()` only | → `app_*` | No logic; ≤ 40 lines | build |
| `src/config/pins.h` | `constexpr uint8_t` pins from Section 8.4 | — | Single source of truth; `static_assert` that no pin is used twice | UT-16 |
| `src/config/build_flags.h` | Validates `AF_BUZZER`, measurement/test exclusivity | — | `#error` if both `AF_MEASUREMENT_BUILD` and `AF_TEST_BUILD` set | build |
| `src/config/profiles.{h,cpp}` | `const Profile* profile_get(id)`, table of Section 6 | id → Profile | Unknown id returns `nullptr`; callers abort run with `ABORTED_NO_DUT` | UT-13 |
| `src/core/platform.h` | `uint64_t now_us(); uint32_t now_ms();` | — | Arduino impl `esp_timer_get_time()`; native impl virtual clock | IT-01 |
| `src/core/types.h` | Section 9.2 | — | — | — |
| `src/core/prng.{h,cpp}` | `prng_*` | seed → u32 | Exact xorshift32 (13,17,5); state never 0 | UT-01 |
| `src/core/frame.{h,cpp}` | `frame_xor`, `frame_build_valid`, `frame_expected`, `frame_parse_reply(const uint8_t*, size_t, Reply&)`, `frame_parse_diag` | bytes → struct | Reply parse: sync 0x5A, 4 bytes (no XOR in reply by protocol); DIAG: sync 0x5B, 11 bytes, XOR over bytes 1–9; MALFORMED on bad length/XOR | UT-02/03/07 |
| `src/core/mutation.{h,cpp}` | `mutation_build()` builder per class (Section 9.6.1) | class, seq, profile, PRNG → `TestCase` | PRNG draw order fixed; redraw rule for forbidden `0xA5`; stores `prng_before/after`; `len_tx` (bytes actually sent) vs `len_full` | UT-02/04 |
| `src/core/campaign.{h,cpp}` | Phases, weights, selection, adaptive layer | elapsed ms, seed | Weight table of 9.6.1; `DONE` never indexes tables; adaptive off unless `ADAPTIVE=1`; `Wmax=4×base`, `ε=0.10` logged | UT-05/06/15 |
| `src/core/oracle.{h,cpp}` | `oracle_classify`, `heartbeat_alive`, `oracle_diag_update(const Diag&)` | reply, timeout, edges → `Outcome` | Section 9.6.2; boot counter change ⇒ `RESET_DETECTED`; `fault_count` delta recorded as ground truth | UT-08/09 |
| `src/core/events.h` | Event structs for the logger | — | — | UT-12 |
| `src/transport/transport.h` | Interface `begin(profile)`, `send(const uint8_t*, size_t)`, `poll_reply(Reply&)`, `request_diag(Diag&)`, `last_error()` | — | `send` non-blocking for UART; blocking ≤ 2 ms for SPI/I²C | — |
| `src/transport/uart_transport.cpp` | `Serial2.setRxBufferSize(512); Serial2.begin(rate, SERIAL_8N1, 16, 17)`; byte-stream reassembly into `Reply`/`Diag` | → | Sync-hunt on 0x5A/0x5B; 20 ms idle clears partial reply; `UNSOLICITED` when no frame outstanding. Self-test mode disables DUT semantics | UT-07, AT-01, HW-04 |
| `src/transport/spi_transport.cpp` | Transaction W (frame), wait `reply_gap_us` (1000), transaction R (5 bytes) | → | Section 9.6.3; `SPISettings(rate, MSBFIRST, SPI_MODE0)`; CS manual; **never** use deprecated `setClockDivider`; MISO `0xFF` ⇒ `SLAVE_ABSENT` (counts as transport error, aborts after 5 consecutive) | HW-10 |
| `src/transport/i2c_transport.cpp` | `Wire.beginTransmission(0x10); write; endTransmission()`; then `requestFrom(0x10, 4)` | → | Section 9.6.4; `endTransmission` codes logged (0 ok, 2 addr-NACK, 3 data-NACK, 4 other, plus 1/5 if present in the installed core); OLED quiesced (`display.ssd1306_command(SSD1306_DISPLAYOFF)`) during runs and restored after | HW-11 |
| `src/monitoring/heartbeat_isr.{h,cpp}` | `heartbeat_begin(pin)`, `heartbeat_last_edge_us()`, `heartbeat_edge_count()`, `heartbeat_ring_pop(Edge&)` | GPIO26 | `attachInterrupt(pin, isr, CHANGE)`; ISR `IRAM_ATTR`, no heap, no print; ignores edges closer than 10 ms; 64-entry ring, overflow counter logged | UT-09, HW-05 |
| `src/monitoring/diag_poller.{h,cpp}` | `diag_poll(transport&)`; scheduling every `K=50` frames, after every recovery, at run end | → `Diag` | Three consecutive invalid DIAG replies ⇒ `diag_unavailable` flag (logged; run continues on heartbeat only) | HW-12 |
| `src/monitoring/dut_reset.{h,cpp}` | `dut_reset_pulse(ms=20)` | GPIO33 | HIGH for 20 ms (FET on = RESET low) then LOW; waits 2 s boot grace (`reset_grace`) | HW-06 |
| `src/failure/failure_record.{h,cpp}` | Record struct: last 16 `TestCase`s, event type, timestamps, DIAG snapshot | event → record | Fixed-size, no heap | UT-10 |
| `src/failure/replay.{h,cpp}` | `replay_start(rec_idx, mode, R)`, `replay_tick()` non-blocking state machine | record → k/R | Cold: `DUT_RST`, wait `T_rec`; transmit **stored bytes verbatim**; observe 2×`T_hb`; failure = liveness loss or boot change | UT-10, HW-07 |
| `src/failure/minimiser.{h,cpp}` | `minimise_start(rec_idx)`, `minimise_tick()` | record → bytes | ddmin (9.6.5); budget 64; precondition DETERMINISTIC | UT-11 |
| `src/storage/failure_store.{h,cpp}` | `store_save(rec)`, `store_load_all()` | NVS (`Preferences`) | 20 records ring; CRC-checked; write only at event end (not per frame) | UT-17 |
| `src/log/jsonl_logger.{h,cpp}` | `log_event(...)` per Section 9.7 | → `Serial` | Buffer ≥ 2 KB; drop policy: **never drop** — if buffer full, block ≤ 2 ms then set `log_overflow` and invalidate run | UT-12 |
| `src/cli/serial_cli.{h,cpp}` | `cli_poll()`, command table of 9.8 | `Serial` → actions | Line-based, ≤ 128 chars; unknown ⇒ `{"ev":"cli_error"}`; never blocks | IT-06 |
| `src/app/app_state.{h,cpp}` | State machine of Figure 4; policy a/b | events → actions | Run verdict assignment: only the four vocabulary values | IT-04, E2E-05 |
| `src/ui/buttons.{h,cpp}` | Debounced events (50 ms) | GPIO | Internal pull-ups, active low | HW-08 |
| `src/ui/indicators.{h,cpp}` | LEDs, `buzzer_beep(pattern)` | state → pins | PASSIVE: LEDC 2 kHz; ACTIVE: DC on/off; NONE: no-op | HW-08 |
| `src/ui/oled_ui.{h,cpp}` | Menu, status, result screens | state → I²C | Updates ≤ 10 Hz; display OFF command during I²C runs | HW-08 |
| `test/native/*.cpp` | Unity tests UT-01…UT-17 | native build | Use `tests/vectors/vectors.json` | CI |

## 9.4 DUT reference firmware (`firmware/dut/`)

### 9.4.1 Common behaviour (`common/af_dut_protocol.h`, Arduino-free parser)

| Requirement | Detail |
|---|---|
| Parser | States WAIT_SYNC → CMD → LEN → SEQ_L → SEQ_H → PAYLOAD → XOR. Inter-byte timeout 30 ms silently returns to WAIT_SYNC |
| Replies | `LEN > maxPayload` ⇒ NAK 0x02 immediately, then DISCARD until an idle gap ≥ max(3 ms, 5 character times). XOR mismatch ⇒ NAK 0x03. Valid ⇒ ACK. `CMD 0x01` data, `CMD 0x02` DIAG. EMPTY (LEN=0, 6-byte frame) must be accepted and ACKed. Unknown CMD with valid XOR ⇒ NAK 0x02 |
| Heartbeat | Toggle one GPIO every 100 ms from the **main loop** (no timer interrupt), initial LOW |
| Debug | `DUT_DEBUG=0` default; no serial printing in frame path in measurement builds |
| `.noinit` state | `struct { uint32_t magic; uint16_t boot; uint8_t fault_count; uint16_t fault_seq; } af_state` in `.noinit`. If `magic != 0xAF5EED01` at start: initialise (`boot=1, fault_count=0`), set magic; else `boot++` |
| DIAG request | `A5 02 00 SEQ_L SEQ_H XOR` |
| DIAG reply (11 B) | `5B SEQ_L SEQ_H 00 BOOT_L BOOT_H FLAGS FCOUNT FSEQ_L FSEQ_H XOR` with `XOR = bytes[1..9]`; `FLAGS` bit0 = fault build active, bit1 = hardware watchdog enabled |
| Watchdog | Disabled in baseline; `DUT_WDT=1` enables IWDG (Nucleo) / WDT (AVR) with 1 s timeout for optional reset-type tests |

### 9.4.2 Seeded faults (`-DAF_FAULT=n`; **synthetic, disclosed as such**)

A fault records itself **before** it acts: `fault_count++; fault_seq = SEQ of triggering frame` (D-19).

| n | Name | Trigger (on a received frame) | Effect | Intended test |
|---|---|---|---|---|
| 0 | Clean | none | none | False-event rate |
| 1 | Length check missing | `LEN > maxPayload` | `while(1);` (hang, no NAK) | OVERLENGTH, BAD_LEN |
| 2 | Checksum handling | XOR mismatch | blocks main loop for 2000 ms, then resumes | Transient stall vs `T_hb` |
| 3 | Truncation handling | inter-byte timeout with ≥ 8 bytes received | `while(1);` | TRUNCATED |
| 4 | Data-dependent | valid frame with `LEN >= 16` **and** `payload[0] == 0x7E` (≈ 1/256 of such frames) | `while(1);` | Rare-input discovery |
| 5 | Fast reset | valid frame with `LEN == maxPayload` **and** `payload[0] == 0xFF` | `NVIC_SystemReset()` / `wdt_enable` + spin / `ESP.restart()`, reset in ≲ 50 ms | Heartbeat-only vs DIAG |

For I²C (maxPayload 16) the `LEN >= 16` condition in F4 means exactly 16; for F5 `LEN == 16`.

### 9.4.3 Per-board files

| File | Purpose | Specifics |
|---|---|---|
| `dut/avr/src/main.cpp` | AVR DUT for the **Uno (Stage 1)** and, optionally, the Nano (`-DAF_BOARD=UNO|NANO`); UART and I²C in separate `AF_DUT_IF` builds; the board id is logged in `diag` flags of the host manifest and never shared between result sets | UART via `SoftwareSerial(rx=3, tx=2)` 9600; heartbeat D4; I²C slave 0x10: `onReceive` copies ≤ 32 B into a buffer parsed in `loop()`; `onRequest` returns the pending reply or `FF FF FF FF`; **disable AVR pull-ups after `Wire.begin`**; no debug prints; `.noinit` via `__attribute__((section(".noinit")))` |
| `dut/stm32/src/main.cpp` | Nucleo UART DUT | `HardwareSerial` USART1 (PA10 RX, PA9 TX) 115200; heartbeat PB5; RX via interrupt ring ≥ 256 B |
| `dut/stm32/src/spi_slave.cpp` | Nucleo SPI DUT | HAL SPI1 slave, mode 0, software NSS; PA4 as EXTI input: falling edge arms DMA RX (64 B) with the preloaded TX buffer; rising edge stops DMA, computes `received = 64 − NDTR`; a **W** transaction (received ≥ 6) is parsed and the reply buffer prepared for the next transaction; an **R** transaction (5 bytes of 0x00 received) returns `RDY,5A,SEQ_L,SEQ_H,STATUS` from the prepared buffer (`RDY=0x00` and zeros if none). Distinguish W/R by length and first byte (`0xA5` ⇒ W) |
| `dut/stm32/src/i2c_slave.cpp` | Nucleo I²C DUT | Arduino `Wire` slave on PB7/PB6 (I2C1) at 0x10, same logic as the AVR DUT; buffer ≤ 32 B |
| `dut/esp32/src/main.cpp` (optional) | Second-ESP32 UART DUT | `Serial2`, heartbeat GPIO18; `RTC_NOINIT_ATTR` for `af_state` (retention across EN reset is U-14) |
| `dut/common/af_dut_protocol.h` | Parser + DIAG + faults | Compile-time `AF_MAX_PAYLOAD` (32 or 16), 100 % host-testable (`tests/host/test_dut_parser.cpp`) |

## 9.5 Host tools and Python reference model

| File | Purpose | Behaviour |
|---|---|---|
| `tests/model/prng.py`, `frame.py`, `mutation.py`, `campaign.py`, `oracle.py` | Reference model | Mirrors Section 9.6 exactly (this model, not the legacy `test_core.py`, is the golden source; the 45 legacy tests are ported or kept and must pass) |
| `tests/vectors/gen_vectors.py` → `vectors.json` | Golden vectors | PRNG outputs (seeds 1, `0xC0DEC0DE`, `0xFFFFFFFF`), frames for every class × 100 seeds, phase table, expected replies |
| `tools/logger.py` | Capture | `--port --baud 115200 --out data/raw --label --duration`; reads lines, validates JSON and the `n` counter, adds host receive time `host_t`, writes `run.jsonl` + `console.txt`, creates the run folder and `sha256.txt`; `--cmd "START"` style automation; exits non-zero on gap |
| `tools/run_matrix.py` | Experiment driver | YAML plan (cells × seeds × profiles); flashes DUT builds via `build_dut.py`; **pauses with a printed wiring instruction when the physical wiring must change**; resets, runs, saves, appends `MANIFEST.csv`; resumes after interruption |
| `tools/analyze.py` | Statistics | Per-run summaries; Clopper–Pearson (`scipy.stats.beta.ppf`), Wilson, exact McNemar (`scipy.stats.binomtest`), Kaplan–Meier + log-rank (own implementation checked against a toy example), bootstrap median (10,000 resamples, fixed seed); writes `data/processed/*.csv` |
| `tools/make_figures.py` | Figures | Detection bars with intervals, KM curves, latency histograms, conformance heat-map |
| `tools/la_decode.py` | Logic-analyzer helper | Reads CSV exports (Section 10.2), decodes UART frames with a given baud, checks equality with `run.jsonl` `tx` bytes (HW-07, EV-04) |
| `tools/inject_version.py`, `tools/build_dut.py` | Build helpers | Inject git hash, flags |
| `schemas/run.schema.json`, `failure.schema.json` | JSON Schema | Draft-07 schemas of Section 9.7 |

## 9.6 Algorithm specifications

### 9.6.1 Frame, classes, expected replies, PRNG order, phase weights

```
Frame:  SYNC=0xA5 | CMD | LEN | SEQ_L | SEQ_H | payload[LEN] | XOR        XOR = CMD ^ LEN ^ SEQ_L ^ SEQ_H ^ p0 ^ ... ^ p(LEN-1)   (paper eq. 1) [V]
Reply:  0x5A | SEQ_L | SEQ_H | STATUS (0x00 ACK, 0x02 NAK-length, 0x03 NAK-checksum)
```

`P` = profile (`maxPayload`, `overlengthLen`). `seq` is a 16-bit counter that starts at 0 each run, +1 per frame (wraps).

| Class | Construction | Expected | Notes |
|---|---|---|---|
| VALID | `LEN=8`; payload PRNG bytes | ACK | — |
| EMPTY | `LEN=0` | **ACK** | paper left it "DUT-defined"; fixed |
| MAX_LEN | `LEN=P.max` | ACK | — |
| OVERLENGTH | `LEN=P.overlength`; payload drawn **once**; XOR for declared LEN | NAK 0x02 | UART 51 B, I²C 30 B |
| BAD_CRC | valid frame, `XOR ← ~XOR` | NAK 0x03 | — |
| TRUNCATED | valid frame with `LEN=12` (18 B); transmit first `⌊18/2⌋=9` B only | **NONE** | next frame only after interval ≥ 30 ms + margin |
| RANDOM | `LEN = 1 + prng_range(P.max)`; PRNG payload | ACK | — |
| BAD_HEADER | sync byte = random in 1..255 **excluding 0xA5**; rest valid; payload/header bytes equal to 0xA5 are redrawn | NONE | prevents a spurious second frame |
| BAD_LEN | `LEN=0xFF`; 8 payload bytes + XOR follow | NAK 0x02 | — |
| SEQ_JUMP | valid frame, `SEQ = seq + 0x0100 + prng_range(0xFF00)` (mod 2¹⁶), XOR recomputed | **ACK** (SEQ echoed) | neither DUT checks sequence |

For I²C, TRUNCATED is realised as a write of the first 9 bytes only (STOP after 9). For SPI, as a CS-framed transfer of 9 bytes.

**PRNG draw order (C++ ≡ Python):** (1) `campaign_select` draws; (2) header draws (sync byte, SEQ jump); (3) `RANDOM` length; (4) payload bytes in index order; redraws replace the offending byte in place using further draws. `prng_before/after` are stored per case.

**Phase table** (elapsed ms; weights order `[VALID, EMPTY, MAX, OVER, CRC, TRUNC, RAND, HDR, LEN, SEQ]` — the values currently in the code **[V]**):

| Phase | Window | Weights |
|---|---|---|
| BASELINE | 0–5 s | 80,15,5,0,0,0,0,0,0,0 |
| BOUNDARY | 5–10 s | 10,30,40,10,0,10,0,0,0,0 |
| OVERLENGTH | 10–15 s | 5,5,10,60,5,10,5,0,0,0 |
| CHECKSUM | 15–20 s | 5,5,5,10,60,5,10,0,0,0 |
| MALFORMED | 20–25 s | 5,5,5,10,10,20,15,15,10,5 |
| RANDOM | 25–30 s | 5,5,5,10,10,10,30,10,10,5 |
| FREEFORM | ≥ 30 s | 10,8,8,12,12,12,18,10,8,4 |

Selection: `total=Σw; roll=prng_range(total)`; walk cumulative sum. Time excludes paused intervals. `DURATION` custom via CLI or OLED ± 10 s.

### 9.6.2 Oracle and heartbeat

```
ISR(CHANGE on GPIO26): t=esp_timer_get_time(); if (t-last_edge < 10000) return; ring.push({level,t}); last_edge=t;
heartbeat_alive(now) = edge_seen_in_run AND (now - last_edge) <= T_hb(350 ms)     // adaptive disabled
reset_grace: after dut_reset_pulse, liveness is ignored for 2 s and the 'edge_seen' flag cleared.

each loop():
   reply = transport.poll_reply()                       // seq-matched (D-10)
   if (awaiting && (reply.valid || now - t_tx > reply_timeout)):
         outcome = oracle_classify(tc, reply, timeout)  // CONFORMS | UNEXPECTED_REPLY | SILENT_GAP
         log(outcome); campaign_reward(tc.cls, outcome); awaiting=false
   if (!heartbeat_alive(now)): handle_liveness_loss()   // freeze last 16, policy a/b
   if (frames_since_diag >= 50 || after_recovery): diag = transport.request_diag(); compare boot/fcount
classify:  expected==NONE: reply.valid? UNEXPECTED_REPLY : CONFORMS
           expected!=NONE: !reply.valid? SILENT_GAP : (reply.status==expected && reply.seq==tc.seq ? CONFORMS : UNEXPECTED_REPLY)
```

### 9.6.3 SPI mapping (new)

Transaction **W**: `CS↓`, shift the frame bytes (`len_tx`), `CS↑`. Wait `reply_gap_us=1000`. Transaction **R**: `CS↓`, clock 5 bytes of `0x00`, `CS↑`; MISO returns `RDY, 0x5A, SEQ_L, SEQ_H, STATUS`. `RDY=0x01` valid reply; `0x00` none; all `0xFF` ⇒ slave absent (pull-up). For classes with `Expect::NONE`, `RDY==0x00` is CONFORMS. DIAG = W with the DIAG frame, then R of 11 bytes (`RDY` + 10 reply bytes → read 11 bytes total).

### 9.6.4 I²C mapping (new)

Frames always target `0x10`. Transaction W: `beginTransmission(0x10)`, `write(frame)`, `endTransmission()` (all frames ≤ 30 B). Transaction R: `requestFrom(0x10, 4)`; reply `5A SEQ_L SEQ_H STATUS` or `FF FF FF FF` (none). **Address-NACK and data-NACK are reported separately**; an address NACK from 0x10 is a *transport/DUT-absent* event (counts toward `ABORTED_NO_DUT` after 5 consecutive), not a conformance outcome. An optional `ADDR_SCAN` mode (default off) sends one-byte writes to random 7-bit addresses **excluding 0x10 and 0x3C**; expected = address NACK; reported separately, never as DUT conformance.

### 9.6.5 Replay and ddmin

```
replay(rec, mode, R): for i in 1..R:
      if mode==cold: dut_reset_pulse(); wait heartbeat up to T_rec; read DIAG baseline
      transmit rec.bytes verbatim (len_tx bytes); observe 2*T_hb
      failed = !alive OR diag.boot changed OR diag.fault_count increased
   k = Σ failed;   class = DETERMINISTIC if k==R; INTERMITTENT if 0<k<R; NOT_REPRODUCED if k==0

ddmin(rec): P = payload bytes; n = 2
   while len(P) >= 2:
       split P into n chunks; found = false
       for each chunk c: cand = P \ c; rebuild LEN/XOR (BAD_CRC keeps inverted XOR; BAD_HEADER keeps corrupt sync)
            if probe(cand) fails: P = cand; n = max(n-1,2); found = true; break
       if !found: if n >= len(P): break else n = min(2n, len(P))
   probe = dut_reset_pulse(); wait alive; transmit; observe 2*T_hb; stop at 64 probes
   output {orig_len, min_len, probes, bytes}
```

### 9.6.6 Adaptive layer (off by default)

State `w_c = base_c(phase)`; on outcome `o` for class `c`: if `o ∈ {UNEXPECTED_REPLY, SILENT_GAP, LIVENESS_LOSS, RESET_DETECTED}` then `w_c ← min(Wmax_c, w_c + 1)` where `Wmax_c = 4 × base_c(phase)` (classes with base 0 stay 0); selection mixes ε = 0.10 uniform choice over classes with base > 0 (drawn from the PRNG, order logged). Weights reset at each phase change. Everything is logged in `run_start`.

### 9.6.7 Legacy index (optional display)

`CI = floor(100 × conforming / total)`; label "conformance index"; never in research outputs.

## 9.7 Log schema (JSONL, one object per line; `n` strictly increasing; `t_us` controller time)

```
{"n":1,"t_us":512,"ev":"run_start","fw":"2.0.0","git":"abc1234","flags":"MEASUREMENT","profile":"nucleo_uart","board":"nucleo","if":"uart","rate":115200,"interval_ms":50,"reply_timeout_ms":20,"t_hb_ms":350,"seed":3235823838,"policy":"continue","mode":"fuzz","adaptive":0,"duration_s":60,"fault_build":"unknown"}
{"n":2,"ev":"tx","seq":0,"idx":0,"cls":"VALID","phase":"BASELINE","expect":"ACK","len_tx":14,"bytes":"A5010800...","prng_before":..,"prng_after":..}
{"n":3,"ev":"rx","seq":0,"status":0,"lat_us":5120,"match":"MATCHED"}
{"n":4,"ev":"outcome","seq":0,"outcome":"CONFORMS"}
{"n":..,"ev":"diag","boot":1,"flags":1,"fcount":0,"fseq":0}
{"n":..,"ev":"liveness_loss","age_ms":412,"last_seqs":[...]}
{"n":..,"ev":"recovery","ms":890,"boot":2}
{"n":..,"ev":"replay","mode":"cold","R":5,"k":5,"class":"DETERMINISTIC","rec":3}
{"n":..,"ev":"minimise","rec":3,"orig":51,"min":8,"probes":23,"bytes":"..."}
{"n":..,"ev":"run_end","packets":..,"counts":{"CONFORMS":..,...},"per_class":{...},"verdict":"COMPLETED","log_overflow":0}
```

`schemas/run.schema.json` formalises every event. `fault_build` is set by the host (`--fault`) in `MANIFEST.csv`, not by the controller.

## 9.8 Serial CLI

`START`, `STOP`, `PAUSE`, `STATUS`, `EXPORT`, `REPLAY <rec> <cold|warm> <R>`, `MINIMISE <rec>`, `RESET`, `RESULT`, `HBRAW`, `HELP`, `VERSION`, `BOARD <uno|nucleo|nano|esp32>`, `PROTO <uart|spi|i2c>`, `PROFILE <id>`, `DURATION <s>`, `SEED <u32 ≠ 0>`, `POLICY <stop|continue>`, `MODE <fuzz|valid_only|random_bytes|wiring>`, `ADAPTIVE <0|1>`, `DIAGPOLL <0|1>` (EV-05 only), `DIAG`, `DUTRST`. Test build only: `SIMFAIL`, `FAKEHB`. Each command answers with one JSON line.

## 9.9 Firmware execution sequence

1. `setup()`: `Serial.begin(115200)` (or higher via `LOGBAUD`), log banner; initialise pins in safe states (`DUT_RST` LOW, buzzer off, LEDs off); OLED, buttons, heartbeat ISR; load stored records; task watchdog 5 s on the main task.
2. `loop()` (never `delay()` > 2 ms): buttons → `cli_poll()` → `app_tick()` (state machine; in RUN: pacing, mutation, transport send) → reply/oracle tick → replay/minimiser tick → UI refresh (≤ 10 Hz).
3. End of run: finalise counts, `run_end`, store summary, return to MENU.
Error handling: transport errors are logged as `transport_error` and are **not** DUT outcomes; five consecutive errors ⇒ `ABORTED_NO_DUT`; logger overflow ⇒ run marked invalid.

# 10. Test equipment and logic-analyzer procedures

## 10.1 Equipment and roles

| Equipment | Status | Role |
|---|---|---|
| Logic analyzer | **Available** (model, channels, sample rate, voltage range: U-01) | Independent observation of wire activity, timing, decoding |
| Multimeter | **Required; availability unconfirmed (U-02)** | Static voltages, resistances, continuity |
| Oscilloscope | **Not assumed** | Needed only for the items listed as "scope required" in 10.4 |
| Second PC USB port / hub | Needed | Controller and DUT each on own USB |

## 10.2 Logic-analyzer capture procedure (vendor-neutral)

1. **Ground first.** Connect the analyzer GND to the controller GND before any signal lead.
2. **Threshold.** Set the input threshold per U-01 (for 3.3 V logic a ≈ 1.6 V threshold is typical; follow the device's manual). Tap only 3.3 V nodes (for the Uno: the divided node), unless U-01 confirms 5 V tolerance.
3. **Channel plan** (record the plan used in `notes.md`):

| Channel | Default (UART/SPI runs) | EV-05 latency runs | I²C runs |
|---|---|---|---|
| CH0 | GPIO17 TX | GPIO17 TX | GPIO17 TX (idle) |
| CH1 | GPIO16 RX | GPIO16 RX | GPIO16 RX (idle) |
| CH2 | GPIO26 heartbeat | GPIO26 heartbeat | GPIO26 heartbeat |
| CH3 | GPIO5 CS | **GPIO4 (FAIL LED) event marker** | GPIO21 SDA |
| CH4 | GPIO18 SCK | GPIO33 `DUT_RST` | GPIO22 SCL |
| CH5 | GPIO23 MOSI | — | — |
| CH6 | GPIO19 MISO | — | — |
| CH7 | GPIO33 `DUT_RST` | — | GPIO33 `DUT_RST` |

4. **Sample rate:** UART at 115200 baud: ≥ 4 MS/s; UART 9600: ≥ 1 MS/s; heartbeat/event timing: ≥ 1 MS/s; SPI: ≥ 4 × SCK (decode) and preferably ≥ 10 × SCK (edge timing); I²C 100 kHz: ≥ 2 MS/s. Never exceed what U-01 says the analyzer sustains on the channels used.
5. **Trigger:** falling edge of CH0 (UART start bit), CS fall (SPI), SDA fall with SCL high (I²C START), or manual for long heartbeat captures.
6. **Decoders:** Async Serial (baud, 8N1, LSB first, idle high); SPI (CPOL=0, CPHA=0, MSB first, CS active low); I²C (7-bit, show ACK/NACK). Configure and save the session.
7. **Export:** (a) raw digital CSV (timestamp, channel levels) and (b) decoded-protocol CSV; filenames `capture_<run_id>.csv`, `decoded_<run_id>.csv`; store the native session file alongside. `tools/la_decode.py` accepts these CSVs.
8. **Time alignment:** analyzer time and controller `t_us` are not synchronised. Use the first TX frame start (`tx` event idx 0) as an alignment anchor; cross-device latency measures use only analyzer timestamps (event marker on CH3).
9. **Vendor-neutral fallback:** if the vendor software cannot export CSV, use `sigrok-cli`/PulseView if the device is supported (U-01 records which).

## 10.3 Verified-bandwidth rule

With analyzer sample rate `f_s` (verified in HW-14), the **maximum SPI clock that may be used and reported** is `f_SCK ≤ ⌊f_s / 4⌋`, rounded down to a member of {1, 2, 4} MHz (D-17). Example: `f_s = 24 MS/s` ⇒ 6 MHz ⇒ 4 MHz maximum. Any SPI clock above this requires an oscilloscope.

## 10.4 What can and cannot be established

| Quantity | Logic analyzer | Multimeter | Needs oscilloscope |
|---|---|---|---|
| UART baud, framing, byte values, reply latency (µs) | **Yes** | — | — |
| Heartbeat period, gaps, stop time | **Yes** (µs) | — | — |
| `DUT_RST` pulse width, reset-to-first-heartbeat time | **Yes** | — | — |
| SPI mode, clock frequency (≤ f_s/4), bytes, CS framing | **Yes** | — | — |
| I²C START/STOP, address, ACK/NACK, byte values | **Yes** | — | — |
| Controller frame stream vs log (byte-identical replay) | **Yes** | — | — |
| Logic *level* is above/below a threshold | Yes (binary) | — | — |
| Actual high/low voltage values (static) | No | **Yes** (steady level test) | — |
| Rail voltages, current draw | No | **Yes** (current via series meter or USB meter) | — |
| Pull-up resistances | No | **Yes** (power off) | — |
| Rise/fall time, overshoot, ringing, ground bounce | No | No | **Yes** |
| SPI above f_s/4, signal integrity at 10 MHz | No | No | **Yes** |
| Brief supply dips / brown-out onset | No | No (average only) | **Yes** |
| Buzzer audio frequency | No | No | Yes (or audio app) |

**Consequences:** the project reports voltages only as static multimeter readings; claims about signal integrity, rise times and SPI > f_s/4 are **not** made.

## 10.5 Static level test (HW-02) — procedure without an oscilloscope

For each DUT output used (Uno D2, D4 in Stage 1; Nucleo PA9, PB5, PA6 in Stage 2; ESP32 GPIO17, 33): run `firmware/tools/level_test/<board>` which, on reset, drives the pin HIGH for 30 s, then LOW for 30 s, repeating. Measure with the multimeter (DC volts, black lead on GND) at the **pin side after any divider/shifter**. Record HIGH and LOW readings. Repeat with the Uno powered through its USB port (VCC measured at the 5V pin). The heartbeat's normal toggling is **not** used for level measurement (the average reading would be misleading).

# 11. Test plan: unit, integration, algorithm and hardware tests

Level tags: **[HOST]** PC/native build; **[SIM]** logic driven by a mock DUT (never reported as hardware evidence); **[HW]** physical. Thresholds appear only where derivable; otherwise "baseline" = established by repeated clean runs and recorded with its derivation. Every test stores: command, commit, build flags, raw output; [HW] tests also store analyzer captures or photos under `results/test_evidence/<ID>/`.

## 11.1 Unit tests

| ID | Lvl | Objective | Procedure | Pass/fail | Evidence |
|---|---|---|---|---|---|
| UT-01 | HOST | PRNG parity C++↔Python | 10,000 outputs for seeds `0xC0DEC0DE`, 1, `0xFFFFFFFF`; seed 0 ⇒ `0xC0DEC0DE` | identical | diff log |
| UT-02 | HOST | Frame builder determinism, eq. (1) | 10 classes × 1,000 seeds, both profiles; independent XOR recomputation | byte-identical; sizes: VALID 14 B, EMPTY 6, MAX_LEN 38, OVERLENGTH 51, TRUNCATED 9 transmitted (UART) | hex diff |
| UT-03 | HOST | Expected-reply table | compare code table with `docs/protocol_spec.md` | equal | log |
| UT-04 | HOST | No stray `0xA5` | 100,000 BAD_HEADER and TRUNCATED frames | 0 violations | scan |
| UT-05 | HOST | Phase mapping and bounds | times 0, 4999, 5000, …, 29999, 30000, 299999; pause/resume; AddressSanitizer | correct; ASan clean | log |
| UT-06 | HOST | Class distribution | 100,000 draws per phase; χ² vs weights | p > 0.001 each phase | table |
| UT-07 | HOST | Reply/DIAG parser | clean, split, noisy, truncated, duplicate, 16-bit SEQ, bad XOR | correct labels | log |
| UT-08 | HOST | Oracle matrix | 10 classes × {ACK, NAK2, NAK3, none, malformed} | outcome per 9.6.2 | log |
| UT-09 | HOST | Heartbeat evaluator | noise edges, 100 ms steady, stop at 349/351 ms, resume, slow 250 ms | no loss at 349; loss at >350; noise ignored | log |
| UT-10 | HOST | Replay sends stored bytes | mock transport, 5 replays | transmitted == stored | capture |
| UT-11 | HOST | ddmin | synthetic oracle "fails iff payload contains 0x7E" | 1-byte payload; ≤ 64 probes | log |
| UT-12 | HOST | JSONL logger | 10,000 events | all valid JSON; `n` gapless | log |
| UT-13 | HOST | Pacing arithmetic | compute frame times | 53.1 ms / 4.2 ms (9600), 4.4 ms / 0.35 ms (115200) within 0.1 ms | log |
| UT-14 | HOST | Legacy 45 tests | `pytest tests/` | 45 pass (execution not yet reproduced) | output |
| UT-15 | HOST | Adaptive bounds | 10⁶ synthetic updates | weights ≤ `Wmax`; every base>0 class still sampled | log |
| UT-16 | HOST | Pin table | `static_assert`/script: no duplicate GPIO, forbidden pins unused | pass | log |
| UT-17 | HOST | Store CRC | corrupt a record | rejected | log |
| UT-18 | HOST | DUT parser (`af_dut_protocol.h`) | feed all 10 classes bytewise incl. 0xFF length, empty frame, truncations | expected replies; no hang; faults F1–F5 fire exactly on their triggers | log |

## 11.2 Integration and algorithm tests

| ID | Lvl | Objective | Procedure | Pass/fail |
|---|---|---|---|---|
| IT-01 | HOST | C++ core = Python model over a campaign | virtual clock, seed S, 300 s, mock transport | byte-identical stream |
| IT-02 | SIM | Oracle/campaign/replay/ddmin vs mock DUT F0–F5 | native campaigns | F0 no events; each Fk detected, replayed, minimised. **Labelled SIMULATED**, never in results tables |
| IT-03 | HW | Controller ↔ Nucleo UART F0, 60 s | run | link up, replies matched |
| IT-04 | SIM | State machines under injected failures | `AF_TEST_BUILD` SIMFAIL during replay/minimise; BACK mid-run; STOP | no deadlock; clean return to MENU |
| IT-05 | HOST | Logger pipeline | IT-03 stream → `logger.py` → schema validation → recomputed summary | equals `run_end` |
| IT-06 | HOST | CLI robustness | malformed command lines | no crash, error JSON |
| AT-01 | HW | Controller TX/RX path | jumper GPIO17→GPIO16; 10,000 frames lengths 0–45 at 9600 and 115200 | 0 byte errors |
| AT-02 | HOST | Classifier sensitivity on synthetic streams | known events | flagged, none invented |
| AT-03 | HW | Conformance on clean DUT | EV-03 data | every non-conforming event root-caused; false-event rate with 95 % interval recorded as **baseline** |

## 11.3 Hardware tests

| ID | Objective | Setup / procedure | Expected | Pass/fail | Evidence |
|---|---|---|---|---|---|
| HW-01 | DUT bring-up and heartbeat quality | Flash F0; analyzer CH2; ≥ 600 edges; compute mean, σ, max gap. First resolve U-06 | toggle ≈100 ms | max gap ≤ 175 ms (design margin: half of `T_hb`) else change DUT or `T_hb` | CSV + stats |
| HW-02 | Static voltage levels | Section 10.5 | inputs to ESP32 ≤ 3.4 V target (absolute maximum ≈ 3.6 V, U-18) and ≥ 2.5 V when high; ESP32→Uno high ≥ 0.6 × measured Uno VCC | all met with margin; any breach ⇒ fix circuit and repeat | photo + table |
| HW-03 | Power rails | multimeter; USB meter if available | 3V3 stable | no rail sag during campaign (record min/max); portable option: `3V3` ≥ 3.2 V | table |
| HW-04 | UART link integrity | VALID-only, 1,000 frames per profile | ACK for every frame | loss rate reported with 95 % interval; **any loss root-caused** (the old data implied ≈ 90 % silence) | JSONL + capture |
| HW-05 | Heartbeat timestamp accuracy | analyzer vs ISR timestamps, ≥ 1,000 edges | agree | |Δ| ≤ 1 ms (design target) | CSV |
| HW-06 | `DUT_RST` | analyzer CH7 + DIAG; 20 pulses | reset each time; boot counter +1 | all; for the Uno: HV side, no > 3.6 V seen at GPIO33 (multimeter on idle) | capture |
| HW-07 | Replay exactness | analyzer decode of original vs replayed frame, each of 10 classes | identical bytes | 10/10 | decoded CSV |
| HW-08 | UI | Checklist + video: each button once, LEDs, OLED screens, buzzer (per 8.7), boot with each button released and pressed | as specified | checklist 100 % | video |
| HW-09 | Battery (optional) | 30 min campaign on battery | no reset | record runtime; no target invented | log |
| HW-10 | SPI | analyzer decode at 1, 2, 4 MHz (≤ f_s/4); slave echo; MISO unplugged | replies; 0xFF when absent | reported clock = measured clock | captures |
| HW-11 | I²C | analyzer decode; frame to 0x10; reply read; OLED undisturbed | ACK; reply | as specified | captures |
| HW-12 | Seeded-fault builds | Send each trigger frame by hand/CLI to each fault build; read DIAG | F1–F5 behave per 9.4.2; `fcount`, `fseq` correct | all | log |
| HW-13 | `.noinit` retention (U-14) | write state, `DUT_RST`, read DIAG | `boot` +1, `fcount` retained | per board | log |
| HW-14 | Analyzer capability (U-01) | Capture a known 1 MHz square wave from the Nucleo | measured frequency within 5 % at the chosen rate | sets `f_s` for 10.3 | capture |

## 11.4 End-to-end tests

| ID | Objective | Procedure | Pass/fail |
|---|---|---|---|
| E2E-01 | Clean UART | 5-min Deep, F0, 3 repeats on the stage's DUT (Uno in Stage 1, Nucleo in Stage 2) | no liveness loss; conformance ≥ AT-03 baseline once established; logs complete |
| E2E-02 | Seeded faults | EV-01 subset (one seed per cell/fault) | events raised, frozen, replayed, minimised |
| E2E-03 | SPI | F0 and F1 on Nucleo (Stage 2) | as above |
| E2E-04 | I²C | F0 and F1 on the stage's DUT (Uno, then Nucleo) | as above |
| E2E-05 | Negative tests | no DUT ⇒ `ABORTED_NO_DUT`; pull HB wire ⇒ liveness loss; disconnect RX ⇒ silent gaps, no liveness event; wrong baud ⇒ wiring check fails; unplug DUT power ⇒ `ABORTED_DUT_DEAD` | behaviour as stated |
| E2E-06 | Soak | 60 min | no controller reset; min free heap logged and not trending down; logger gapless |

## 11.5 Pipeline verification tests (result-generation chain)

These prove that what is *reported* equals what was *recorded*. They are part of the Stage 1 gate and are re-run at every later gate.

| ID | Lvl | Objective | Procedure | Pass/fail | Evidence |
|---|---|---|---|---|---|
| PL-01 | HW | End-to-end smoke | One real 60 s run: controller → `logger.py` → `MANIFEST.csv` → `analyze.py` → table and figure | Table and figure produced from raw data without manual edits | files + command log |
| PL-02 | HOST | Independent recomputation | A separate short script recomputes counts (per-class, per-outcome, events) from `run.jsonl` | Equals controller `run_end` and `analyze.py` output exactly | diff |
| PL-03 | HOST | Analysis determinism | Run `analyze.py` twice (fixed bootstrap seed) | Output files hash-identical | sha256 |
| PL-04 | HW | Analyzer cross-check | `la_decode.py` on ≥ 3 captured runs per cell | Decoded frames equal logged `tx` bytes for 100 % of frames; decoded replies equal logged `rx` | decoded CSV + diff |
| PL-05 | HOST | Manifest integrity | Verify every `sha256.txt` and manifest row | No missing or altered file | report |

## 11.6 Test-to-stage mapping

| Tests | Stage |
|---|---|
| UT-01…UT-18, IT-01, IT-05, IT-06, AT-01, HW-08 (controller UI), U-09, U-16, U-18 | 0 |
| HW-01…HW-07, HW-11 (I²C), HW-12…HW-14, IT-03, AT-03, PL-01…PL-05, E2E-01/02/04/05, EV-00U/I, EV-01…EV-05 on Uno cells | 1 |
| HW-10 (SPI), HW-01…HW-07, HW-11, HW-12, HW-13 on the Nucleo, E2E-03, EV-00U/S/I, EV-01, EV-03, EV-04, EV-05 (reduced), EV-02 (reduced), **EV-06** on Nucleo cells | 2 |
| HW-03, HW-09 (optional), E2E-06, INT-01…INT-08, EV-R regression | 3 |

Tests that name a "Nano" in earlier text apply to the **Uno** unless the optional Nano stage is run.


# 12. Experiments (real hardware only, executed stage by stage)

**Common rules.** Measurement build only. Each run is one folder (Section 13). DUT firmware build hash and fault number are recorded. Runs are randomised in order within a stage. Warm-up: the first 3 VALID frames are excluded. `DUT_RST` before every run. Seeds: `seed_k = 0xC0DEC0DE + 977·k` (mod 2³²), k = 0…29, plus the default seed once. A run is **invalid** (kept, flagged, re-run) if the logger line counter has a gap, flags are not `MEASUREMENT`, `WIRING_CHECK` failed, or the DUT build/fault number does not match the plan. Simulated results never enter these experiments.

**Cells (one cell = one board × interface × profile):**

| Cell | Profile | Stage |
|---|---|---|
| **U1** | `uno_uart` | 1 |
| **U2** | `uno_i2c` | 1 |
| **S1** | `nucleo_uart` (115200) | 2 |
| **S1b** | `nucleo_uart_9600` (matched to U1) | 2 (EV-06 only) |
| **S2** | `nucleo_spi` | 2 |
| **S3** | `nucleo_i2c` | 2 |
| N1, N2 | `nano_uart`, `nano_i2c` | optional, after Stage 3 |

## 12.1 Interface validation (EV-00), run first in each stage

| Field | EV-00U (UART) | EV-00S (SPI) | EV-00I (I²C) |
|---|---|---|---|
| Cells | U1 (Stage 1); S1 and S1b (Stage 2) | S2 (Stage 2) | U2 (Stage 1); S3 (Stage 2) |
| Hardware | 8.5.B (Uno) or 8.5.A (Nucleo); analyzer CH0–CH2, CH7 | 8.5.A; analyzer CH2–CH6 | 8.5.C (Uno) or 8.5.A (Nucleo); analyzer CH2, CH3 (SDA), CH4 (SCL) |
| Procedure | HW-01, HW-02 (Uno), HW-04, HW-06, HW-07; then 3 × 60 s F0 runs | HW-01, HW-10, HW-06; then 3 × 60 s F0 runs | HW-01, HW-02 (Uno), HW-11, HW-06; then 3 × 60 s F0 runs |
| Input | VALID-only, then all classes | same | same |
| Fault injection | none (F0) | none | none |
| Expected | Reply for every complete frame; EMPTY ACKed; classes per 9.6.1 | Same via the R transaction; absent slave reads 0xFF | Same via read-back; address ACK at 0x10 |
| Data | `run.jsonl`, analyzer capture of each HW test, photos | idem | idem |
| Metrics | Reply rate per class; decoded vs logged mismatches; measured baud/SCK/SCL/heartbeat period | idem | idem |
| Pass/fail | All listed HW tests pass; every non-conforming F0 event has a documented cause; decoded bytes = logged bytes (PL-04); measured rate within the design tolerance (UART ±2 %, SPI/I²C measured value reported, deviation > 5 % explained) | same | same |

A cell may proceed to EV-01 only when its EV-00 passes.

## 12.2 EV-01 seeded-fault sensitivity (per stage, own cells)

| Field | Specification |
|---|---|
| Objective | Measure (a) **trigger rate** (does the fuzzer reach the fault?), (b) **detection rate** (given a trigger, does the oracle raise an event?), (c) time-to-trigger and time-to-detection, (d) replay and minimisation behaviour |
| Cells | Stage 1: U1, U2. Stage 2: S1, S2, S3 |
| Hardware / connections | As in 8.5 for the cell; unchanged between runs of a cell; **human intervention only to change cell** (`run_matrix.py` prints the wiring change and waits). Analyzer capture on seed k = 0 of every cell × fault |
| Procedure | For each cell, fault n ∈ {1…5}, seed k ∈ 0…29: flash fault build (once per fault), `DUT_RST`, `WIRING_CHECK`, `RUN` Standard 60 s, policy continue, DIAG every 50 frames and after each recovery; for each recorded event: cold replay R = 5, warm replay R = 5, ddmin if cold is DETERMINISTIC |
| Input conditions | Phases of 9.6.1, static schedule (B2), profile pacing |
| Fault injection | The DUT build triggers the fault itself per 9.4.2; ground truth from DIAG `fcount`/`fseq`; no manual injection during the experiment. (Manual trigger tests belong to HW-12.) |
| Expected output | JSONL with `diag`, `liveness_loss` / reset events, `replay`, `minimise` |
| Metrics | Per cell × fault: runs with ≥ 1 trigger / 30; detected ÷ triggered (from `fcount` deltas); median time-to-first-trigger and -detection (Kaplan–Meier, runs without trigger censored at 60 s); replay classes (k/R, cold and warm); minimisation ratio; recovery time |
| Statistics | Clopper–Pearson 95 % intervals; bootstrap CIs for medians; n reported for every cell |
| Pass/fail | **Completeness and correctness, not performance:** all planned runs executed (or n stated and approved), all valid, confusion table (trigger vs event) produced, analysis reproducible from raw logs, captures agree with logs |
| Budget | Stage 1: 2 cells × 5 faults × 30 seeds × ≈ 72 s ≈ 6 h. Stage 2: 3 cells × 5 × 30 × ≈ 72 s ≈ 9 h. Unattended apart from cell changes |

## 12.3 EV-02 baselines (full in Stage 1 on U1; reduced replication in Stage 2 on S1)

| Field | Specification |
|---|---|
| Objective | Compare B0 valid-only, B1 random bytes, B2 static class-aware, B3 adaptive (optional B4: host-PC fuzzer through a 3.3 V/5 V-appropriate USB-UART adapter, same grammar) |
| Procedure | Faults F1 and F4, seeds 0…29 identical across baselines, 60 s per run; `MODE valid_only|random_bytes|fuzz`, `ADAPTIVE 0/1`. B1: uniform random bytes, length uniform 1–64, same interval. Stage 2 replication: B0 and B2 only, F1 and F4 |
| Metrics / statistics | Trigger rate, detection rate, time-to-trigger; exact McNemar for paired trigger; KM + log-rank for time; effect sizes with intervals |
| Pass/fail | Completeness as EV-01. **No outcome is required**; "no benefit from adaptation" is a valid result and keeps the adaptive layer off by default |
| Budget | Stage 1: 1 cell × 2 faults × 4 baselines × 30 seeds ≈ 4.8 h + overhead |

## 12.4 EV-03 reference campaigns on clean DUTs

F0 on the stage's cells × 30 seeds × Standard 60 s, plus 3 × Deep 300 s per cell. Metrics: per-class conformance, unexpected-reply and silent-gap rates, liveness events (false events), pacing ceiling attained (frames sent ÷ ceiling), reply latency distribution (analyzer, one run per cell). Pass/fail: completeness; every non-conforming event classified (wiring / DUT / oracle / unknown) with unknowns listed.

## 12.5 EV-04 determinism and replay exactness

U1 in Stage 1 (repeated on S1 in Stage 2): F0, Quick: 10 runs with the same seed ⇒ SHA-256 of the sequence of `tx` bytes identical 10/10; three runs captured on the analyzer and decoded with `la_decode.py`: decoded frames equal logged `tx` bytes for 100 % of frames; HW-07 for all 10 classes; a different seed produces a different stream. Any mismatch is a defect to be fixed before EV-01 data are accepted.

## 12.6 EV-05 oracle quality

| Part | Procedure | Metric | Pass/fail |
|---|---|---|---|
| (a) False-event rate | From EV-03 | events per 1,000 frames with 95 % interval | reported; baseline for AT-03 |
| (b) Detection latency | U1 (Stage 1) and S1 (Stage 2), F1; analyzer plan "EV-05"; marker = GPIO4 (FAIL LED) | time from last heartbeat edge before the hang to marker rising, 30 events | design target: latency − `T_hb` ≤ 10 ms; otherwise root-cause |
| (c) Reset coverage | F5, 30 seeds each with `DIAGPOLL 0` and `DIAGPOLL 1` | fraction of triggered resets detected | reported with intervals |
| (d) Transient stall | F2 | detected fraction vs `T_hb` (2 s stall exceeds it by design) | reported |

## 12.7 EV-06 cross-board comparison (Stage 2)

| Field | Specification |
|---|---|
| Objective | Compare the validated Uno results with the Nucleo on **matched** settings to separate board/transport effects from the protocol logic (the fault logic is the same host-tested `af_dut_protocol.h`) |
| Matched pairs | UART: **U1 vs S1b** (both 9600 baud, 100 ms interval). I²C: **U2 vs S3** (identical profile). Additional context: S1 (115200) vs S1b shows the throughput effect |
| Procedure | UART: F1, F3, F4 on S1b, 30 seeds, Standard 60 s (new runs; U1 runs reused). I²C: reuse EV-01 data (same seeds) |
| Metrics | Per-class reply rate and conformance; reply latency (analyzer); trigger rate; detection rate; time-to-trigger; replay class distribution; recovery time; DIAG retention behaviour; false-event rate (F0) |
| Statistics | Paired by seed: exact McNemar for binary outcomes; paired bootstrap interval of median differences for times; intervals on differences of proportions; no multiple-testing claim without correction (report Holm-adjusted p-values if p-values are shown) |
| Pass/fail | Completeness; every difference whose interval excludes zero is explained (board timing, transport, wiring, firmware) or listed as *unexplained*; no claim that one board is "more robust" (the faults are synthetic and identical) |
| Budget | 1 cell × 3 faults × 30 seeds × ≈ 72 s ≈ 1.8 h |

## 12.8 EV-R regression (Stage 3)

A new session after a full power-cycle and re-wiring: 5 seeds (k = 0…4) × every fault × every validated cell (U1, U2, S1, S2, S3) = 125 runs, executed unattended by `run_matrix.py` with the final integrated firmware. Pass/fail: frame streams identical to the earlier runs of the same seeds (hash equality) and every difference in outcomes explained; if the controller code changed since a stage tag, the earlier results are re-validated or superseded (Section 15.8).

## 12.9 What may enter a research paper

| Output | Allowed when |
|---|---|
| Frame format, classes, expected-reply table, pacing arithmetic | always (derived) |
| EV-00 findings, HW-02 static voltages, HW-04 reply rates | with raw logs and photos |
| EV-01…EV-06, EV-R statistics | with n, seeds, intervals, synthetic-fault disclosure, stage and cell identified |
| SPI results | only after Stage 2 EV-00S passes |
| Uno vs Nucleo comparisons | only from EV-06 matched settings |
| Anything from `legacy/reports`, `simulate.py`, SIM tests | **never** as results |

# 13. Data collection, storage and repository

## 13.1 Data policy

- **One run = one folder** `data/raw/<YYYYMMDD-HHMMSS>_<cell>_<fault>_<profile>_<seed>/` containing `run.jsonl` (verbatim controller stream plus host receive time), `console.txt`, optional `capture_*.csv`/`decoded_*.csv`/native session, `notes.md` (wiring photo name, channel plan, ambient, supply, operator), `sha256.txt`.
- **`data/MANIFEST.csv`** (one row per run): run id, UTC time, operator, git hash, flags, controller/DUT firmware versions, board, interface, rate, profile, seed, policy, mode, adaptive, fault build, experiment id, validity, validity reason, hashes.
- **Raw data are never edited.** `tools/analyze.py` writes only to `data/processed/` and prints the commit it ran at.
- **Invalid runs** stay in `raw/` flagged `invalid` with a reason; they are re-run, never deleted.
- **Clock:** controller `esp_timer_get_time()`; host adds wall-clock receive time. Hand-typed dates are not data.
- **Backup:** archive `data/` (Git LFS or a release asset) and record the archive hash in the README.
- **Simulation separation:** `IT-02` and any `SIM` output are stored under `results/simulation/` and are never listed in `MANIFEST.csv`.

## 13.2 Repository structure

```
autofuzzer/
├── README.md  CHANGELOG.md  PROJECT_STATUS.md  LICENSE  CITATION.cff
├── docs/  MASTER_SPECIFICATION.{md,docx,pdf}  protocol_spec.md  decision_log.md  debug_log.md
│          analysis_plan.md  build_info.md  known_issues.md  verification_register.md
│          stages/ {stage0..3_report.md, stageN_repeatability.md}
│          hardware/ {bom.csv, pin_map.md, wiring_tables.md, schematic.*, buzzer_identification.md, datasheet_values.md, photos/}
│          paper/ {outline.md, figures/, tables/}
├── firmware/
│   ├── esp32/ {platformio.ini, src/ (Section 9.3), test/native/}
│   ├── dut/ {common/af_dut_protocol.h, avr/ (Uno, Nano), stm32/, esp32/}
│   └── tools/level_test/{uno,nano,nucleo,esp32}/
├── tools/ {logger.py, run_matrix.py, analyze.py, make_figures.py, la_decode.py, build_dut.py, inject_version.py, plans/, requirements.txt}
├── tests/ {model/, vectors/, host/}
├── schemas/ {run.schema.json, failure.schema.json}
├── data/ {raw/, processed/, MANIFEST.csv}
├── results/ {tables/, figures/, test_evidence/, simulation/}
├── legacy/ {reports/ (synthetic, UNVERIFIED), research_validation/, old_pdfs/}   # README: "not evidence"
└── .github/workflows/ci.yml        # pytest, native tests, ESP32 + DUT builds
```

Remove `ssi_diagnostics/` and the stray `testing commands.txt\` from the repository.

## 13.3 README requirements

In order: purpose and **"What this is not"** (no security certification, no coverage, no silent-corruption detection); status table per interface (implemented / hardware-validated yes-no with evidence links); hardware overview, BOM, **voltage warnings** (5 V Nano, strapping pins, power section); wiring tables from Section 8; quick start (clone → venv → build → flash → wire → `WIRING_CHECK` → run → log); measurement vs test builds; CLI; log schema and data layout; how to reproduce each table/figure; test instructions; limitations; provenance statement (legacy reports are not results); license/citation.

# 14. Unresolved Verification Register

Every item has the six mandatory fields plus a **Needed by** stage. Agent 2 records the outcome of each in `docs/verification_register.md` (date, evidence file, decision taken).

**U-01 — Logic analyzer model and capabilities**

| Field | Content |
|---|---|
| Needed by | Stage 0 (before the first capture in Stage 1) |
| Why unverified | Model, channel count, maximum sustained sample rate and input voltage range were not given |
| Information / equipment | Analyzer + its software; the DevKit and Nucleo |
| Steps | (1) Ask the builder for model/brand; read its manual for channels, max sample rate (per number of channels), input voltage range, threshold options. (2) Run HW-14: flash a 1 MHz square wave on the Nucleo (e.g. PA9 via a timer output or a tight GPIO loop), capture at the intended rate, measure the frequency. (3) Capture a 115200-baud UART frame from the controller (`AT-01` jumper off, TX only) and decode it |
| Expected evidence | Manual excerpt, capture file, measured 1 MHz within 5 %, decoded UART bytes |
| Decision depending on it | Maximum permitted SPI clock (Section 10.3), channel plan, whether 5 V lines may be tapped, whether EV-05(b) fits the channel plan |
| After evidence | Write `f_s` and channel count into `docs/hardware/datasheet_values.md`; if < 4 channels, split captures across runs per the channel plan; if the device cannot sustain 4 MS/s on 4 channels, lower the UART capture rate and state it |

**U-02 — Multimeter availability**

| Field | Content |
|---|---|
| Needed by | Stage 0 (gate for Stage 1 hardware) |
| Why unverified | Not confirmed |
| Information / equipment | Digital multimeter (DC volts, resistance, continuity) |
| Steps | Ask the builder; if absent, stop and request one (≈ basic model suffices). Calibrate sanity: measure the controller `3V3` pin and USB 5 V |
| Expected evidence | Photo of the meter reading `3V3` ≈ 3.3 V |
| Decision depending on it | HW-02, HW-03, U-12, U-15, boost setting. Without a multimeter the Uno level interface and the battery option **must not be built** |
| After evidence | If unavailable: Stage 1 cannot start (5 V interface). Ask the builder to obtain a multimeter, or to approve **in writing** a changed stage order (Nucleo first), recorded as a deviation in `decision_log.md` |

**U-03 — Buzzer type**

| Field | Content |
|---|---|
| Needed by | Stage 1 (optional; affects only the buzzer item of HW-08) |
| Why unverified | Component not identified; repo BOM (active) conflicts with firmware (PWM tone) |
| Information / equipment | The buzzer, multimeter, 100 Ω resistor, 3V3/5 V |
| Steps | Section 8.7 steps 1–4 |
| Expected evidence | `docs/hardware/buzzer_identification.md` with photos, resistance, tone-test result |
| Decision depending on it | Circuit and `AF_BUZZER` flag |
| After evidence | Build the matching row of the Section 8.7 table; set the flag; run HW-08 |

**U-04 — Is there a second ESP32 (besides the controller)?**

| Field | Content |
|---|---|
| Needed by | Outside the stages (optional extra DUT) |
| Why unverified | "ESP32" was listed without saying whether it is the controller or a second board |
| Information | Builder's answer; physical count |
| Steps | Ask: "Do you have a *second* ESP32 DevKit (not the controller)?" |
| Expected evidence | Yes/no recorded |
| Decision depending on it | Whether `dut/esp32` and cell `esp32_uart` are built |
| After evidence | No ⇒ cell omitted; acceptance unaffected (Uno + Nucleo suffice) |

**U-05 — Controller module is WROOM-32 (GPIO16/17 usable)**

| Field | Content |
|---|---|
| Needed by | Stage 0 |
| Why unverified | Module variant not stated; WROVER uses GPIO16/17 for PSRAM |
| Equipment | Controller, USB |
| Steps | `pio pkg install -g -t platformio/tool-esptoolpy` (or `pip install esptool`); `esptool.py --port <p> chip_id` and `flash_id`; read the module marking |
| Expected evidence | Output showing `ESP32-D0WD…` without "Embedded PSRAM"; photo of the shield marking "WROOM" |
| Decision | Use of GPIO16/17 for `Serial2` |
| After | If PSRAM is present: stop and report to the builder; remap `Serial2` to other free GPIOs, update `pins.h`, the pin tables and this register, and repeat U-05 |

**U-06 — STM32 Nucleo health (ST-LINK identification fault)**

| Field | Content |
|---|---|
| Needed by | Stage 2 (gate for starting Stage 2) |
| Why unverified | Repo notes the ST-LINK "cannot identify the MCU"; no evidence of resolution |
| Equipment | Nucleo, a known-good USB cable, PC |
| Steps | (1) Plug in; the board should appear as a USB mass-storage device and COM port. (2) `pio run -d firmware/dut/stm32 -e nucleo_uart -t upload` with `upload_protocol = stlink`; if it fails, install/update ST-LINK drivers, try another cable/port. (3) Check jumpers: both CN2 jumpers fitted (ST-LINK connected to MCU); JP5 on U5V per UM1724 **[U-07]**. (4) Flash a toggle sketch on PB5 and capture it on the analyzer |
| Expected evidence | Successful upload log; analyzer capture of the toggling pin |
| Decision | Whether Stage 2 can start (the Nucleo is the Stage 2 DUT) |
| After | Pass: proceed with Stage 2. Fail: Stage 2 stops; the builder decides per Section 8.1 (repair/replace the board; or approve a Uno-based SPI-slave design addendum; or close at Stage 1 + Stage 3 with SPI *not validated*). Agent 2 does not choose silently |

**U-07 — Nucleo header pin positions (PA9/D8, PA10/D2, PB5/D4, NRST, SPI, I²C)**

| Field | Content |
|---|---|
| Needed by | Stage 2 |
| Why unverified | Labels come from memory of UM1724 and the repo's unverified Morpho numbers |
| Information | ST UM1724 (Nucleo-64 user manual) pin tables, or the silkscreen on the board |
| Steps | (1) Read the silkscreen labels D2, D4, D8 on the Arduino connector and the "RESET" pin on the power header. (2) For each signal, flash a one-pin toggle sketch (`firmware/tools/level_test/nucleo`) setting only that MCU pin (PA9, PA10, PB5, PA7, PA6, PB3, PA4, PB7, PB6) and observe with the analyzer on the intended header pin. (3) Check NRST by pulling the header pin low with a jumper to GND and confirming the board resets |
| Expected evidence | Table in `docs/hardware/pin_map.md`: signal, MCU pin, header label, capture file |
| Decision | Final Section 8.5.A wiring |
| After | Update 8.5.A with verified header names; never connect a signal whose test failed |

**U-08 — STM32F446 SPI1 on PB3 (AF5) with software NSS; SPI1 slave behaviour**

| Field | Content |
|---|---|
| Needed by | Stage 2 (SPI) |
| Why unverified | Alternate-function table not checked online |
| Equipment | STM32F446RE datasheet, Nucleo, analyzer |
| Steps | Locate PB3, PA4, PA6, PA7 in the datasheet's AF table (expect SPI1 AF5); build the SPI slave; drive it with the controller at 1 MHz; capture CS/SCK/MOSI/MISO |
| Expected evidence | Datasheet page/table reference; capture showing SCK and MISO toggling on the intended pins |
| Decision | SPI pin set (8.5.A A5–A8) |
| After | If a pin lacks SPI1 AF: choose PA5 (SCK) after removing LD2 influence (accept LED flicker) and document |

**U-09 — Do the 45 legacy tests pass?**

| Field | Content |
|---|---|
| Needed by | Stage 0 |
| Why unverified | Not executed (no pytest in the analysis sandbox) |
| Steps | `pytest tests -v` in a clean venv; save output |
| Evidence | `results/test_evidence/UT-14/pytest.txt` |
| Decision | Whether the legacy model can seed `tests/model` |
| After | Failures are triaged: fix the model or the test, never silently drop tests |

**U-10 — Behaviour of the installed Arduino-ESP32 core (Wire return codes, SPISettings clock, LEDC API)**

| Field | Content |
|---|---|
| Needed by | Stage 0 (Wire codes); Stage 2 (SPI clock measurement) |
| Why unverified | The resolved core version is unknown |
| Steps | After the first clean build run `pio pkg list`; read `Wire.endTransmission` documentation of that core version; for SPI, run HW-10 and measure the actual clock for each `SPISettings` value |
| Evidence | `docs/build_info.md`; captures |
| Decision | Logged I²C error codes; allowed SPI rates |
| After | Pin the versions; adjust LEDC calls (core 2.x `ledcSetup/ledcAttachPin` vs 3.x `ledcAttach`) behind a wrapper in `indicators.cpp` |

**U-11 — STM32duino Wire pin selection and slave buffer**

| Field | Content |
|---|---|
| Needed by | Stage 2 |
| Why unverified | Default Wire pins for `nucleo_f446re` are PB9/PB8, not PB7/PB6 |
| Steps | In the Nucleo I²C DUT call `Wire.setSDA(PB7); Wire.setSCL(PB6);` before `Wire.begin(0x10)`; confirm with the analyzer that ACKs appear on the header pins; send a 30-byte frame and confirm all bytes arrive |
| Evidence | Capture of address ACK and 30 data bytes |
| Decision | D-18 (profile of 16/24 bytes) |
| After | If the buffer is smaller than 30 B: reduce I²C `maxPayload/overlength` further in `profiles.cpp` and the Python model |

**U-12 — OLED address, pull-ups and bus capacitance**

| Field | Content |
|---|---|
| Needed by | Stage 1 |
| Why unverified | Module variants differ |
| Equipment | Multimeter, I²C scanner sketch |
| Steps | (1) With **all power off**, measure resistance from SDA to 3V3 and from SCL to 3V3 on the assembled bus (OLED connected, DUT disconnected). (2) Run an I²C scanner: record the OLED address (0x3C or 0x3D). (3) Compute total pull-up `Rp`. Rule: target 2–5 kΩ total; if > 10 kΩ add 4.7 kΩ to 3V3 on each line; if < 1.5 kΩ remove/lift the module's pull-ups. (4) With the analyzer on SDA/SCL at 100 kHz, check that rise edges look square (no slow ramps) |
| Evidence | Table of measured values, scanner output |
| Decision | Pull-up resistors, OLED address constant |
| After | Update `pins.h`/`oled_ui` address and `docs/hardware/wiring_tables.md` |

**U-13 — Arduino Nano (optional supplementary DUT): bootloader, USB chip, 5 V rail**

| Field | Content |
|---|---|
| Needed by | Optional (Nano supplementary DUT only) |
| Steps | Try `board = nanoatmega328new` (115200) then `nanoatmega328` (57600) to find the one that uploads; record the USB-serial chip (CH340/FT232); measure the Nano 5V pin with the multimeter (USB-powered) |
| Evidence | Upload log, photo, voltage reading |
| Decision | `platformio.ini` env, level checks in HW-02 |
| After | Fix the DUT environment; if 5V < 4.5 V, investigate the cable/port |

**U-14 — `.noinit` retention across `DUT_RST` (per board)**

| Field | Content |
|---|---|
| Needed by | Stage 1 (Uno); repeated in Stage 2 (Nucleo) |
| Why unverified | Behaviour depends on MCU, bootloader and reset type |
| Steps | HW-13: flash F0, read DIAG (`boot=n`), pulse `DUT_RST`, read DIAG again; repeat 20 times; also test after a power cycle |
| Evidence | Log with boot counter incrementing by exactly 1 per reset and `fcount` retained; reset to 1 after power loss |
| Decision | D-19 ground-truth channel on that board |
| After | If not retained (Uno or Nano with bootloader clobbering, ESP32 EN reset): use EEPROM for the AVR board (write only on the *first* fault trigger and on boot, wear counted: a 100,000-cycle EEPROM budget allows ≈ 10,000 runs of ≤ 10 writes) and report the limitation; otherwise run those cells with `boot` counting only |

**U-15 — TP4056 module has protection ICs (battery option)**

| Field | Content |
|---|---|
| Needed by | Stage 3 (optional battery build) |
| Steps | Inspect the board: a protected module has two additional small ICs (DW01 and an 8205 dual MOSFET) near the B−/OUT− pads; confirm output terminals (OUT+/OUT−) are separate from BAT+/BAT− |
| Evidence | Photo, with the ICs labelled |
| Decision | Whether the battery option may be built |
| After | Unprotected: do **not** use with a bare cell; use a USB power bank or protected cell + separate protection board, or skip the option |

**U-16 — Clean build and resolved dependency versions**

| Field | Content |
|---|---|
| Needed by | Stage 0 |
| Steps | Fresh clone; `pio run -e measurement` and each DUT env; `pio pkg list > docs/build_info.md`; pin versions in the ini files; rebuild |
| Evidence | Build logs, pinned files |
| Decision | Toolchain freeze |
| After | Fix compile errors (known risk: LEDC API, `Preferences`) before any other work |

**U-17 — BSS138 level-shifter module pinout and pull-ups**

| Field | Content |
|---|---|
| Needed by | Stage 1 |
| Steps | Read silkscreen (LV, HV, GND, LV1..4, HV1..4); with power off, measure resistance from each LV channel to LV and each HV channel to HV (expect pull-ups, commonly 10 kΩ) |
| Evidence | Table of measured values |
| Decision | Whether extra pull-ups are required; I²C total Rp (U-12) |
| After | If a channel has no pull-up add 10 kΩ on that side |

**U-18 — Datasheet limits used for pass/fail**

| Field | Content |
|---|---|
| Needed by | Stage 0 (before the first power-up in Stage 1) |
| Why unverified | Not looked up in this analysis (no online verification) |
| Information | ESP32 datasheet (DC characteristics: absolute maximum input voltage, VIH/VIL, GPIO source/sink current), ATmega328P datasheet (VIH at VCC = 5 V), AMS1117-3.3 datasheet (dropout), ST/Nucleo data as needed |
| Steps | Obtain the PDFs (builder or online); copy exact values with page numbers into `docs/hardware/datasheet_values.md`; update thresholds in HW-02 and Section 8.6 if they differ from the working values used here (3.6 V maximum, 0.75 × VDD VIH, 0.6 × VCC Nano VIH, ≈ 1.1 V dropout, ≈ 10 mA per LED pin) |
| Evidence | The values file with page references |
| Decision | HW-02 pass limits; LED resistor values |
| After | If any value is stricter than assumed, redesign that circuit before powering |

**U-19 — Reference authenticity**

| Field | Content |
|---|---|
| Needed by | Stage 3 (write-up; may start earlier) |
| Steps | For each of the 31 references: resolve the DOI via `doi.org`/Crossref or the publisher; confirm authors, venue, year; search arXiv for `2102.12345` and compare with the claimed title; confirm the 2026 conference citations; remove any that cannot be verified |
| Evidence | `docs/paper/reference_audit.csv` (ref, source URL, verified yes/no) |
| Decision | Which references remain |
| After | Rewrite the related-work section using only verified items |

**U-20 — Arduino Uno: exact model and availability (Stage 1 DUT)**

| Field | Content |
|---|---|
| Needed by | Stage 0 (answer) and Stage 1 start (verification) |
| Why unverified | The builder first named an Arduino Nano; the Uno is the intended first DUT but its physical availability and exact model were not confirmed. Uno R3 (ATmega328P) and Uno R4 (Renesas RA4M1) are different MCUs |
| Information / equipment | The board, USB cable, PC, multimeter |
| Steps | (1) Ask: "Do you physically have an Arduino **Uno R3**?" (2) Read the board silkscreen: "UNO", "R3"/"R4", and the MCU marking (ATmega328P). Photograph both sides. (3) Identify the USB-serial chip (ATmega16U2 near the USB-B connector, or CH340 on clones). (4) Plug in alone; `pio device list` shows the port; upload `Blink` with `board = uno`. (5) With the multimeter on the board's 5V pin (USB powered) record the voltage. (6) Identify the physical positions of D2, D3, D4, A4, A5, RESET (power header), 5V, GND from the silkscreen and record them in `docs/hardware/pin_map.md`. (7) Run the one-pin toggle test (`firmware/tools/level_test/uno`) on D2 and D4 and observe on the analyzer |
| Expected evidence | Photos, upload log, voltage reading, pin table, analyzer capture of D4 toggling |
| Decision depending on it | Whether Stage 1 can start with the Uno; profile ids, environments and manifest `board=uno`; reset circuit (HW-06) |
| After evidence | R3 present and uploads: proceed. R4 (or any non-ATmega328P board): stop and ask (not supported). No Uno: ask the builder; the Nano may take the Stage 1 slot only with written approval, after U-13, relabelled everywhere as `nano` (Section 8.1.1) |

# 15. Staged execution plan and Agent 2 workflow

![Sequential implementation stages and gates](fig/fig6_stages.png)

## 15.1 Principles

1. **Sequential.** Stage N+1 starts only after Stage N's gate is passed and the builder has signed off. Text equivalent of Figure 6: Stage 0 (preparation) → G0 → Stage 1 (Uno) → G1 → Stage 2 (Nucleo) → G2 → Stage 3 (ESP32 controller integration) → G3 (project).
2. **One DUT connected at a time** (8.1).
3. **A stage is not complete because firmware compiles.** The gate requires all ten completion requirements SC-1…SC-10 (15.3), each with files as evidence.
4. **Evidence is frozen at each gate:** git tag `stage<N>-complete`, the data folders and manifest rows of that stage are never edited afterwards.
5. **Autonomy.** Agent 2 performs every software task itself and asks the human only at the HI points (15.11) or when a missing fact blocks progress.
6. **No fabrication.** Never invent, back-fill or relabel data; simulation (IT-02, IT-04) is stored under `results/simulation/` and never counts toward a gate.

## 15.2 Stage overview

| Stage | DUT / cells | Interfaces | Controller features delivered | New hardware | Experiments | Gate |
|---|---|---|---|---|---|---|
| **0 Preparation** | none | — | Core (`prng`, `frame`, `mutation`, `campaign`, `oracle`) with native tests; config; logger; CLI skeleton; host tools skeleton; Python model | Controller-only build (8.8 steps 1–3) | UT-01…UT-18, IT-01, IT-05, IT-06, AT-01, HW-08 | G0: SC-1, SC-2 (controller), SC-6, SC-7 for the items in scope; U-01, 02, 05, 09, 16, 18 closed |
| **1 Arduino Uno** | U1 `uno_uart`, U2 `uno_i2c` | UART, I²C | `uart_transport`, `i2c_transport`, `heartbeat_isr`, `diag_poller`, `dut_reset`, `failure/*` (replay, ddmin), minimal UI (menu, run, result), logger + analysis pipeline | Uno 5 V interface, wiring 8.5.B/C | EV-00U/I, EV-01…EV-05, PL-01…PL-05, HW-01…HW-07, HW-11…HW-14, E2E-01/02/04/05 | **G1** |
| **2 STM32 Nucleo** | S1 `nucleo_uart`, S1b, S2 `nucleo_spi`, S3 `nucleo_i2c` | UART, SPI, I²C | `spi_transport`; Nucleo profiles; cross-board comparison tooling | Nucleo wiring 8.5.A | EV-00U/S/I, EV-01, EV-03, EV-04, EV-05 (reduced), EV-02 (reduced), **EV-06**, HW-10, E2E-03 | **G2** |
| **3 Integration** | all validated cells | all validated | NVS persistence, full OLED flows (failure menu, replay, minimise), unified board selection, automation plans, optional battery build | optional power build | INT-01…INT-08, EV-R, E2E-06 | **G3** (project) |

Controller modules that are not yet needed (for example `spi_transport` in Stage 1) may be present as stubs that return `NOT_IMPLEMENTED` and are excluded from the stage's claims.

## 15.3 Universal stage-completion requirements (apply to G1, G2, G3; G0 uses the subset marked in 15.2)

| ID | Requirement | Minimum evidence | Does **not** count |
|---|---|---|---|
| **SC-1 Successful build** | Clean-clone build of every environment used in the stage (controller measurement + test + native, DUT builds for the stage's boards and faults) with pinned versions; CI green; unit/host tests of the stage pass | CI log, `docs/build_info.md` | A local incremental build; warnings ignored |
| **SC-2 Actual hardware execution** | Measurement-build runs on the physical DUT; every planned EV-00 test and HW test of the stage passed | Manifest rows, photos, HW test records in `results/test_evidence/` | Simulation, mock DUT, loopback self-test |
| **SC-3 Protocol signal verification** | Analyzer captures of each interface of the stage: decoded bytes equal logged bytes for 100 % of frames in ≥ 3 captured runs per cell (PL-04); measured baud / SPI clock / I²C rate / heartbeat period reported and within the design tolerance (UART ±2 %; SPI and I²C measured value reported, deviation > 5 % explained); `DUT_RST` pulse and reset-to-heartbeat time captured | Native session files, decoded CSV, diff reports | Decoder screenshots without a byte comparison |
| **SC-4 Fault injection validation** | HW-12 passes for every fault build of the stage (manual trigger frame ⇒ `fcount` +1 exactly once and `fseq` = the frame's SEQ, 100 %); `.noinit` retention (HW-13) characterised | HW-12/13 logs | Trusting the fault code by reading it |
| **SC-5 Correct result detection** | (a) F0: false-event rate with interval, every event root-caused. (b) F1–F5: a confusion table of DIAG ground truth vs oracle events from `analyze.py`; every trigger without an oracle event is listed as a *miss* with a root-cause category. (c) Pipeline tests PL-01…PL-05 pass | `data/processed/confusion_*.csv`, PL reports | A detection rate without ground truth; manual spot checks only |
| **SC-6 Data logging** | All stage runs in `MANIFEST.csv`; logger gapless; hashes recorded; raw data immutable; invalid runs flagged with reasons and re-run | Manifest, PL-05 report | Console copy-paste |
| **SC-7 Debugging of failures** | Every failure, anomaly and invalid run has a `debug_log.md` entry (symptom, hypothesis, test, root cause, fix, verification run); no unexplained defect that could affect results remains open (remaining ones listed with impact) | `docs/debug_log.md` | "Retried and it worked" |
| **SC-8 Repeated experiments** | n = 30 seeds per cell for EV-01 and EV-03 (or the actual n with builder-approved reason); plus an **independent repeat session** after a full power-cycle and re-wiring of the interface (5-seed regression pack of the stage); consistency report: frame streams identical (hash), outcome differences explained | Two sessions in `data/raw`, `docs/stages/stageN_repeatability.md` | A single run per condition |
| **SC-9 Performance evaluation** | Metrics of 13.1 computed for the stage's cells: throughput achieved vs the derived ceiling (shortfalls root-caused), reply latency, detection latency, recovery time, replay and minimisation behaviour, controller resource use (min free heap, max loop time); all with intervals and n; limitations stated. **No pass threshold on the numbers**; the requirement is that they are measured, reproducible and explained | `data/processed`, stage report tables | Quoting expected values |
| **SC-10 Documented evidence** | `docs/stages/stage<N>_report.md` (template 15.4) with an evidence index linking each claim to files; verification-register entries closed or carried forward with justification; git tag; builder sign-off recorded | The report + tag + sign-off message | Verbal assurance |

### 15.4 Stage report template (`docs/stages/stageN_report.md`)

Sections: (1) scope and DUT identity (model, serial/photo, U-20/U-06 results); (2) hardware as built (photo, wiring table with measured values); (3) software versions (git hash, flags, library pins); (4) SC-1…SC-10 table with evidence paths and pass/fail; (5) results summary tables; (6) defects found and fixed; (7) open issues and their impact; (8) register items closed/changed; (9) deviations from the specification with decision-log references; (10) go/no-go recommendation; (11) builder sign-off line.

### 15.5 Gate procedure

Agent 2 completes the stage report, checks each SC against the evidence itself, sends the builder a summary (pass/fail per SC, open issues) and waits for explicit approval (**HI-gate**). If any SC fails, the stage stays open: Agent 2 follows 15.8 (failure handling), repeats the affected tests, regenerates the report. It never "moves on and returns later".

## 15.6 Stage 0 — Preparation (no DUT)

| Step | Action | Output / test |
|---|---|---|
| 0.1 | Read this document fully; write questions to `docs/agent_notes.md` | notes |
| 0.2 | Prepare the repository: layout 13.2, move legacy material under `legacy/` with a README ("synthetic/unverified, not evidence"), delete `ssi_diagnostics/` and the stray file, CI skeleton | commit |
| 0.3 | Close early register items needing only software or documents: U-09, U-16, U-18, U-19 (start) | register |
| 0.4 | **HI-1:** ask the builder for U-01 (analyzer model/manual), U-02 (multimeter), U-03 (buzzer, optional), U-05 results, U-20 (Uno model and availability), datasheets if no internet | answers |
| 0.5 | Environment setup (venv, PlatformIO); clean build of the *legacy* firmware to expose toolchain problems | `docs/build_info.md` |
| 0.6 | Python reference model + golden vectors; run the legacy 45 tests | UT-01…UT-15, UT-14 |
| 0.7 | Implement controller core and Stage 0 modules (9.3) with native tests; host-test the DUT parser `af_dut_protocol.h` (UT-18) | IT-01 on mock transport |
| 0.8 | Controller-only hardware (8.8 steps 1–3); HW-08, AT-01 | evidence |
| 0.9 | Gate G0 (subset of SC-1, SC-2, SC-6, SC-7) and sign-off | `stage0_report.md` |

## 15.7 Stage 1 — Arduino Uno (UART + I²C)

| Step | Action | Tests / evidence | Human |
|---|---|---|---|
| 1.1 | **Confirm the Uno** (U-20): exact model (R3, not R4), availability, USB-serial chip, bootloader; if absent, ask (8.1.1 substitution rule) | U-20 entry, photo | HI-1 |
| 1.2 | Resolve U-13 only if the Nano substitution was approved; resolve U-12, U-17 (resistance measurements) | register | HI-2 (measurements) |
| 1.3 | Implement the AVR DUT firmware (`dut/avr`, `AF_BOARD=UNO`): UART and I²C builds, faults F0–F5, DIAG, `.noinit` | UT-18, build | — |
| 1.4 | Build and flash the Uno alone; verify heartbeat on the analyzer | HW-01 | HI-3 (connect USB, analyzer) |
| 1.5 | Build the 5 V interface board; static levels with the Uno alone (10.5) | HW-02 | HI-3 |
| 1.6 | Wire UART (8.5.B); photo review before power-up | HW-04, HW-06, HW-13, HW-12 (UART faults), EV-00U | HI-3 |
| 1.7 | Controller transports, heartbeat ISR, DIAG, reset, replay, ddmin, logger, analysis pipeline, minimal UI | IT-03, PL-01…PL-05 | — |
| 1.8 | Signal verification with the analyzer (10.2): decode, compare to logs | HW-07, PL-04, EV-04 | HI-3 |
| 1.9 | Switch to I²C wiring (8.5.C; Uno UART disabled build); disable AVR pull-ups; verify | HW-11, EV-00I | HI-3 |
| 1.10 | Fault-injection experiments: EV-01 (U1, U2), EV-02 (U1), EV-03, EV-05; unattended via `run_matrix.py` | data + confusion tables | HI-4 (cell change) |
| 1.11 | Debug anything that failed; fix; re-run affected tests (SC-7) | debug log | — |
| 1.12 | Independent repeat session (new power-up, re-seated wires); regression pack; repeatability report (SC-8) | `stage1_repeatability.md` | HI-3 |
| 1.13 | Performance evaluation (SC-9); stage report; gate G1 | `stage1_report.md`, tag `stage1-complete` | HI-gate |

## 15.8 Failure handling, regression rule, optimisation

**When a test or experiment fails or performance looks poor:** (1) reproduce with a repeated logged run; (2) root-cause using logs and analyzer captures (wiring, baud, pacing, level, DUT bug, oracle bug, fuzzer bug); (3) list alternatives and predicted effects; (4) change one factor at a time on a branch with fixed seeds; (5) re-run the affected experiment with paired statistics; (6) keep only technically justified changes (never alter fault definitions or the analysis plan after seeing results); (7) record in `decision_log.md`. Levers in order: link integrity → pacing (D-11) → `T_hb` margin → class weights → adaptive rule → DIAG frequency.

**Regression rule.** After a stage gate, any change to `core/` (PRNG, frame, mutation, campaign, oracle), `transport/` of an already validated interface, the DUT protocol header, or the logging schema requires: UT/IT-01 re-run, EV-04 on the Uno cell, and a 5-seed regression pack on every validated cell. Results that the change invalidates are re-run or marked superseded in the manifest; frozen stage evidence is never edited.

**Debugging register**

| Symptom | Likely causes | Detect | Remedy | Verify |
|---|---|---|---|---|
| No replies | baud mismatch; TX/RX not crossed; missing GND; level | analyzer CH0/CH1 | one source of baud; fix wiring | HW-04 |
| Reply rate low | SoftwareSerial drops, debug prints, STM32 parser bug | per-class reply rate | disable `DUT_DEBUG`; fixed parser | EV-00U |
| Phantom replies | loopback or 0x5A in payload | `UNSOLICITED` count | seq matching | UT-07 |
| Pin overvoltage | 5 V into 3.3 V pin | HW-02 | divider/shifter | HW-02 |
| Boot problems | strapping pins | boot log | no external pull on GPIO12; release buttons | HW-08 |
| Uno upload fails | wrong board id, wrong USB driver, bootloader | upload log | `board = uno`; U-20 | HW-01 |
| Spurious liveness loss | DUT loop stall; margin; ISR | HW-01/05 | remove prints; check ISR | HW-01 |
| False PASS-like result | demo code | flags in `run_start` | measurement build only | E2E-05 |
| Fast reset unseen | reboot < `T_hb` | F5 without DIAG | DIAG | EV-05c |
| I²C garbage/false ACK | shared OLED | decode shows 0x3C | exclusion/off | HW-11 |
| I²C frame lost | AVR 32 B buffer | frame length vs profile | profile 16/24 | HW-11 |
| SPI reads 0xFF | MISO floating/slave absent | analyzer | wiring, pull-up | HW-10 |
| Controller resets | watchdog/blocked logger | `esp_reset_reason` | non-blocking, higher log baud | E2E-06 |
| Build errors | LEDC API, library drift | compile | pin versions; wrapper | U-16 |
| Replay mismatch | seq/XOR rebuilt | analyzer diff | verbatim bytes | HW-07 |
| Nucleo unusable | ST-LINK fault | upload fails | U-06 | HW-01 |

## 15.9 Stage 2 — STM32 Nucleo (UART + SPI + I²C)

Starts only after **G1 is signed off**.

| Step | Action | Tests / evidence | Human |
|---|---|---|---|
| 2.1 | Disconnect all Uno signal wires; power only the Nucleo from its own USB | — | HI-5 |
| 2.2 | **Verify ST-LINK (U-06)**: enumeration, upload of a toggle sketch, analyzer capture of the toggle; resolve jumpers/cable. If it fails, stop and invoke the 8.1 fallback decision | U-06 entry | HI-5 |
| 2.3 | Verify header pins (U-07), SPI1 alternate functions (U-08), Wire pins and buffer (U-11) with one-pin tests on the analyzer | `pin_map.md` | HI-5 |
| 2.4 | Implement the Nucleo DUT (`dut/stm32`): UART 115200 and 9600, SPI slave, I²C slave; faults F0–F5; DIAG; `.noinit` (HW-13) | UT-18, builds | — |
| 2.5 | Controller: `spi_transport`, Nucleo profiles; **regression rule** applies to any `core/` change | UT/IT green | — |
| 2.6 | Wire per 8.5.A one subsystem at a time (UART → heartbeat/reset → SPI → I²C) with analyzer checks | HW-01, HW-04, HW-06, HW-07, HW-10, HW-11, HW-12, HW-13, EV-00U/S/I | HI-5 |
| 2.7 | EV-01 (S1, S2, S3), EV-03, EV-04, EV-05 (reduced), EV-02 (reduced, S1) | data | HI-4 (cell change) |
| 2.8 | **EV-06 cross-board comparison with the Uno** (12.7) | comparison tables | — |
| 2.9 | Debug, repeat session (SC-8), performance evaluation (SC-9), stage report, **G2** | `stage2_report.md`, tag | HI-gate |

## 15.10 Stage 3 — ESP32 controller integration

Starts only after **G2 is signed off** (or after the builder-approved Stage 2 outcome of 8.1).

| Step | Action | Tests / evidence |
|---|---|---|
| 3.1 | Unify the controller build: one firmware supporting `BOARD uno|nucleo` and the validated interfaces from the OLED and the CLI; remove stubs | build, UT |
| 3.2 | Persistence and standalone flows: failure records in NVS survive power-cycle; replay and minimise from the OLED menu without a PC; export on request | **INT-04** |
| 3.3 | Automation: `run_matrix.py` plans for every validated cell with automated DUT flashing and prompts only at wiring changes | **INT-02**, **INT-03** |
| 3.4 | Regression: EV-R (12.8) with the final firmware, new session | **INT-01** |
| 3.5 | Robustness of the pipeline: kill the logger mid-run ⇒ run flagged invalid and re-run; unplug heartbeat/RX mid-run ⇒ correct events (E2E-05) | **INT-05** |
| 3.6 | Optional portable power build (8.3, U-15) with HW-03/HW-09 if the builder wants it | **INT-06** |
| 3.7 | Soak 60 min per DUT (E2E-06) | **INT-07** |
| 3.8 | Final consolidation: manifest completeness, analysis reproduced from raw data on a clean clone, README, CHANGELOG, CITATION, license decision (**HI-8**), technical write-up (Section 16) | **INT-08**, `stage3_report.md`, **G3** |

| Test | Objective | Pass/fail |
|---|---|---|
| INT-01 | EV-R regression equals earlier results | stream hashes identical; outcome differences explained |
| INT-02 | ≥ 2 h unattended automated session across cells | all runs valid or re-run automatically; no manual action except wiring prompts |
| INT-03 | Automated logging and result collection | manifest complete; PL-01…PL-05 pass on the session |
| INT-04 | Standalone (no PC) flows | records survive power-cycle; replay/minimise from OLED complete |
| INT-05 | Pipeline fault tolerance | invalid runs flagged; reruns succeed |
| INT-06 | Portable power (optional) | no brown-out reset for 30 min; rails recorded |
| INT-07 | Soak | no controller reset; heap not trending down; logger gapless |
| INT-08 | Reproducibility from a clean clone | tables/figures regenerate with identical hashes |

## 15.11 Human interaction points

| ID | When | What the builder does / provides |
|---|---|---|
| HI-1 | Stage 0 | Analyzer model/manual, multimeter, Uno model/availability, datasheets if no internet, buzzer (optional), second ESP32 yes/no |
| HI-2 | Stage 1 | Resistance/identification measurements (U-12, U-17, buzzer) |
| HI-3 | Stage 1 | Assemble and connect the Uno interface; photos; USB/analyzer connections; repeat session |
| HI-4 | Stages 1–3 | Change wiring between cells when `run_matrix.py` asks |
| HI-5 | Stage 2 | Connect the Nucleo; ST-LINK checks; wiring subsystem by subsystem |
| HI-gate | each gate | Review stage report and approve or reject |
| HI-8 | Stage 3 | License, authors, title |

## 15.12 Rules and handover instructions for Agent 2 — AUTONOMOUS PROJECT DEVELOPMENT

Agent 2: this document is your **primary technical specification** and the execution order is **sequential**. `AutoFuzzer.pdf` and the ZIP are supporting references only; where they disagree with this document, follow this document and log the disagreement. Do not redesign the architecture.

You must:

1. Read the whole specification; follow Stages 0 → 1 → 2 → 3 and do not start a stage before the previous gate is signed off.
2. Prepare the repository (13.2) and set up the environment; verify the unresolved items at the stage that needs them (Section 14), by the exact steps given.
3. Implement all software and firmware specified in Section 9 (controller core first, then per-stage modules), build, and run unit and integration tests; keep simulation separate from hardware evidence.
4. Guide the builder through physical assembly in the stages of 8.8. **Do not assume any [U] item**; never connect a 5 V output to an ESP32 pin without the verified divider/shifter; ask for a photo before each first power-up.
5. Flash the boards, run the hardware tests and experiments of the stage, inject faults through the seeded-fault DUT builds, capture and decode signals with the logic analyzer, collect and store all data under Section 13.
6. Analyse results with the specified statistics; debug failures; improve algorithms only through the 15.8 process; repeat tests; never tune on results in a way that alters fault definitions or the analysis plan.
7. Evaluate performance (SC-9), compile the stage report (15.4) and request the gate.
8. After G3, generate the final GitHub repository and the technical write-up (Section 16) from stored evidence only.

Conduct rules: do not trust any unverified result or assumption, including everything in `reports/`, README numbers, simulator output, and anything marked [R], [X] or [U]. Never fabricate or relabel data. If a design decision here proves impossible or wrong, **stop, document the evidence and a proposed correction in `docs/decision_log.md`, and apply it only with that record**; do not deviate silently. If a required instrument or part is missing, state which criteria it blocks and report them as unmet. Ask the builder before changing the MCU, buying hardware, substituting a board, publishing, or changing the paper's claims.


# 16. Final technical write-up (to be produced by Agent 2)

All content derives from stored evidence. Every table cell and figure carries a run-id list or `MANIFEST.csv` filter in its caption; a `docs/paper/traceability.csv` maps each reported number to run ids and analysis script commit.

| Chapter | Required content |
|---|---|
| Abstract | Scope (UART validated; SPI/I²C only if EV-00S/I pass), measured headline results with intervals, explicit limitations |
| 1 Introduction | Problem, gap, contributions (Section 2.5 only), honest scope |
| 2 Related work | Only verified references (U-19); positioning versus boofuzz, AFLNet, HALucinator, P2IM, µAFL, debug-interface fuzzing, SHiFT, EmbedFuzz (each **only if verified**) |
| 3 System design | Architecture (Fig. 1), state machine (Fig. 4), test-case flow (Fig. 5), frame format, 10 classes with expected-reply table, PRNG and phases, oracle (conformance, heartbeat, DIAG), replay and ddmin, SPI/I²C mappings; equations (1) frame XOR, (2) `t − t_hb > T_hb`, pacing arithmetic, xorshift32 recurrence |
| 4 Hardware | Final schematic/wiring (Figs. 2–3), BOM with actual cost, level translation, power, measured static levels (HW-02), analyzer capabilities and limits (Section 10.4) |
| 5 Implementation | Toolchain, module list, build flags, determinism rules, DUT firmware and seeded faults |
| 6 Verification | Unit/integration/hardware test results (Section 11), EV-00 findings, discovered defects and fixes |
| 7 Experimental method | EV-01…EV-05 designs, seeds, statistics, analysis plan, invalid-run handling |
| 8 Results | Organised by stage (Uno, then Nucleo): trigger rate, detection rate, time-to-trigger/detect, replay classes, minimisation ratios, conformance, false-event rate, latency, reset coverage, baseline comparisons, the EV-06 matched-setting Uno-vs-Nucleo comparison and the EV-R regression — with intervals and n |
| 9 Discussion | What the results do and do not show; synthetic nature of faults; oracle limits |
| 10 Limitations and threats to validity | Section 17.2 plus any discovered |
| 11 Corrections to the earlier version | Appendix listing IR-01…IR-24 and how each was resolved |
| 12 Conclusion | Only supported claims |
| Appendices | Wiring tables, log schema, plans, raw-data availability statement |

Figures: block diagram, wiring, state machine, detection-rate bars with intervals, Kaplan–Meier curves, latency histogram, conformance heat-map. **No result, number or claim from the original paper's dataset may appear except in the corrections appendix.**

# 17. Acceptance criteria, limitations, risks

## 17.1 Stage gates (each requires SC-1…SC-10 of Section 15.3 and builder sign-off)

| Gate | Specific criteria in addition to SC-1…SC-10 |
|---|---|
| **G0** | UT-01…UT-18, IT-01, IT-05, IT-06 pass in CI; AT-01 and HW-08 pass on the controller; U-01, U-02, U-05, U-09, U-16, U-18 closed; U-20 answered |
| **G1 (Uno)** | EV-00U and EV-00I pass; HW-01…HW-07, HW-11…HW-14 pass on the Uno; HW-02 shows no input to an ESP32 pin above its absolute maximum (U-18); EV-04 byte-identical streams 10/10 and byte-identical replay on the wire for all 10 classes; EV-01 for U1 and U2 with n = 30 (or approved n); EV-02 full baseline set on U1; EV-03/AT-03 false-event baseline with intervals and every non-conforming F0 event root-caused; EV-05 (a)–(d); PL-01…PL-05; repeat session consistent |
| **G2 (Nucleo)** | U-06, U-07, U-08, U-11 resolved with evidence; EV-00U/S/I pass; SPI clock reported only up to the verified limit (D-17); EV-01 for S1, S2, S3; EV-04 on S1; EV-06 comparison complete and every significant difference explained or listed as unexplained; PL tests re-pass; repeat session consistent |
| **G3 (integration / project)** | INT-01…INT-08 pass; EV-R regression consistent; repository equals 13.2 and README equals 13.3; the write-up of Section 16 generated from evidence with a traceability file; **every number in it traces to a manifest entry; nothing from the discarded dataset appears as a result**; all U-items resolved or reported as limitations; SPI/I²C labelled **validated** only if their EV-00 and E2E tests passed, else **experimental** |

No detection-rate, accuracy or speed threshold is a pass criterion: results are reported as measured.

## 17.2 Known limitations

Black-box, no coverage; the oracle sees main-loop stalls, resets (via DIAG) and non-conformance but **not** silent memory corruption; seeded faults are synthetic so rates measure oracle and generator sensitivity, not real-world vulnerability yield; the heartbeat needs a cooperative DUT; Uno SoftwareSerial UART is limited to 9600 baud and AVR I²C frames to 32 B (profile 16/24 on all boards); raw logs need a host PC; signal-integrity and SPI above `f_s/4` need an oscilloscope; CAN unsupported; one DUT per run; results from one board do not generalise to others; SPI is validated on the Nucleo only.

## 17.3 Risks

| Risk | Impact | Mitigation |
|---|---|---|
| Uno unavailable or an R4 (U-20) | Stage 1 blocked | Ask; Nano substitution only with approval (8.1.1) |
| Nucleo unusable (U-06) | Stage 2 blocked, SPI not validated | 8.1 fallback decision by the builder |
| Prototype damage (GPIO27 fault; 5 V history) | spurious results | HW-08, AT-01; replace the DevKit if flaky |
| `.noinit` not retained (U-14) | no ground truth on a board | EEPROM fallback or reduced metrics, documented |
| Analyzer capability lower than assumed (U-01) | lower verified SPI clock | D-17 rule |
| Library/core drift | build failure | pin versions (U-16) |
| Run time of the matrices | schedule | unattended automation; budgets in Section 12 |
| Core change after a gate | invalidated evidence | regression rule (15.8) |


# 19. Normative protocol contract and complete algorithm behaviour

## 19.1 Application frame and reply contract

All transports carry the same logical application frame. Byte order is little-endian for sequence numbers. Maximum payload and overlength values are profile-controlled, and the parser must reject values before reading beyond its fixed buffer.

| Field | Width | Meaning |
|---|---:|---|
| SYNC | 1 | `0xA5` |
| CMD | 1 | `0x01` normal test; `0x02` diagnostic |
| LEN | 1 | Declared payload bytes |
| SEQ_L, SEQ_H | 2 | 16-bit sequence, little-endian |
| PAYLOAD | LEN | Payload bytes |
| XOR_CHECKSUM | 1 | XOR of CMD, LEN, SEQ_L, SEQ_H and every payload byte; SYNC excluded |

Reply: `0x5A, SEQ_L, SEQ_H, STATUS`, where `0x00=ACK`, `0x02=NAK_LENGTH`, `0x03=NAK_CHECKSUM`. No reply is a valid expected outcome for deliberately incomplete frames or malformed headers when the DUT parser contract says to discard silently. A transport NACK is not an application reply.

**Parser state machine:** `WAIT_SYNC → READ_FIXED(4 bytes after sync) → VALIDATE_LENGTH → READ_PAYLOAD_AND_CHECKSUM → VALIDATE_CHECKSUM → DISPATCH → REPLY`. On inter-byte timeout, discard the partial frame and return to `WAIT_SYNC`. On invalid length, do not wait for `LEN` bytes; issue the documented length NAK when the protocol implementation can safely do so, then resynchronise. A new SYNC inside payload is ordinary data; do not restart parsing mid-frame. Fixed buffer size must be at least `maxFrameBytes = 1+1+1+2+maxPayload+1`.

## 19.2 Deterministic PRNG and seed contract

Use xorshift32 with non-zero state. `x ^= x << 13; x ^= x >> 17; x ^= x << 5` with 32-bit unsigned wrap. Seed zero is rejected; the CLI must not silently remap it. At run start store requested seed, effective seed, PRNG algorithm/version, firmware git hash and configuration hash. Each generated test case stores `prng_before` and `prng_after`. Avoid platform-dependent signed shifts and undefined overflow; use `uint32_t` only.

For unbiased range selection, use rejection sampling rather than modulo bias: for range `r>0`, compute `limit = UINT32_MAX - (UINT32_MAX % r)` and redraw while `x >= limit`, then return `x % r`. This changes the inherited modulo-based stream; therefore version the generator as `xorshift32-reject-v2`. The Python reference model must match draw-for-draw. If compatibility with existing v2.1 vectors is needed, retain a separately named `xorshift32-modulo-v1`; never mix versions within one campaign.

## 19.3 Mutation and test-case construction

The deterministic draw order for a case is: (1) phase/class selection; (2) sequence mutation if selected; (3) length selection if needed; (4) payload bytes left-to-right; (5) any rejection-sampling redraws; (6) checksum calculation or deliberate corruption. Store the final exact `tx_bytes`, not only parameters.

| Class | Generation | Expected application outcome | Safety/interpretation |
|---|---|---|---|
| VALID | LEN=8; random payload; valid checksum | ACK | Baseline parser path |
| EMPTY | LEN=0; valid checksum | ACK | Empty payload is legal by this project contract |
| MAX_LEN | LEN=maxPayload | ACK | Boundary valid |
| OVERLENGTH | LEN=overlengthLen, greater than maxPayload | NAK_LENGTH or documented bounded parser rejection | Frame length must stay within transport/buffer capability; no buffer overflow is an intended DUT behaviour |
| BAD_CHECKSUM | valid frame with checksum bit flipped | NAK_CHECKSUM | Use XOR terminology |
| TRUNCATED | construct valid LEN=12 frame, transmit only first 9 bytes, then STOP/CS high | no application reply expected | Wait at least parser inter-byte timeout plus guard before next case |
| RANDOM | LEN uniformly selected 1..maxPayload; valid checksum | ACK | Random but valid frame |
| BAD_HEADER | SYNC selected from 1..255 excluding 0xA5; remaining bytes are not crafted to create a second valid frame | silence/discard | Do not misclassify silence as DUT fault |
| BAD_LEN | LEN=0xFF with fixed short body; checksum computed over transmitted bytes | parser-specific bounded rejection | Treat exact response as a measured parser-contract outcome, not a universal assumption |
| SEQ_JUMP | valid frame; sequence offset from PRNG; checksum recomputed | ACK with echoed sequence | Sequence is correlation metadata, not necessarily DUT anti-replay enforcement |

For each class, implement at least one golden vector in both C++ and Python. Assert exact bytes, expected outcome, payload bounds and PRNG state. For mutation variants, mutate only the declared field(s); log the mutation operator and parameters.

## 19.4 Transport-specific transaction algorithms

**UART:** configure 8N1; transmit the exact byte array; record start/end timestamps and byte count. Flush TX only when required by the selected core; do not block the main scheduler. Parse reply bytes incrementally, validate SYNC and fixed length, correlate SEQ. Timeout begins after the final stop bit, not before transmission completes. For 9600 8N1, estimate wire time as `10 × bytes / 9600`; add measured DUT turnaround and guard margin.

**SPI:** ESP32 is master; DUT is slave, mode 0, MSB first. Transaction W: assert CS, clock exact frame bytes, deassert CS. DUT validates and stages a reply. After `reply_gap_us` (start 1000 µs), transaction R asserts CS and clocks `RDY + 4 reply bytes` (5 bytes total). `RDY=0x01` means a reply is staged; `RDY=0x00` means no application reply; `0xFF` across all bytes indicates likely unconnected/pulled-up MISO and is classified as transport-not-present only after wiring preflight. DUT must clear the staged reply after one read or expiry. The ESP32 must read MISO; TX-only SPI is not a completed implementation. DIAG uses the same staged-reply mechanism with its defined diagnostic payload and explicit read length.

**I²C:** fixed 7-bit DUT address `0x10`. Write frame with START/address-W/data/STOP. Capture `endTransmission()` code separately (success, address NACK, data NACK, other bus error). Only after successful write, request exactly four reply bytes. Validate `0x5A`, sequence and status. `0xFF` bytes are not an application reply. Address NACK at 0x10 is a DUT-presence/transport event; do not count it as NAK_LENGTH. Keep OLED at its own address and physically isolate it if it affects measurement. Use 100 kHz initially. Profile payload max 16 and overlength 24; verify actual Wire buffer size on the exact core.

## 19.5 Oracle, correlation and classification

The oracle is a three-channel decision system:

- **Application conformance:** expected status and matching sequence compared with parsed reply.
- **Liveness:** heartbeat edge recency and reset/boot evidence.
- **Ground truth:** DUT diagnostic counters for synthetic fault trigger and boot count, when that diagnostic path has passed its own validation.

Reply correlation labels: `MATCHED`, `LATE`, `DUPLICATE`, `UNSOLICITED`, `MALFORMED`, `NO_REPLY`. An unmatched or malformed reply is recorded; it is not silently assigned to the most recent frame.

Outcome labels: `CONFORMS`, `EXPECTED_SILENCE`, `UNEXPECTED_REPLY`, `WRONG_STATUS`, `WRONG_SEQUENCE`, `SILENT_GAP`, `TRANSPORT_ERROR`, `HEARTBEAT_LOSS`, `RESET_DETECTED`, `LOGGER_INVALID`. `SILENT_GAP` is assigned only when a reply was required and transport preflight is healthy. `TRANSPORT_ERROR` invalidates the affected observation and may abort after five consecutive transport errors. `HEARTBEAT_LOSS` requires a heartbeat previously observed in the current run and no ISR overflow.

## 19.6 Heartbeat and recovery

DUT toggles heartbeat every 100 ms while its main application loop is healthy. Start threshold `T_hb=350 ms`; boot/reset grace `T_grace=2000 ms`; recovery deadline `T_rec=3000 ms`. The controller records edge timestamps in a bounded ring or atomic latest-edge structure. ISR must not print, allocate, or call non-ISR-safe APIs. Overflow increments `hb_overflow_count`; any run with overflow is invalid for liveness claims. A heartbeat is considered alive only after at least one valid edge in the current run and if `now-last_edge <= T_hb` outside grace. On loss: stop new TX, freeze preceding and current case metadata, request DIAG if transport remains responsive, assert reset only if reset wiring has passed HW-06, wait up to T_rec, record recovery time and boot counter. Continue-after-recovery is the evaluation default; stop-on-first is a selectable diagnostic mode.

## 19.7 Seeded fault model and ground truth

Fault injection is enabled only in explicitly labelled DUT test builds. Recommended faults are deterministic and independently selectable: F0 normal/no fault; F1 parser task/application-loop stall; F2 heartbeat task stall while protocol loop remains responsive; F3 controlled reset; F4 bounded response suppression; F5 diagnostic-counter-only trigger for calibration. Each build records `fault_id`, trigger condition, `fault_count`, `last_fault_seq`, boot count and whether trigger actually executed. Do not use uncontrolled memory corruption or unsafe power faults as a first implementation. The controller compares detected event to DUT ground truth and builds a confusion matrix. A trigger not reached is not a missed detection; it is an untriggered trial and is reported separately.

Persistence of `.noinit` is not assumed. Verify per board. If it fails, use a wear-aware EEPROM/flash strategy or report ground truth unavailable for that reset mode. Do not claim persistent counters without a power/reset matrix test.

## 19.8 Failure record, exact replay and minimisation

A failure record contains run ID, failure ID, profile, interface, board identity, firmware hash, seed, PRNG version/state, sequence, class, phase, expected outcome, exact TX bytes, observed RX bytes, timestamps, heartbeat snapshot, diagnostic snapshot, reset/recovery result, analyzer capture reference and classification confidence.

**Exact replay:** transmit the stored `tx_bytes` without rebuilding, changing sequence, recalculating checksum, or applying a new mutation. Cold replay first performs a validated DUT reset and checks baseline diagnostics; warm replay does not reset. Use configurable R (default 3 UI; 5 research) and classify deterministic if k=R, intermittent if 0<k<R, not reproduced if k=0. Report cold and warm separately.

**Minimisation:** only begin after deterministic cold replay. Preserve the original record immutable. Use ddmin over removable payload segments and, where safe, transaction sequences. Each candidate is a new derived case with its own checksum recomputed according to the original mutation class; for BAD_CHECKSUM preserve the invalid-checksum property, for BAD_HEADER preserve malformed sync. Reset before every candidate, run the same oracle, and stop at 64 probes or the configured wall-time budget. A candidate is retained only if it reproduces the same failure signature, not merely any failure. Output original bytes, candidate bytes, removed ranges, probe count, reproduction count and minimisation ratio `min_bytes/original_bytes`.

## 19.9 Adaptive scheduling

Static phase weights are the research baseline. Adaptive scheduling is optional and must not be enabled until static experiments are reproducible. If enabled, reward only novel or unexpected outcomes; never reward expected NAKs, expected silence, or transport errors. Bound each class weight to 4× its phase base weight; epsilon exploration 0.10 among classes whose base weight is non-zero. Log every weight update and selection probability. Compare adaptive and static campaigns using matched seeds/durations and report whether it improves unique failure discovery without increasing invalid runs.

## 19.10 Persistent logs and result analysis

Primary raw evidence is JSONL streamed over USB serial to the host logger. Each event has monotonic `n`, controller monotonic `t_us`, `run_id`, `event`, firmware hash and profile. The host adds wall-clock receive time separately. Never infer controller time from host arrival time. Validate each line against JSON Schema; a missing sequence number, malformed line, overflow, serial disconnect or logger exception marks the run incomplete/invalid. NVS stores compact summaries and a bounded failure index only; it is not a substitute for raw logs.

Minimum metrics:

- Trigger rate = injected faults whose trigger condition executed / eligible injected-fault trials.
- Detection sensitivity = detected triggered faults / triggered faults.
- False-positive rate = false fault detections / fault-free opportunities.
- Precision = TP/(TP+FP); recall = TP/(TP+FN). Undefined denominators are `NA`, not zero.
- Detection latency = detection timestamp − fault-trigger timestamp; report median, IQR and confidence interval.
- Reply conformance = conforming required-response transactions / transactions requiring a response.
- Replay reproducibility = reproductions / replay attempts, split cold/warm.
- Minimisation ratio = minimized byte count / original byte count, only for successfully minimized cases.
- Campaign throughput = valid test cases / elapsed campaign seconds; exclude paused time and report both active and wall time.
- Invalid-run rate = invalid campaigns / all started campaigns.

Report numerator, denominator, n, interval method, exclusions and run IDs for every percentage. Use Wilson or exact binomial intervals for proportions; median bootstrap intervals for latency; Kaplan–Meier only when right-censoring is meaningful and assumptions are stated. Do not report an aggregate score as a substitute for the metrics above.

# 20. Hardware implementation and safe wiring rules

## 20.1 Stage 0 physical inventory

Before wiring, photograph front/back and record: ESP32 module marking and DevKit revision; Uno marking and MCU; Nucleo exact board SKU, MCU and revision; logic-analyzer model, input voltage tolerance, threshold settings, maximum sample rate per channel and USB isolation; multimeter model; buzzer marking/type; available regulated USB supplies/cables; level-shifter IC markings; resistor values. Use continuity mode with all boards unpowered to verify ground and identify shorts. Do not probe powered circuits in resistance mode.

## 20.2 Logic analyzer limitations

“8 channels, advertised 24 MHz” is not enough to assert a verified 24 MHz sample rate or 5 V tolerance. Read the exact analyzer documentation and test its input threshold/range. For reliable digital timing, begin at a sample rate at least 4× the signal frequency and preferably 10× for edge/timing analysis. For SPI, cap the tested SCK at `floor(verified_sample_rate/4)` unless a faster rate is independently verified with an oscilloscope. At 24 MS/s verified, initial maximum would be 6 MHz by this conservative rule; 1 MHz is the default. Do not connect a 5 V logic signal until analyzer input tolerance is confirmed; tap the divided 3.3 V node instead. Logic analyzers do not establish analog rise time, overshoot, ringing, or voltage margin.

## 20.3 Safe Uno signal interface

For Uno TX and heartbeat to ESP32, use independent 1 kΩ series and 2 kΩ shunt-to-GND dividers only after verifying resistor values and measuring the node. Ideal node at 5.0 V is 3.33 V. Measure actual high and low under load; pass only if below ESP32 absolute maximum and above its VIH requirement as stated in the verified datasheet. For ESP32 TX to Uno RX, use a unidirectional logic buffer/translator whose datasheet guarantees a 3.3 V input is recognized at its supply voltage; e.g. 74AHCT-family input thresholds can be suitable when operated at 5 V, but verify the exact selected part and package. Do not use an arbitrary BSS138 I²C module as the default push-pull UART translator. If the selected translator is unavailable, a resistor divider is not a valid solution for 3.3 V→5 V; use a verified 3.3 V-compatible buffer or stop.

## 20.4 I²C level shifting and pull-ups

Use a bidirectional MOSFET I²C translator (BSS138-based module or equivalent) with LV referenced to 3.3 V and HV referenced to measured Uno 5 V. Confirm the module's channel orientation and pullups. Measure the equivalent pull-up resistance on each side with power off and verify idle voltages with power on. For parallel resistors, `1/R_eq = Σ(1/R_i)`. At 100 kHz, calculate rise time using `t_r ≈ 0.8473 × R_p × C_bus`; keep within the I²C standard-mode limit (1000 ns) and sink-current limits. Do not indiscriminately add 4.7 kΩ pullups if the OLED and shifter already include them.

## 20.5 Power and reset

Use separate USB supplies for controller and DUT, with common ground. Check 5 V and 3.3 V rails before signal wiring. The controller reset output must only pull DUT reset low through a verified open-drain/low-side arrangement. Default state must release reset. Determine the reset polarity and minimum pulse width from the exact board manual/datasheet; start with a conservative 10 ms low pulse only if compatible, then validate reset and recovery. Never drive a DUT reset pin high from the ESP32. If board reset semantics or header access are unclear, do not connect reset; use manual reset and mark automated recovery unvalidated.

## 20.6 Buzzer selection

Identify whether the physical buzzer is active (sounds on DC) or passive (requires AC/PWM), its rated voltage and current. If unknown, leave it disconnected and compile with `AF_BUZZER=NONE`. For a low-current active buzzer whose current is within a verified transistor switch design, use an NPN low-side driver with base resistor selected from forced beta ≤10, base pulldown, and flyback diode only for an inductive/magnetic load. Piezo buzzers do not need a flyback diode. Never drive a buzzer directly from an ESP32 GPIO unless its datasheet explicitly permits the measured current; default is transistor driver. Record polarity and current measurement.

## 20.7 Stage-specific connection tables — mandatory verification

The detailed v2.1 tables in Section 8.5 are candidate wiring maps, not permission to connect blindly. Apply these branches:

| Stage | Controller-to-DUT links | Required preconditions |
|---|---|---|
| Stage 1 UART | GPIO17→verified 3.3-to-5 V buffer→Uno D3 RX; Uno D2 TX→1k/2k divider→GPIO16; Uno D4 heartbeat→1k/2k divider→GPIO26; common GND; reset only after HW-06 | Uno R3/ATmega328P confirmed; D2/D3 SoftwareSerial sketch verified; divider nodes measured; buffer part datasheet checked |
| Stage 1 I²C | GPIO21/22↔verified bidirectional translator↔Uno A4/A5; address 0x10; common GND; heartbeat divider; reset optional | Pullups calculated; OLED address/load isolated or documented; AVR Wire buffer verified; no direct 5 V to ESP32 |
| Stage 2 UART | GPIO17→verified Nucleo RX; Nucleo TX→GPIO16; heartbeat→GPIO26; common GND | Exact Nucleo model and alternate functions verified; 3.3 V levels measured; ST-LINK/USB serial not confused with DUT UART |
| Stage 2 SPI | GPIO18 SCK, GPIO23 MOSI, GPIO19 MISO, GPIO5 CS; common GND; optional reset | Exact pin alternate functions verified; MISO pull-up 10 kΩ to 3.3 V; logic analyzer verified; 1 MHz initial clock |
| Stage 2 I²C | GPIO21 SDA, GPIO22 SCL↔verified Nucleo I²C pins; address 0x10; common GND | Actual MCU pins and board routing verified; pullups at 3.3 V; correct STM32duino/ HAL pin configuration |

Disconnect all signal wires from one DUT before connecting another. Never leave two DUTs on the shared bus. Keep only a common ground bus if the physical layout requires it and verify no unintended power path exists.

# 21. Software module contract and build order

Use the v2.1 directory structure in Section 13.2 as the baseline, with these required separations:

| Module | Responsibility / interface | Failure behaviour | Required tests |
|---|---|---|---|
| `config/board_profile` | Board identity, pin map, voltage domain, protocol profile, timing constants | Refuse unknown board profile | profile validation tests |
| `core/prng` | Versioned deterministic generator, unbiased bounded range | Reject seed 0; no hidden fallback | golden vectors, C++/Python parity |
| `core/frame` | Build/parse bounded frame, XOR checksum | Reject oversize before buffer access | boundary, malformed, fuzz parser tests |
| `core/mutation` | Select class, apply mutation and record metadata | Fail closed on unsupported class | deterministic golden vectors |
| `transport/uart` | UART TX/RX nonblocking and parser | transport error distinct from DUT result | UART loopback then physical DUT |
| `transport/spi` | W and R transactions, CS timing, MISO validation | all-FF/timeout classified as transport absence until preflight | mock + physical capture |
| `transport/i2c` | write/read, status codes and address policy | address NACK distinct from application NAK | mock + physical capture |
| `monitoring/heartbeat` | ISR timestamps, overflow count, liveness | overflow invalidates liveness evidence | synthetic edge tests + HW |
| `oracle/response_oracle` | Correlation, expected outcome and classification | ambiguous response remains unclassified | table-driven oracle tests |
| `faults/recovery` | Freeze, DIAG, reset, recovery | no reset if reset path not validated | reset matrix |
| `failure/store` | Immutable failure records and NVS index | write failure invalidates persistence claim | capacity/power-cycle tests |
| `replay/replay_engine` | exact byte replay cold/warm | missing bytes = reject replay | byte equality tests |
| `minimise/ddmin` | candidate reduction preserving failure signature | budget exhaustion returns partial result | synthetic oracle tests + physical replay |
| `campaign/scheduler` | phase timing and optional adaptive weights | static baseline default | schedule determinism tests |
| `logging/event_logger` | JSONL event output, monotonic counter | overflow/disconnect invalidates run | schema and sequence tests |
| `ui/cli` | commands and local UI | invalid commands return structured errors | command parser tests |
| `tools/logger.py` | host serial capture and integrity check | nonzero exit on gap/malformed line | fixture logs + disconnect test |
| `tools/analyze.py` | metrics and intervals | no fabricated values; NA for undefined | known synthetic fixtures clearly labelled |

**Implementation order:** (1) freeze toolchain and compile minimal controller; (2) shared types/profile; (3) PRNG/frame/golden vectors; (4) mutation and scheduler; (5) UART transport + parser; (6) oracle and heartbeat; (7) logger/schema; (8) Uno DUT and Stage 1; (9) I²C transport and Stage 1; (10) fault/replay/store/minimiser; (11) Nucleo UART; (12) SPI; (13) Nucleo I²C; (14) analysis and cross-board comparison; (15) Stage 3 UI/automation/regression. No module may be marked complete solely because its header compiles.

Each public module must have a header contract, explicit units for time values, bounded buffers, no blocking delays in the campaign loop, deterministic error codes, and host-side tests wherever logic can be separated from hardware.

# 22. Test catalogue and evidence requirements

Every test record must include: ID, software commit, build flags, board SKU/MCU, DUT firmware hash, profile, wiring revision, instrument model/configuration, seed, run ID, raw log path, analyzer capture path if applicable, operator, UTC timestamp, outcome and reviewer. If any field is unavailable, state `UNKNOWN` and explain; do not invent it.

| ID | Objective and procedure | Pass criteria | Failure / evidence |
|---|---|---|---|
| ST0-01 | Inventory controller, Uno, Nucleo, analyzer, DMM, buzzer; photograph markings | all IDs recorded; unknowns remain explicitly blocked | photo set + inventory CSV |
| ST0-02 | Verify ESP32/Uno/Nucleo voltage rails independently with DMM | within exact board documentation limits | measured table; stop on out-of-range |
| ST0-03 | Verify each level-shifter/divider unpowered and powered, no DUT GPIO connected initially | all destination highs/lows meet exact datasheet limits | circuit photo + voltage table |
| ST0-04 | Clean PlatformIO build of each intended environment from fresh dependency install | reproducible build; versions pinned; no warnings misreported as errors | complete build logs + `pio pkg list` |
| ST0-05 | Unit and model tests, including golden frames, PRNG parity and JSON schema | all required tests pass; failures triaged | pytest/JUnit logs, commit hash |
| ST1-U-01 | Uno UART clean exchange, 9600 8N1, 100 valid frames | 100/100 correctly parsed and sequence-correlated; no framing/transport errors | JSONL + LA capture |
| ST1-U-02 | Uno UART mutation classes; one vector per class then campaign | observed outcomes match documented class oracle; no unsafe DUT state | per-class matrix + raw bytes |
| ST1-I-01 | Uno I²C address 0x10 preflight and 100 valid exchanges at 100 kHz | address ACK, data write, four-byte reply and sequence match | LA capture + transport codes |
| ST1-I-02 | Uno I²C malformed/boundary cases | bounded parser; no buffer overrun; expected/observed outcomes recorded | per-class logs + reset/heartbeat evidence |
| HW-02 | Measure all 5 V→ESP32 divider nodes and 3.3 V→5 V buffer output before connection | all levels inside exact datasheet ranges | DMM table and part datasheet citations |
| HW-06 | Validate DUT reset low pulse, release, boot and recovery for each board | correct reset; no unintended power; recovery ≤ configured deadline | LA capture, DIAG before/after |
| HW-07 | Compare logged UART TX bytes to analyzer-decoded bytes | byte-identical for all captured test vectors | capture CSV and decoder report |
| HW-08 | Controller-only loopback and UI smoke test | only controller TX/RX path validated; no DUT claim | explicit loopback label + log |
| HW-10 | Nucleo SPI W/R exchange at 1 MHz; capture CS/SCK/MOSI/MISO | exact clocks/bytes; RDY and reply valid; no stuck CS | LA capture, decoded transaction table |
| HW-11 | I²C pullup/address/buffer check on each board | measured pullups/rise-time acceptable; 30-byte physical frame only if actual buffer supports it; otherwise approved profile lowered | resistance/voltage/capture evidence |
| HW-12 | Fault trigger and diagnostic counter validation | each seeded fault trigger independently observed; DIAG agrees | fault matrix, raw logs, reset mode |
| HW-13 | `.noinit`/persistent counter retention over 20 resets and one power cycle | exact documented retention behaviour | per-board counter table |
| EV-00 | Interface validation before every experimental stage | all baseline exchanges and analyzer evidence pass | signed stage report |
| EV-01 | Seeded fault sensitivity; minimum 30 triggered trials per fault/profile unless approved | all triggered/untriggered/detected states accounted; intervals reported | confusion matrix, trigger logs |
| EV-02 | Baseline campaigns, fault-free builds, matched seeds/duration | false-event baseline quantified with interval | run manifest + analysis output |
| EV-03 | Clean DUT campaign across test classes | no unverified failure attributed to DUT; every event triaged | event table + failure records |
| EV-04 | Determinism and replay exactness: same build/config/seed 10 repeats | identical TX byte stream; stored replay byte-for-byte identical on wire | hashes + analyzer decode |
| EV-05 | Oracle quality: expected ACK/NAK/silence, DIAG and heartbeat independently exercised | confusion matrix and known blind spots documented | labeled trial set |
| EV-06 | Matched Uno/Nucleo UART 9600 comparison; same vectors/seeds/duration | all differences reported with uncertainty; no unsupported generalisation | paired run IDs + McNemar/intervals |
| EV-R | Stage 3 complete regression of frozen Stage 1/2 vectors | no regression beyond predeclared tolerances; deviations root-caused | CI report + hardware captures |

**Required test procedure format:** for every row above, expand in the stage report into: objective; exact hardware; configuration; ordered steps; expected result; pass threshold; failure threshold; evidence file names. Do not infer pass from a screenshot without the corresponding machine-readable logs. Tests blocked by missing equipment are `NOT TESTED`, not `PASS`.

# 23. Stage gates and permission to proceed

| Gate | Required evidence before approval | Must not proceed if |
|---|---|---|
| G0 / Stage 0 | Inventory, verified voltage limits, safe level-interface bench tests, pinned toolchain, clean build, host/unit tests, controller self-test, finalized Uno identity, exact Nucleo identity or explicit blocked status | 5 V safety unverified; board identity unknown; build not reproducible; test logger corrupts data |
| G1 / Stage 1 Uno | UART and I²C EV-00; all relevant hardware tests; seeded fault trigger and DIAG evidence; exact replay; logger integrity; baseline campaigns; stage report and builder approval | Uno R3 not confirmed; any ESP32 input exceeds limit; no physical analyzer capture for claimed wire behaviour; unresolved false positives |
| G2 / Stage 2 Nucleo | Exact Nucleo SKU/MCU and pin mapping; UART/SPI/I²C EV-00; SPI W/R MISO verified; reset/heartbeat validated; seeded faults; matched UART comparison; stage report and approval | Board-specific pin map unverified; SPI is TX-only; no MISO response; sample rate insufficient for claimed clock; any interface is only simulated |
| G3 / Stage 3 | Integrated UI/CLI, automated campaigns, all stage regression vectors, persistence, replay/minimisation, raw data integrity, reproducible analysis, final repo/docs, signed audit | regression not rerun after shared-core changes; any result lacks manifest traceability |
| Optional G4 / Nano | Separate identity, environment, wiring and full relevant tests; all output labelled Nano | Nano substituted retroactively for Uno or results mixed |

**Regression rule:** any change to shared PRNG, frame, mutation, oracle, transport abstraction, timing, heartbeat, logging or failure schema invalidates the corresponding frozen regression set. Re-run all affected host tests and the last hardware golden-vector suite before accepting the change. Any change to voltage interface, wiring, pin map or reset circuit requires repeat electrical safety tests before powering the DUT.

# 24. Experimental integrity, reporting and limits

1. All experiments must execute on the named physical board with the named firmware build. The test manifest is the source of truth.
2. Every campaign uses a unique run ID and records board, firmware hash, controller hash, seed, profile, wiring revision, instrument setup, fault build, operator and time.
3. Do not copy numerical results from v2.1, reports, paper drafts, screenshots or simulation output into the Results section. Legacy data may be described only as discarded/unverified in a correction appendix.
4. A run is invalid if the logger drops events, the event counter is non-monotonic, heartbeat ISR overflows, serial disconnects, power falls out of range, wiring changes mid-run, or transport preflight fails.
5. Report actual n and exclusions. Use exact or Wilson intervals for proportions. Do not state “100% reliable” from a finite sample. No detection-rate threshold is invented as a pass criterion; the pass condition is valid measurement and complete accounting.
6. Report synthetic-fault sensitivity separately from naturally occurring DUT faults. Do not imply real-world exploit coverage.
7. Distinguish interface state in every table: `DESIGNED`, `COMPILED`, `HOST_TESTED`, `LOOPBACK_TESTED`, `HARDWARE_TESTED`, `EXPERIMENTALLY_EVALUATED`.
8. The tool does not provide code coverage, symbolic execution, memory-safety proof, silent data corruption detection, or broad device-family generalisation. It is a deterministic black-box stimulus and monitoring platform.

# 25. Agent 2 self-audit — complete only after execution

**This section is intentionally blank at handover. Agent 2 must fill it using evidence.** The answer choices are `YES`, `NO`, and `NOT TESTED`. A YES without an evidence path is invalid. No statement below implies that work has already been performed.

| Audit ID | Question | Answer (YES/NO/NOT TESTED) | Evidence path / commit / run ID | Notes / blocker |
|---|---|---|---|---|
| AUD-01 | Is the controller board identity confirmed from markings? | NOT TESTED |  |  |
| AUD-02 | Is the Uno R3 and ATmega328P identity confirmed? | NOT TESTED |  |  |
| AUD-03 | Is the exact Nucleo SKU, MCU and ST-LINK functionality confirmed? | NOT TESTED |  |  |
| AUD-04 | Are analyzer input tolerance and verified sample rate documented? | NOT TESTED |  |  |
| AUD-05 | Are all ESP32 input levels measured and within datasheet limits? | NOT TESTED |  |  |
| AUD-06 | Are power rails and reset polarity/pulse verified per board? | NOT TESTED |  |  |
| AUD-07 | Are dependencies pinned and clean builds reproducible? | NOT TESTED |  |  |
| AUD-08 | Do C++ and Python PRNG/frame golden vectors match? | NOT TESTED |  |  |
| AUD-09 | Are UART and I²C physically validated on Uno? | NOT TESTED |  |  |
| AUD-10 | Are UART, SPI and I²C physically validated on Nucleo? | NOT TESTED |  |  |
| AUD-11 | Is SPI MISO response verified, not merely MOSI transmission? | NOT TESTED |  |  |
| AUD-12 | Are seeded-fault triggers and DIAG ground truth validated? | NOT TESTED |  |  |
| AUD-13 | Is exact replay byte-identical on the wire? | NOT TESTED |  |  |
| AUD-14 | Does minimisation preserve the same failure signature? | NOT TESTED |  |  |
| AUD-15 | Are logs complete, schema-valid and persistent as specified? | NOT TESTED |  |  |
| AUD-16 | Are all experiments traceable to run IDs and analysis scripts? | NOT TESTED |  |  |
| AUD-17 | Have all stage gates been signed by the builder? | NOT TESTED |  |  |
| AUD-18 | Are all public claims consistent with the evidence-state vocabulary? | NOT TESTED |  |  |

**Evidence rule:** for hardware questions, attach photos, measured voltage tables, board markings, datasheet page references, logic-analyzer captures and raw JSONL as applicable. For software questions, attach clean build logs, test output, commit hash and exact command. For experiments, attach manifest row, run folder, raw log, analysis script version and generated output. If any evidence is absent, answer `NO` or `NOT TESTED`; never infer YES.

---

## Appendix A — Handover assumptions and known unknowns

Confirmed: ESP32 is controller; Uno R3 is first DUT; Nano is optional separate DUT; STM32 Nucleo is available but exact model is unknown; DMM is available; logic analyzer has 8 channels and is advertised as 24 MHz; oscilloscope availability is unconfirmed; buzzer type is unknown. Unconfirmed items remain physical verification tasks. The safe default for unknown hardware is **do not connect / do not power / do not claim validation**.

## Appendix B — Minimum Agent 2 completion package

At minimum Agent 2 returns: source repository; pinned build manifest; controller firmware; Uno DUT firmware; board-specific Nucleo DUT firmware; host logger and analysis tools; JSON schemas; wiring and pin-map evidence; test reports; stage reports; raw campaign data; generated plots/tables; failure records and replay/minimisation artifacts; decision log; final technical report; completed Section 25 audit; and a limitations statement. Every generated result must be reproducible from checked-in scripts and archived raw inputs.
