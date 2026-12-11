# AutoFuzzer hardware campaign - consolidated report (2026-12-11)

All numbers below are HARDWARE tests: ESP32-D0WD-V3 controller, NUCLEO-F446RE target (3.3 V, common GND), real UART/SPI/I2C traffic. No simulation results are included. Source data: `final/complete_campaign_results.{csv,json}` (every test, with source campaign and seed). Raw controller logs: `campaigns/<ID>/raw/*.jsonl`.

## 1. Totals (2,750 valid tests, 0 failures)
| Group | Source campaign | Tests | PASS | REJECTED | Other |
|---|---|---|---|---|---|
| UART 9600 8N1 | CAMP-20261211T114824Z | 620 | 576 | 44 | 0 |
| SPI 100 kHz mode 0 | CAMP-20261211T114824Z | 760 | 742 | 18 | 0 |
| Integration (UART+SPI alternating, combined firmware) | CAMP-20261211T114824Z | 310 | 305 | 5 | 0 |
| I2C 100 kHz addr 0x10 | CAMP-I2C-20261211T145416Z | 760 | 739 | 21 | 0 |
| Integration (I2C runs, combined firmware) | CAMP-INT-20261211T150244Z (int_i2c_* only) | 300 | 294 | 6 | 0 |
| **Total** | | **2,750** | **2,656** | **94** | **0** |
Target of 500-1,000 met. Per-protocol target (~300 each + ~100 combined) exceeded for UART, SPI and I2C. REJECTED = invalid input correctly refused/ignored; no TIMEOUT, COMMUNICATION ERROR, TARGET RESET, CONFIRMED HANG, UNEXPECTED RESPONSE or UNCONFIRMED result in the valid set, and no heartbeat loss.

## 2. Input mix (important for interpretation)
About 60% of tests are VALID frames (baseline and mutations that stay valid). Classes: UART VALID 331 / EMPTY 85 / MAX_LEN 100 / TRUNCATED 20 / OVERLENGTH 24 / RANDOM 60; SPI VALID 525 / EMPTY 91 / MAX_LEN 46 / TRUNCATED 12 / OVERLENGTH 6 / RANDOM 80; I2C VALID 514 / EMPTY 99 / MAX_LEN 46 / TRUNCATED 8 / OVERLENGTH 13 / RANDOM 80 (integration adds 610 more). The CSV `test_class` column is authoritative; this report does not claim any class (for example corrupted-CRC) beyond those listed.

## 3. Verification
- Raw JSONL re-parsed independently: tx and outcome counts equal CSV counts for every campaign.
- UART: the Nucleo parser counter, read over SWD (independent of the controller), accepted 576 frames = 576 PASS.
- Reproducibility: same seed run twice gives identical per-sequence results: UART 100/100, SPI 120/120, I2C 120/120. A second full UART+SPI campaign (CAMP-20261211T122404Z, 1,380 tests) reproduced the same PASS/REJECTED counts (1,318/62).
- Heartbeat: 100 ms period (99.99-100.00 ms) at every run start.

## 4. Defects found by the bench setup and fixed (evidence in debugging notes)
1. False HEARTBEAT_LOSS: unsigned wrap when the ISR stamped an edge after the runner sampled time (age 1,271,310,319 ms). Fixed (`heartbeat_age_us`); 0 false losses in 2,750 tests.
2. DUT clock +2.56% (HSI): heartbeat 97.5 ms. Fixed with HSE/PLL 180 MHz.
3. UART DUT dropped ~85% of frames: `micros()` stepped back ~1 ms at SysTick rollover and an unsigned `now-last` aborted frames. Known-frame replies 3/20 -> 40/40.
4. Same hazard in the SPI slave stale-expiry: SILENT_GAP 22 -> 0 on seed 3235823838.
5. I2C bring-up: SDA/SCL crossed in wiring (fixed by swapping ESP32 config), missing pull-ups, latched BUSY flag after bus idle (peripheral reset + bus recovery added to DUT firmware).
6. UART TX/RX crossed (fixed in ESP32 config).
7. Schema `$id` regression (58 Python test failures) fixed; Python 338/338, ESP32 native 163/163.
Regression: see `campaigns/CAMP-20261211T114824Z/debugging/regression_results.md`.

