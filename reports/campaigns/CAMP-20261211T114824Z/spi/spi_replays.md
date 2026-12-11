# SPI replays (CAMP-20261211T114824Z)

Replay = re-run the same seed (deterministic PRNG, so the same frames are re-sent) and compare per-sequence results.

No failing runs, so nothing was replayed.

Reproducibility (same seed run twice, `fuzz_a` vs `repeat_fuzz_a`): 120/120 sequence results identical.
