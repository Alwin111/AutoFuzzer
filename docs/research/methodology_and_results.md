# AutoFuzzer: methodology and results (technical report)

Status: technical report supporting a manuscript in preparation. It reports what was measured, with the evidence class of every number, the statistical treatment, the threats to validity and the steps to reproduce. It does not claim state-of-the-art performance. See `reports/research_assessment/` for the candid readiness assessment, which concludes that the evidence is sufficient to start writing but not yet sufficient for a high-tier venue.

## 1. System under evaluation
**Controller.** ESP32-D0WD-V3 running the AutoFuzzer measurement firmware: seeded xorshift32 PRNG; structure-aware frame builder; ten mutation classes (VALID, EMPTY, MAX_LEN, OVERLENGTH, BAD_CHECKSUM, TRUNCATED, RANDOM, BAD_HEADER, BAD_LEN, SEQ_JUMP); a time-phased weighted scheduler; an expected-reply oracle; a heartbeat-pin liveness monitor with DIAG boot/fault counters; recovery; and JSONL logging (`firmware/esp32/src/`).
**Target.** NUCLEO-F446RE (STM32F446RE) running one shared frame parser (`firmware/dut/common/af_dut_protocol.h`) behind a UART, an SPI-slave and an I2C-slave front end, with seeded faults F1-F5 and an optional independent watchdog (IWDG, about 1 s).
**Frame.** `A5 | CMD | LEN | SEQ_L | SEQ_H | PAYLOAD[LEN] | XOR`. Reply `5A | SEQ_L | SEQ_H | STATUS` with STATUS 00 ACK, 02 NAK-length, 03 NAK-checksum; no reply on a truncated frame (30 ms inter-byte timeout). Maximum payload 32 bytes (UART, SPI) and 16 bytes (I2C). Per-protocol behaviour is documented in `docs/results/`.
**Links.** UART 9600 8N1; SPI mode 0 at 100 kHz (ESP32 master); I2C 100 kHz, address 0x10; heartbeat on GPIO26 (DUT toggles every 100 ms). All 3.3 V, common ground only.

## 2. Evidence classes
| Class | Meaning | Where |
|---|---|---|
| H0 | hardware, clean DUT (fault 0) | `reports/campaigns/CAMP-20261211T114824Z`, `CAMP-I2C-20261211T145416Z`, `CAMP-INT-20261211T150244Z` (I2C runs only) |
| H1 | hardware, seeded fault F1-F5 | `CAMP-FAULT-20261211T160144Z`, `CAMP-FAULT-20261211T161352Z` |
| HR | hardware replication of H0 | `CAMP-20261211T122404Z` |
| S | simulation | `legacy/research_validation/simulation` (not used here) |
| N | naturally occurring target failures | none observed |
These classes are never pooled in any table below. Counts in H0 and H1 are separate.

## 3. Method
**Test unit.** One transmitted frame and its observed outcome. Every frame is logged with campaign, run, mode, seed, sequence number, class, expected result, bytes, reply status, latency and controller outcome (`reports/final/complete_campaign_results.csv`, one row per test; raw JSONL in `reports/campaigns/<ID>/raw/`).
**Outcome classification.** The controller outcome (CONFORMS, EXPECTED_SILENCE, SILENT_GAP, TRANSPORT_ERROR, HEARTBEAT_LOSS, RESET_DETECTED, UNEXPECTED_REPLY, WRONG_STATUS, WRONG_SEQUENCE, AMBIGUOUS) is mapped to PASS, REJECTED, TIMEOUT, COMMUNICATION_ERROR, TARGET_RESET, UNEXPECTED_RESPONSE, UNCONFIRMED. An ACK is not automatically a pass and a NAK is not automatically a failure: PASS means the reply equals the class's expected reply; REJECTED means invalid input was refused (NAK-length) or ignored (expected silence); a timeout is not automatically a crash.
**Scheduling.** Phase windows of 5 s (BASELINE 0-5 s, BOUNDARY 5-10 s, OVERLENGTH, CHECKSUM, MALFORMED, RANDOM to 30 s, then FREEFORM) with per-phase class weights. Tests are paced at a fixed interval (UART 100 ms; SPI and I2C 50 ms), so throughput is a setting, not a measured limit.
**Seeds.** Fixed and recorded. Fault-free seed set per protocol: 3235823838 (valid-only), 3235825792, 3235826769, 3235827746 (fuzz), 3235828723 (random_bytes), 3235824815 (valid-only), with 3235825792 repeated once to test reproducibility. Integration seeds 3235830001-3235830011. Fault campaigns: 3235825792 and 3235826769 (10 s) and 3235831001-3235831003 (30 s).
**Liveness and recovery.** The DUT heartbeat edge stream, the DIAG boot counter and the fault counter classify a silent DUT as slow, hung or reset. Recovery is waiting for the heartbeat to return; no repeated blind resets. Seeded-fault runs use a DUT build with IWDG enabled (`-DDUT_WDT=1`).
**Statistics.** Binomial proportions with exact Clopper-Pearson 95% intervals. Independence of tests is not assumed to hold (deterministic target, fixed seeds), so intervals are indicative.
**Automated gate (deviation).** The manual confirmation step of `tools/hw_validate.py` was replaced by an automated gate: SWD chip id, wire check, heartbeat edges, per-protocol PREFLIGHT, DUT-side counters. No photographic/multimeter record exists for these campaigns.