## 5. Limitations (state these in any publication)
- **Mutation phases reached.** The controller runs in phases. The 2,750 fault-free tests contain only the BASELINE and BOUNDARY phases (classes VALID, EMPTY, RANDOM, MAX_LEN, OVERLENGTH, TRUNCATED). The later mutation classes (BAD_CHECKSUM, BAD_HEADER, BAD_LEN, SEQ_JUMP) were only reached in the 30 s seeded-fault UART runs (CAMP-FAULT-20261211T161352Z: 66 BAD_CHECKSUM, 28 BAD_HEADER, 21 BAD_LEN, 9 SEQ_JUMP frames in three F2 runs). The fault-free runs were too short (4-10 s) to get there. So the NAK-CRC path and the later mutations have no fault-free (clean DUT) result on any protocol.
- In the 2,750 fault-free tests there were no failures. Recovery was exercised on hardware only in the seeded-fault runs of section 6; replay-by-seed and minimisation were not exercised on hardware.
- Pin wiring differs between campaigns (UART/SPI/first-integration: original ESP32 config; I2C and later: SDA/SCL swapped, and UART TX/RX swapped, in the ESP32 pin config). SPI chip select was later found disconnected, so SPI was not re-verified after rewiring; SPI results are from the earlier wiring.
- No single run exercised UART+SPI+I2C simultaneously; the combined firmware was driven one protocol at a time.
- Fixed seeds; one DUT firmware; one board pair. Results show consistency and conformance to the expected-reply oracle, not general robustness.
- Automated start-up gate (SWD chip id, wire check, heartbeat, per-protocol PREFLIGHT, DUT counters) replaced the manual confirmation step by instruction; no human photo/DMM record for these campaigns.
- Excluded from the totals: CAMP-INT-20261211T150244Z UART and SPI runs (loose wires: 205 TIMEOUT / 0 tests), CAMP-UARTCHK-* and CAMP-SPICHK-* wiring checks, CAMP-I2C-*T122001Z/125243Z (0 tests, blocked by hardware).

## 6. Seeded-fault detection (HARDWARE; added after section 1-5)
Driver: `tools/fault_campaign.py`. Nucleo DUT built with seeded fault F1-F5 and `-DDUT_WDT=1` (IWDG ~1 s so a hang ends in a watchdog reset); seeded fuzz runs through the ESP32 controller. Campaigns: CAMP-FAULT-20261211T160144Z (UART and I2C, F1-F5, 2 seeds x 10 s) and CAMP-FAULT-20261211T161352Z (UART, F2/F4/F5, 3 new seeds x 30 s). Raw logs in each `raw/`, summary in `faults/fault_results.json`. These tests are separate from, and not included in, the 2,750 fault-free tests.

| Fault (seeded in DUT) | UART | I2C |
|---|---|---|
| F1 overlength frame -> hang | DETECTED in 2/2 runs (heartbeat loss, reset detected, recovery; 3 and 3 events) | DETECTED 2/2 (2 and 4 events) |
| F3 truncated frame -> hang | DETECTED 2/2 (3 and 2 events) | DETECTED 2/2 (4 and 3 events) |
| F2 bad CRC -> 2 s stall | not detected in 2 x 10 s runs; DETECTED in 3/3 x 30 s runs (9, 10, 11 liveness losses, each followed by recovery) | not detected in 2 x 10 s (not re-run longer) |
| F4 DATA len>=16 with payload[0]==0x7E -> hang | NOT detected: 0 events in 5 runs | NOT detected: 0 events in 2 runs |
| F5 max-length DATA with payload[0]==0xFF -> reset | NOT detected: 0 events in 5 runs | NOT detected: 0 events in 2 runs |

Interpretation, kept strictly to the evidence:
- The controller detected hangs/resets by heartbeat loss, then reported RESET_DETECTED and a recovery after the watchdog reset, with no repeated blind resets (recovery count equals loss count in every run). SILENT_GAP outcomes accompany the loss windows.
- DUT-side evidence agrees on resets: the DUT boot counter increments by the number of detected resets in the first run on a freshly flashed build (for example UART F1, first run: boot 4 = 1 + 3 resets). The DUT fault counter is cumulative across runs on the same build, so it exceeds the per-run controller count in later runs; it was not used as a per-run check.
- F4 and F5 require specific payload content (first byte 0x7E with length >= 16; first byte 0xFF at maximum length). The current mutation engine did not produce them in the budget used (about 100-300 frames per run). This is a coverage finding about the fuzzer, not evidence that those faults are harmless. Reaching them needs either more runs or a mutator that targets payload prefix bytes.
- F2 depended on run length: the bad-CRC case occurs rarely, so 10 s runs missed it while 30 s runs found it.
- Not verified here: replay of each detection by seed and automatic minimisation on hardware (the minimiser is host-tested only). The liveness_loss / recovery lists in `fault_results.json` hold at most the first 3 events per run; the counts in this table come from the controller's event stream (raw logs).
