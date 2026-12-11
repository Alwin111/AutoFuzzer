# Experimental evaluation (verified against raw logs)

## Evidence classes (never merge these)
| Class | Source | Count |
|---|---|---|
| HARDWARE, fault-free (clean DUT, F0) | CAMP-20261211T114824Z (UART, SPI, integration UART+SPI), CAMP-I2C-20261211T145416Z, CAMP-INT-20261211T150244Z (I2C runs only) | 2,750 tests, 0 failures |
| HARDWARE, seeded faults F1-F5 | CAMP-FAULT-20261211T160144Z, CAMP-FAULT-20261211T161352Z | 29 runs (UART F1-F5 x 2 seeds + F2/F4/F5 x 3 seeds; I2C F1-F5 x 2 seeds), not counted in the 2,750 |
| HARDWARE, replication | CAMP-20261211T122404Z (UART+SPI re-run) | 1,380 tests, same counts as the first run |
| SIMULATION | `legacy/research_validation/simulation` (old, deterministic fault-injection simulator, ~200 trials) | not hardware; keep in a separate section |
| Naturally occurring failures in the target | none | 0 |
| Natural defects of the setup (fixed) | false heartbeat loss, DUT clock +2.56%, UART/SPI timestamp-wrap frame drops, I2C bring-up | documented; not target bugs |

## Counts and distribution
UART 620, SPI 760, I2C 760, integration 610 (310 UART+SPI, 300 I2C). Target 500-1,000 per campaign is exceeded, but see below: the count is the wrong measure.

Real execution time: tests are paced by a fixed inter-test interval (UART 100 ms, SPI and I2C 50 ms), so throughput is a configuration (10 and 20 tests/s), not a measured capability. Each fault-free protocol campaign is about 40-60 s of fuzzing in total.

Distinct inputs: UART 507 unique frames of 620; SPI 621 of 760; I2C 624 of 760 (repeat run and baseline repeats account for the rest). Only 6 distinct seeds per protocol.

## Mutation coverage
Fault-free runs: VALID, EMPTY, RANDOM (random payload length, valid frame), MAX_LEN, OVERLENGTH, TRUNCATED only. Roughly 60% of frames are VALID. Not covered with a clean DUT: BAD_CHECKSUM, BAD_HEADER, BAD_LEN, SEQ_JUMP (phase windows 15 s and later). They appear only in the 30 s seeded-fault UART runs (66 BAD_CHECKSUM, 28 BAD_HEADER, 21 BAD_LEN, 9 SEQ_JUMP frames across three F2 runs).

## Reply latency (controller-measured, accepted replies)
| Protocol | n | min | median | p95 | p99 | max |
|---|---|---|---|---|---|---|
| UART | 576 | 4.15 ms | 4.26 ms | 4.34 ms | 4.41 ms | 4.54 ms |
| SPI | 748 | 1.00 ms | 1.03 ms | 1.04 ms | 1.04 ms | 1.05 ms |
| I2C | 752 | 1.09 ms | 1.94 ms | 2.73 ms | 3.52 ms | 3.53 ms |
These are largely determined by the link rate and the model (UART 9600 baud frame time; SPI staged-reply read), so they characterise the bench, not the DUT's processing time.

## Failure detection, false positives, reproducibility
- Clean DUT: 0 timeouts, 0 resets, 0 heartbeat losses in 2,750 tests after the timing fixes. Rule of three: if tests were independent, the 95% upper bound on a per-test false-alarm rate is about 0.11%. Tests are not independent (deterministic DUT, fixed seeds), so state the bound only as indicative. A long clean control run is missing.
- Before the fixes there were false alarms (heartbeat age wrap) and a large false-timeout rate (UART about 85% silent). Report these as defects found, not as results.
- Seeded faults (controller events from raw logs): F1 detected 2/2 (UART), 2/2 (I2C); F3 2/2, 2/2; F2 on UART 0/2 at 10 s, 3/3 at 30 s, I2C 0/2 at 10 s (not re-run longer); F4 0/5 UART, 0/2 I2C; F5 0/5 UART, 0/2 I2C. With these n, Clopper-Pearson 95% intervals are wide (2/2: 16%-100%; 3/3: 29%-100%; 0/5: 0%-52%; 0/2: 0%-84%).
- False negatives cannot be quantified: F4 and F5 were not triggered at all, so "not detected" means "not exercised" rather than "missed".
- Detection method: heartbeat loss plus DIAG boot counter change plus recovery events. The DUT boot counter agrees with the number of detected resets in the first run on a fresh build (for example UART F1: 4 = 1 + 3). The DUT fault counter is cumulative across runs and was not used per run.
- Reproducibility: identical per-sequence results for repeated seeds on all three protocols; a second full UART+SPI campaign reproduced counts exactly.

## Recovery
Every liveness loss in the seeded runs was followed by exactly one recovery (watchdog reset, then heartbeat restored); no blind repeated resets. Recovery time and success rate are not yet summarised statistically. The DUT was built with the IWDG enabled for these runs; without it a hang would not recover (the ESP32 has no reset line to the target).

## Replay and minimisation
No hardware results. Host-tested and simulation-only. Same-seed re-runs show determinism of the input stream, which is a prerequisite, not a replay result.

## UART vs I2C vs SPI vs combined
Not a like-for-like comparison: different maximum payloads (32, 32, 16 bytes), different frame terminators, different reply mechanisms, different tests/s, SPI on earlier wiring, ESP32 pin config differs between campaigns. A comparison table is possible only with those caveats. "Combined" is one-protocol-at-a-time on the combined firmware (no simultaneous traffic).

## Statistical meaningfulness
500-1,000 tests are not sufficient evidence for fuzzing effectiveness. The convention is detection rate and time-to-detection across many seeds and repeated trials, with confidence intervals, per fault and per technique. The current data supports "the setup runs reproducibly and conforms" and "F1 and F3 are detected reliably in small samples", nothing stronger.

## Missing baselines, ablations, controls
No baseline of any kind (valid-only, uniform-random, off-the-shelf fuzzer); no scheduler or mutator ablation; no clean-DUT long control; no second target; no independent oracle (controller expectation and DUT implementation share one author and one spec). See `recommended_experiments.md`.
