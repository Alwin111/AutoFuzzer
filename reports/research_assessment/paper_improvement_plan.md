# Paper improvement plan

Compared against: `legacy/research_validation/paper/submitted_paper.txt` (ICITIIT'27 submission, UART-only, Arduino/UART-era), `paper_audit.md`, `claim_evidence_matrix.csv`, and the new hardware campaigns. Old and new results must stay labelled by origin.

## Claim review
| Old claim | New evidence | Action |
|---|---|---|
| UART-only platform (title and abstract) | UART, SPI and I2C now run on hardware, with caveats (SPI chip-select unconfirmed, I2C needs pull-ups, pin config swapped for I2C and UART) | Retitle/rescope to multi-protocol only if E1-E3 cover all three; otherwise keep UART primary and present SPI/I2C as extended |
| "SPI and I2C are stubs / not validated" | Now exercised: 760 and 760 fault-free hardware tests | Update; state limits (SPI wiring, I2C pull-ups) |
| "No quantitative performance measurements" | Latency percentiles, throughput as configured pacing | Strengthen with measured max rate (E8); do not present pacing as capability |
| "No seeded-fault sensitivity" | Preliminary: F1 and F3 detected; F2 length-dependent; F4 and F5 not triggered | Report honestly with intervals; do not write "detects all seeded faults" |
| "No baselines or repeated trials" | Repeated seeds are identical; no baselines yet | Remove the limitation only after E3 |
| "41 archived reports (28 PASS / 13 FAIL), unverifiable" | Those reports were removed from the repository | Drop from the paper |
| "Single captured UART run: 258 packets, 0 ACK, 14 NACK, 75/100" | Old target and setup; not comparable | Remove, or label as an earlier prototype run on a different target |
| Simulated results (~200 trials F0-F4) | Simulator only | Keep, if at all, as a clearly labelled "simulation" subsection; never in the same table as hardware |
| Heartbeat on GPIO25 | Code and bench use GPIO26 | Fix the paper |
| 7 primary mutation classes | 10 classes in firmware; hardware fault-free runs use 6, fault runs use 10 | State which classes were exercised in which experiment |
| 0-100 robustness score | Not used in the hardware campaigns (outcome taxonomy used instead) | Either drop the score or present it as legacy; do not mix with the taxonomy |
| Verdict "PASS/FAIL/INCONCLUSIVE", DEMO mode auto-pass | Hardware campaign classifies each test (PASS, REJECTED, TIMEOUT, TARGET RESET, ...) | Rewrite the verdict section around the taxonomy; remove DEMO mode from any result |

## Sections to rewrite
Abstract, contributions, system design (controller/DUT split, shared parser, per-protocol front ends, oracle taxonomy), experimental setup (boards, pins, protocol parameters, how phases and seeds work, evidence classes), evaluation (see below), threats to validity, and conclusion. Reframe the contribution as an integrated testbed plus evaluation and lessons, not a new algorithm.

## Proposed structure
1. Introduction and threat model.
2. Related work (to be written from sources you have read: embedded fuzzing via emulation/rehosting, greybox fuzzers, serial/network protocol fuzzers, hardware-in-the-loop testing).
3. System design (controller, target, frame, mutation classes, phase scheduler, oracle, replay, minimiser).
4. Experimental methodology (evidence classes, seeds, pacing, gating, what is and is not measured).
5. Results: 5.1 clean-DUT conformance (E1 results; the 2,750 existing tests can be an appendix), 5.2 seeded-fault detection matrix (E2), 5.3 baselines/ablations (E3), 5.4 replay/minimisation/recovery (E4, E5), 5.5 controls (E6).
6. Bring-up lessons (the timestamp-wrap, clock and wiring findings, with before/after numbers).
7. Threats to validity and limitations.
8. Conclusion and future work.

## Tables and figures to add
- Evidence-class table (hardware / simulation / seeded / natural).
- Phase schedule table (weights per phase) and per-phase test counts.
- Per-protocol parameter table (max payload, frame terminator, reply mechanism, pacing).
- Detection matrix with intervals and time-to-detection (heatmap or table).
- Baseline/ablation bar chart.
- Latency CDFs per protocol.
- Bring-up defect table (symptom, root cause, evidence, fix, result).
- Wiring diagram and photo (already in `docs/images` for earlier setups; add the NUCLEO version).

## Related work
Not supplied. I have not verified any citation and will not invent them. Positioning to cover: emulation/rehosting-based embedded fuzzing; greybox mutation fuzzers; protocol/serial fuzzing frameworks; hardware-in-the-loop and logic-analyzer-based testing. The earlier paper cites a classic fuzzing paper and surveys as [1]-[3]; verify those before reuse.

## Order of work
1. Freeze and verify the wiring (including SPI chip-select) and pin config; re-run wire check and preflights.
2. E1, E2, E6 (automated, unattended).
3. E3 and E4.
4. Write sections 3, 4, 6 now (they will not change); draft 5 after the data.
5. Related work and threats to validity last.
6. Final consistency pass: every number in the text must come from a file under `reports/` or a result file produced by `tools/`.

## What can be written today without risk
System design, methodology and evidence classes, per-protocol accept/reject documents (`docs/results/`), bring-up lessons, and the preliminary results with explicit limitations.
