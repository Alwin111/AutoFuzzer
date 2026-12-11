# Weaknesses that could lead to rejection, and how to address each

| # | Weakness (evidence) | Why a reviewer will object | Fix |
|---|---|---|---|
| 1 | No baseline or comparison to any existing tool or simple alternative | "Compared with what?" is the first question for any tool paper | E3: valid-only, uniform-random-bytes, no-phase scheduler, and a PC-side fuzzer (for example a generic serial/protocol fuzzing library) through a USB adapter on the same DUT and faults; report time-to-detection |
| 2 | Fault-free campaign only in BASELINE and BOUNDARY phases (about 40-60 s per protocol, ~60% VALID frames) | Reads as conformance testing, not fuzzing; "0 failures in 2,750 tests" is weak evidence | E1: full-length runs through all phases and FREEFORM, at least 10 seeds, per-phase tables |
| 3 | Detection evidence thin: 2-3 runs per fault cell; F4 and F5 never triggered; F2 length-dependent | Cannot estimate detection rate or compare techniques | E2: at least 10 seeds per cell, 60-120 s runs, time-to-detection with confidence intervals; add a payload-prefix mutator or report the gap as a finding |
| 4 | Circular evaluation: same authors wrote the DUT, its faults, the oracle and the fuzzer | Seeded faults may match the mutator's design; the oracle shares the DUT's spec | Add a second DUT written or taken from elsewhere (open-source parser), faults chosen blind (for example by another person), and an independent observer (logic analyzer on the bus and heartbeat pin) |
| 5 | Single target board and one firmware family | Generality claim unsupported | E7: second target (different MCU or a real firmware parser) |
| 6 | PASS/REJECTED labelling is the controller's own expectation (EXPECTED_SILENCE counted as REJECTED) | "ACK is not success, silence is not rejection" - classification may hide wrong behaviour | Report the raw outcome vocabulary alongside; sample-audit rows against raw bytes with an independent decoder (logic analyzer) |
| 7 | Communication error vs firmware crash separation not demonstrated statistically | Core claim of the oracle | E6: long clean control (false alarms), plus deliberate cable-disconnect and noise tests to show comm error is distinguished from DUT hang |
| 8 | Hardware state not constant: ESP32 pin config swapped for I2C and UART mid-campaign; SPI on earlier wiring; SPI chip-select continuity unconfirmed; I2C needs external pull-ups | Reproducibility and validity of cross-protocol comparison | Freeze a verified wiring, re-run all three protocols in one session, publish the wiring and pin config |
| 9 | Replay and minimisation not validated on hardware | Listed as contributions but unevidenced | E4 |
| 10 | Recovery depends on the DUT's own watchdog; no ESP32-controlled reset line | A reviewer will ask how a real DUT without a watchdog is recovered | Add a DUT reset wire (config already defines DUT_RST=33) and test; or state the limitation |
| 11 | Throughput numbers are pacing settings, not capability | Unsupported performance claims | Measure maximum sustainable rate with pacing removed, per protocol; report as measured |
| 12 | Only 6 distinct seeds per protocol; deterministic DUT gives identical results for repeats | Repeats do not add statistical power | Use many seeds and report across-seed variability, not repeat counts |
| 13 | Earlier submitted paper contains unverifiable or simulated material (41 archived reports "28 PASS / 13 FAIL", simulator data) | Mixing origins is an integrity risk | Keep simulation in a clearly labelled section; drop unverifiable reports |
| 14 | Novelty is incremental | Novelty review | Reposition as an integrated testbed and an experience/evaluation paper; do not claim a new algorithm |
| 15 | Related work missing (embedded fuzzing: emulation/rehosting, greybox AFL-style, network/serial protocol fuzzers, hardware-in-the-loop) | Reviewers expect positioning | Write related work from sources you have actually read; I have not supplied citations |

## Likely reviewer comments (blunt)
- "The headline result is zero failures. What does the tool find?"
- "The seeded faults are simple and written by the authors; of five faults, two were never triggered."
- "No comparison, no ablation, one board."
- "Why not run a PC fuzzer over USB-UART?" (answer needs an experiment, not an argument)
