# Publication readiness: AutoFuzzer (assessment of 2026-12-11)

Basis: raw JSONL logs, the consolidated CSV (re-parsed, counts match the raw logs), the ESP32 and Nucleo source, the debugging notes, and the earlier submitted paper (`legacy/research_validation/paper/`). I did not change source code or results. Citations are not supplied; related-work names below are for you to verify before citing.

## Verdict: CONDITIONALLY READY to start writing; NOT READY to submit as it stands, and NOT READY for a journal.

## The seven questions
1. **Is AutoFuzzer currently a credible research contribution?** As an engineering artefact, yes: a working, low-cost, standalone ESP32 hardware-in-the-loop controller that drives UART, SPI and I2C against a real MCU, with deterministic seeded replay, a heartbeat/DIAG liveness oracle and an outcome taxonomy. As a research contribution it is modest. Individual pieces (phase-weighted generation, delta-debugging minimiser, watchdog-style liveness checks) are standard techniques. The defensible claim is an integrated, reproducible, low-cost testbed plus an empirical evaluation, not a new fuzzing algorithm.
2. **Can the current results support a paper?** Only a limited one. 2,750 fault-free hardware tests with 0 failures show the DUT conforms to the protocol on the classes sent; they do not show the fuzzer finds bugs. The only detection evidence is the seeded-fault runs: F1 and F3 detected on UART and I2C, F2 detected on UART only with 30 s runs, F4 and F5 never triggered, and each cell has 2-3 runs.
3. **Realistic publication level:** a student research paper, a workshop paper, a poster, or a regional/mid-tier conference (the earlier UART-only version was prepared for ICITIIT'27). Not a top security venue (USENIX Security, CCS, NDSS, S&P) and not an IEEE journal without the experiments in `recommended_experiments.md`. I cannot predict acceptance.
4. **Three biggest weaknesses:**
   - (a) The fault-free campaign is shallow: all 2,750 tests are in the BASELINE and BOUNDARY phases (phase windows are 5 s each; runs were 4-10 s). Bad-checksum, bad-header, bad-length, sequence-jump and free-form mutation were never run against a clean DUT. Each protocol saw about 40 s of fuzzing in total.
   - (b) No baseline or ablation: nothing shows that the scheduler, the mutator or the minimiser beat a trivial alternative, and the seeded-fault results are small-n and author-designed (the same authors wrote the DUT, the faults, the oracle and the fuzzer, so the evaluation is partly circular).
   - (c) Single target, single board, single firmware family, and incomplete hardware state: SPI chip-select continuity was not confirmed in the last wire check, wiring differs between campaigns (ESP32 pin config swapped for I2C and UART), and recovery/replay/minimisation have no hardware results.
5. **Essential experiments:** full-length multi-seed campaigns through all phases (E1); a fault-detection matrix with at least 10 seeds per cell and time-to-detection (E2); baselines and ablations (E3); hardware replay and minimisation with ground truth (E4); a long clean-DUT control for false positives (E6). See `recommended_experiments.md`.
6. **What makes it substantially stronger:** a second, independent target (ideally a real open-source parser, not an author-written one); an ablation showing the phase scheduler and mutation classes matter; replay/minimisation validated on hardware; honest per-phase and per-fault statistics with confidence intervals.
7. **Is the evidence sufficient to begin writing?** Yes for drafting the system, methodology, bring-up findings and a preliminary evaluation, because the structure will not change. No for final claims: the evaluation section should be treated as provisional until E1-E4 and E6 are done.

## Reasoning for CONDITIONALLY READY
- Strengths that survive scrutiny: real hardware; every test is logged with seed and bytes; re-parsing the raw logs reproduced the totals; same-seed repeats gave identical results (UART 100/100, SPI 120/120, I2C 120/120); the UART DUT parser counter (read over SWD, independent of the controller) equals the UART PASS count (576); hardware bring-up exposed real, documented defects (unsigned-timestamp wrap in controller and DUT, clock error) that the paper can present as lessons.
- Why not READY: the headline number (2,750 tests, 0 failures) is the weakest evidence, not the strongest, and a reviewer will read it that way. Detection evidence is thin and uncontrolled. There is no comparison to anything.
- It becomes READY for a workshop/conference submission after E1, E2 and E3 (roughly a few days of bench time, most of it unattended) and a rewritten claim set.

## Things in your brief that do not match the current evidence
- "SPI: configured and connected": SPI MOSI, SCK and MISO pass; chip-select (GPIO5 to PB6) did not pass the last wire check, and SPI results come from the earlier wiring. Re-verify before claiming SPI.
- "Replayed and minimized test cases": none exist from hardware. Replay and minimisation are host-tested and simulator-tested only.
- "Failure records / naturally occurring failures": none. All failures observed are seeded faults. One class of natural failures exists: the bring-up defects (false heartbeat loss, DUT frame drops), which were fixed before the campaign and are evidence of setup bugs, not of target bugs.
