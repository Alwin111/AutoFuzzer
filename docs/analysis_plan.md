# Analysis plan (derived from §12, §13.1, §19.10, §24, NC-11, NC-15)

Status: plan only. No data exist. Nothing here has been run. Numbers quoted from the spec are design values, not results.

## 1. Principles
1. Raw data are immutable; `tools/analyze.py` writes only to `data/processed/` and prints the commit it ran at. Analysis is deterministic (fixed bootstrap seed; PL-03 hash-identical reruns).
2. Every reported percentage carries numerator, denominator, n, interval method, exclusions, and run IDs (§19.10 closing paragraph). Undefined denominators are `NA`, not 0.
3. No pass threshold on performance numbers: the pass condition is valid measurement and complete accounting (§12, §24.5, SC-9). "100 % reliable" is never stated from a finite sample; use an interval.
4. Evidence state per claim: DESIGNED / COMPILED / HOST_TESTED / LOOPBACK_TESTED / HARDWARE_TESTED / EXPERIMENTALLY_EVALUATED (NC-15).
5. Simulation and legacy data never enter results (§24.3, `results/simulation/` only).
6. Synthetic-fault sensitivity is reported separately from natural DUT faults (§24.6).

## 2. Run validity filter (applied before any statistic)
A run is INVALID (kept, flagged, reason recorded, re-run) if: logger line counter has a gap or `n` non-monotonic; flags not `MEASUREMENT`; `WIRING_CHECK` failed; DUT build/fault number differs from plan; heartbeat ISR overflow; serial disconnect; power out of range; wiring changed mid-run; transport preflight failed; logger exception (§12, §24.4, §19.10). Report invalid-run rate = invalid / all started campaigns, with interval.
The first 3 VALID frames of a run are excluded (warm-up, §12).

## 3. Per-run summaries (from `run.jsonl`)
Counts per class, per outcome, per phase; throughput = valid test cases / elapsed campaign seconds excluding paused time (report active and wall time); reply latency (`lat_us`); heartbeat gaps; recovery times; DIAG deltas; replay and minimise events; controller min free heap and max loop time (SC-9). Independent recomputation script must match `run_end` and analyze.py exactly (PL-02).

## 4. Metrics (§19.10)
| Metric | Definition | Interval |
|---|---|---|
| Trigger rate | injected faults whose trigger executed (DIAG `fcount` delta) / eligible injected-fault trials | Clopper-Pearson 95 % |
| Detection sensitivity | detected triggered faults / triggered faults | Clopper-Pearson 95 % |
| False-positive rate | false fault detections / fault-free opportunities (F0 runs) | Wilson or exact |
| Precision, recall | TP/(TP+FP), TP/(TP+FN) | Wilson |
| Detection latency | detection timestamp - fault-trigger timestamp (analyzer or `t_us`; same clock only) | median, IQR, bootstrap CI (10,000 resamples, fixed seed) |
| Reply conformance | conforming required-response transactions / transactions requiring a response | Wilson |
| Replay reproducibility | reproductions / replay attempts, cold and warm separately | Clopper-Pearson |
| Minimisation ratio | min_bytes / original_bytes, only successfully minimised cases | median + bootstrap CI |
| Invalid-run rate | invalid / started | Wilson |
Time-to-trigger and time-to-detection: Kaplan-Meier with runs without trigger censored at 60 s; log-rank only if assumptions stated.

## 5. Confusion table (SC-5)
Ground truth = DIAG `fcount`/`fseq`. Rows: trigger executed yes/no; columns: oracle event yes/no. An untriggered trial is reported separately and is NOT a miss. Every trigger without an oracle event is a MISS with a root-cause category (e.g. heartbeat-only blind spot, DIAG unavailable, timing, transport). F0: every false event root-caused. Outcome classes expected silence vs transport fault vs parser timeout vs application nonconformance vs heartbeat loss vs reset are separate (NC-11).

## 6. Experiment-specific analysis
- EV-01: per cell x fault, 30 seeds (`seed_k = 0xC0DEC0DE + 977k`), trigger rate, detection sensitivity, time-to-trigger/detect, replay classes, minimisation, recovery. Clopper-Pearson intervals; n stated.
- EV-02 baseline false-event rate with interval; EV-03 every event triaged.
- EV-04 determinism: sha256 of TX byte streams across 10 repeats identical; replay byte-for-byte equal on the wire (analyzer decode).
- EV-05 oracle quality: labelled trial set, confusion matrix, documented blind spots.
- EV-06 Uno vs Nucleo UART at 9600: paired exact McNemar; all differences with uncertainty; no generalisation beyond the two boards.
- SC-8: second session after full power cycle and rewiring; frame-stream hashes identical, outcome differences explained.

## 7. Hardware cross-checks
HW-07/PL-04: analyzer-decoded bytes equal logged bytes for 100 % of frames in >= 3 runs per cell; baud/clock/I²C rate/heartbeat period measured; analyzer and controller clocks are not synchronised, use first TX start as anchor; cross-device latency from analyzer timestamps only. Voltages reported only as static DMM readings; no rise-time, overshoot or SPI > f_s/4 claims (§10.4). Max SPI clock = floor(f_s/4) in {1,2,4} MHz once f_s is verified (HW-14).

## 8. Outputs
`data/processed/*.csv`, `confusion_*.csv`, figures (detection bars with intervals, KM curves, latency histograms), table files under `results/tables/`; each output records the script commit and input run IDs. Report limitations: black-box stimulus/monitor only, no code coverage, synthetic faults, two boards, small n.

## 9. Open points (ASK lead)
- PRNG version conflict (DL-003 item 9) must be resolved before any seed-based comparison is archived.
- Whether trigger rate uses DIAG-polled `fcount` only (poll interval K=50 frames) -> trigger time resolution is limited; time-to-trigger is bounded by the poll interval. Document in the analysis.
