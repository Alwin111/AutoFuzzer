# UART summary (CAMP-20261211T114824Z)

Evidence: **HARDWARE** - real exchanges between the ESP32 controller and the NUCLEO-F446RE target, not a simulation.

Tests executed: **620** over 7 runs.

| result | count |
|---|---|
| PASS | 576 |
| REJECTED | 44 |

| run | mode | seed | dur s | completed | tests | verdict | DUT boots seen | liveness losses |
|---|---|---|---|---|---|---|---|---|
| valid_a | valid_only | 3235823838 | 10 | True | 100 | COMPLETED | [1] | 0 |
| fuzz_a | fuzz | 3235825792 | 10 | True | 100 | COMPLETED | [1] | 0 |
| fuzz_b | fuzz | 3235826769 | 10 | True | 100 | COMPLETED | [1] | 0 |
| fuzz_c | fuzz | 3235827746 | 10 | True | 100 | COMPLETED | [1] | 0 |
| random_a | random_bytes | 3235828723 | 6 | True | 60 | COMPLETED | [1] | 0 |
| valid_b | valid_only | 3235824815 | 6 | True | 60 | COMPLETED | [1] | 0 |
| repeat_fuzz_a | fuzz | 3235825792 | 10 | True | 100 | COMPLETED | [1] | 0 |

Preflight: `{"n": 3, "t_us": 2866475, "ev": "cli_resp", "cmd": "PREFLIGHT", "ok": true, "if": "uart", "begin": "ok", "diag_reply": false, "rx_bytes": 0, "loop_free": true, "note": "UART has no passive probe; no reply does not prove DUT absent, use heartbeat/DIAG evidence"}`

Heartbeat before each run (ESP32 GPIO26, edges in 1.5 s): [('valid_a', 15), ('fuzz_a', 15), ('fuzz_b', 15), ('fuzz_c', 15), ('random_a', 15), ('valid_b', 15), ('repeat_fuzz_a', 15)]

Independent DUT-side check (read over SWD, not from the controller): Nucleo parser accepted **576** frames, timeouts +20, discards +24 during the campaign.