## 4. Results (H0, clean DUT)
| Protocol | Tests | PASS | REJECTED | Other |
|---|---|---|---|---|
| UART | 620 | 576 | 44 | 0 |
| SPI | 760 | 742 | 18 | 0 |
| I2C | 760 | 739 | 21 | 0 |
| Integration, UART+SPI (combined firmware, one protocol at a time) | 310 | 305 | 5 | 0 |
| Integration, I2C | 300 | 294 | 6 | 0 |
| Total | 2,750 | 2,656 | 94 | 0 |
Non-conforming outcomes: 0/2,750 (exact 95% interval 0%-0.13%). The 94 REJECTED are 47 OVERLENGTH frames answered NAK-length and 47 TRUNCATED frames that correctly drew no reply.
**Coverage.** Only the BASELINE and BOUNDARY phases are present: VALID, EMPTY, RANDOM (valid frame, random payload length), MAX_LEN, OVERLENGTH, TRUNCATED. About 60% of frames are VALID. BAD_CHECKSUM, BAD_HEADER, BAD_LEN and SEQ_JUMP were not run against a clean DUT. Unique frames: UART 507/620, SPI 621/760, I2C 624/760.
**Verification.** Re-parsing the raw logs reproduced the totals; the UART DUT parser counter (read over SWD) accepted 576 frames, equal to the 576 PASS; repeating a seed reproduced per-sequence results (UART 100/100, SPI 120/120, I2C 120/120); a full UART+SPI re-run (HR, 1,380 tests) reproduced the same PASS/REJECTED counts.
**Reply latency (accepted replies).**
| Protocol | n | median | p95 | p99 | max |
|---|---|---|---|---|---|
| UART | 576 | 4.26 ms | 4.34 ms | 4.41 ms | 4.54 ms |
| SPI | 748 | 1.03 ms | 1.04 ms | 1.04 ms | 1.05 ms |
| I2C | 752 | 1.94 ms | 2.73 ms | 3.52 ms | 3.53 ms |
Dominated by link rate and the staged-reply mechanism, so these characterise the bench, not the DUT's processing time.

## 5. Results (H1, seeded faults)
Faults: F1 overlength frame hangs the DUT; F2 bad-checksum frame stalls 2 s; F3 truncated frame (at least 8 bytes) hangs; F4 DATA with LEN>=16 and payload[0]=0x7E hangs; F5 maximum-length DATA with payload[0]=0xFF resets.
| Fault | UART | I2C |
|---|---|---|
| F1 | 2/2 (95% CI 16%-100%) | 2/2 (16%-100%) |
| F3 | 2/2 (16%-100%) | 2/2 (16%-100%) |
| F2 | 0/2 at 10 s; 3/3 at 30 s (29%-100%) | 0/2 at 10 s; not run at 30 s |
| F4 | 0/5 (0%-52%) | 0/2 (0%-84%) |
| F5 | 0/5 (0%-52%) | 0/2 (0%-84%) |
Detection = heartbeat loss followed by a detected reset and a recovery. Every detected loss was followed by exactly one recovery. F4 and F5 depend on specific payload bytes that the current mutators did not generate in 100-300 frames per run; "not detected" there means "not exercised", so no false-negative rate can be stated. The DUT boot counter increased by the number of detected resets in the first run on each fresh build; the DUT fault counter accumulates across runs and was not used per run. Sample sizes are too small for rate estimates; these are existence results.

