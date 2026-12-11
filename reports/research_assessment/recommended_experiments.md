# Recommended experiments (prioritised; only those that add evidence)

Priority: ESSENTIAL (E1-E4, E6) before a serious submission; STRONG (E5, E7); OPTIONAL (E8-E9).

## E1 Full-length clean-DUT campaigns through all phases (ESSENTIAL)
60-120 s per run (covers BASELINE...RANDOM and FREEFORM), at least 10 distinct seeds per protocol, one frozen wiring, all three protocols in one session. Report per-phase test counts, outcome distribution and any non-conforming results. Cost: about 1 h of unattended runs. Value: removes weakness 2 and gives bad-checksum, bad-header, bad-length and sequence-jump results on a clean DUT.

## E2 Seeded-fault detection matrix (ESSENTIAL)
F1-F5 x UART, SPI, I2C x at least 10 seeds x 60-120 s (DUT with IWDG). Metrics: detection rate with Clopper-Pearson intervals, frames and seconds to first detection, recovery success and time. Also run each fault's known trigger manually (the controller's TX command) to establish ground truth for false negatives. Add a payload-prefix mutator (or document F4/F5 as an unreached class). Cost: a few hours, automated. Value: this is the paper's main result.

## E3 Baselines and ablations (ESSENTIAL)
Same faults, same seeds, same time budget:
- valid-only (existing mode); uniform random bytes (existing mode); frame-aware random without phases;
- phase scheduler vs uniform class weights vs adaptive weights (scheduler ablation);
- mutation-class ablation (leave one class out) to see which class finds which fault;
- optional but valuable: a conventional PC-side tool through a USB-UART/SPI/I2C adapter on the same DUT.
Metric: detection rate and time-to-detection. Value: answers "compared with what", and tests the scheduling claim.

## E4 Replay and minimisation on hardware (ESSENTIAL if claimed)
For every detected fault: replay the failing sequence R times (cold and warm), report determinism class; run the minimiser and compare the minimised input to the known minimal trigger (for example F1: LEN above the maximum; F4: LEN>=16 and payload[0]==0x7E). Report probes needed and minimisation ratio. If this is not done, remove replay/minimisation from the contribution list.

## E5 Recovery experiments (STRONG)
IWDG on vs off vs an ESP32-driven reset line (DUT_RST); recovery success rate and time over at least 30 events; check no repeated blind resets.

## E6 Controls for false positives and negatives (ESSENTIAL)
- Long clean run (1 h or more) per protocol: count false heartbeat losses and timeouts.
- Fault-free DUT with deliberate bus disturbance (cable disconnect, noise, clock stretch on I2C) to show communication error is separated from DUT hang.
- Independent observation: a logic analyzer on the bus and heartbeat pin on a sample of runs, decoded independently, to audit controller classification (the repository already has a logic-analyzer decode tool).

## E7 A second, independent target (STRONG)
At least one more DUT: a different board, or a real open-source length-prefixed protocol parser (for example a small RTU/framing parser ported to the STM32), with faults chosen blind. This addresses generality and circularity more than any other single experiment.

## E8 Resource and throughput measurements (OPTIONAL)
ESP32 flash/RAM from the build size report; maximum sustainable test rate with pacing removed; per-protocol latency (already available). Low cost, supports a short "overheads" paragraph.

## E9 Power consumption (OPTIONAL)
Only useful if the paper argues energy-constrained or field use. Otherwise skip.

## Not recommended
More fault-free tests of the same kind (adds count, not evidence); additional repeats of the same seed.