## 6. Defects found during bring-up (setup, fixed)
| Defect | Evidence | Fix | Result |
|---|---|---|---|
| False HEARTBEAT_LOSS (unsigned age wrap when an ISR stamp followed the runner's time sample) | reported ages of about 1.27e9 ms | `heartbeat_age_us` | 0 false losses in H0 |
| DUT clock +2.56% (internal RC) | heartbeat 97.5 ms | HSE-bypass/PLL 180 MHz | 99.99-100.00 ms |
| DUT UART dropped about 85% of frames (timestamp read with interrupts masked stepped back about 1 ms at rollover, unsigned `now-last` aborted frames) | parser accepted count far below frames sent | signed/saturating elapsed time, timestamp sampled outside the critical section | known-frame replies 3/20 to 40/40 |
| Same hazard in the SPI model's stale-reply expiry | 22 silent gaps in 200 frames (seed 3235823838) | signed compare | 0 |
| I2C: crossed SDA/SCL wiring, missing pull-ups, latched BUSY flag | preflight bus_error / addr_nack | ESP32 pin config swapped to match wiring, pull-ups, bus recovery and BUSY clearing in the DUT | 760 clean tests |
| UART TX/RX crossed | all 140 UART tests timed out | ESP32 pin config swapped | 140/140 PASS in a check run |

## 7. Threats to validity
- **Construct.** PASS/REJECTED reflect the authors' own expected-reply table; the controller and DUT share a specification and an author. No independent decoder (for example a logic analyzer) audited the classification for these campaigns.
- **Internal.** The setup changed across campaigns: DUT firmware (I2C hardening came after the UART/SPI campaign), ESP32 pin configuration (I2C and UART pins swapped), wiring (SPI chip-select continuity not confirmed in the last wire check; SPI results are from the earlier wiring), and pacing differs by protocol. Cross-protocol comparisons are therefore indicative only.
- **External.** One board, one firmware family, one protocol framing, authored faults; no real-world firmware.
- **Statistical.** Deterministic target and few seeds (six per protocol); repeats add no statistical power; intervals in Section 5 are wide.
- **Coverage.** Clean-DUT coverage stops at the BOUNDARY phase.

## 8. Reproducibility
Software: PlatformIO Core 6.1.19; ESP32 platform espressif32 6.7.0; Nucleo platform ststm32 19.7.1 with framework-arduinoststm32 4.21200.0 and toolchain-gccarmnoneeabi 1.120301.0; Python 3.12.3. Repository: https://github.com/Alwin111/AutoFuzzer. Campaign metadata record the host commit (the campaigns ran on a working tree later committed to `main`).
Commands:
- Clean campaigns: `python3 tools/campaign.py --protocols uart,spi,i2c,integration --id <NEW_ID>` (refuses to overwrite an existing campaign).
- Seeded faults: `python3 tools/fault_campaign.py --protocols uart,i2c --id <NEW_ID>`.
- Consolidated data: `reports/final/complete_campaign_results.csv` and `.json`.
- Tests: `pio test -d firmware/esp32 -e native` (163 passed); `python3 -m pytest tests -q --ignore=tests/vectors` (338 passed).
Wiring and pin configuration are in the README and `firmware/esp32/src/config/pins.h`.

## 9. Conclusions supported by the data
1. The standalone ESP32 testbed drives all three protocols on a real MCU reproducibly, and a clean DUT conforms on the baseline and boundary input classes (0/2,750 non-conforming).
2. The heartbeat/boot-counter oracle detected hang and reset faults F1 and F3 on both UART and I2C, and F2 on UART in longer runs, with one recovery per detected loss.
3. Bring-up exposed timing hazards (timestamp wrap, clock error) whose fixes changed measured behaviour from 3/20 to 40/40 correct replies on UART.
Not supported by the data: detection rates, comparison with other tools, scheduler or mutator benefit, minimisation and replay effectiveness on hardware, generality across targets.
