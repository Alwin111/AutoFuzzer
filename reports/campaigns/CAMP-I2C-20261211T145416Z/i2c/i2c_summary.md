# I2C summary (CAMP-I2C-20261211T145416Z)

Evidence: **HARDWARE** - real exchanges between the ESP32 controller and the NUCLEO-F446RE target, not a simulation.

Tests executed: **760** over 7 runs.

| result | count |
|---|---|
| PASS | 739 |
| REJECTED | 21 |

| run | mode | seed | dur s | completed | tests | verdict | DUT boots seen | liveness losses |
|---|---|---|---|---|---|---|---|---|
| valid_a | valid_only | 3235823838 | 6 | True | 120 | COMPLETED | [1] | 0 |
| fuzz_a | fuzz | 3235825792 | 6 | True | 120 | COMPLETED | [1] | 0 |
| fuzz_b | fuzz | 3235826769 | 6 | True | 120 | COMPLETED | [1] | 0 |
| fuzz_c | fuzz | 3235827746 | 6 | True | 120 | COMPLETED | [1] | 0 |
| random_a | random_bytes | 3235828723 | 4 | True | 80 | COMPLETED | [1] | 0 |
| valid_b | valid_only | 3235824815 | 4 | True | 80 | COMPLETED | [1] | 0 |
| repeat_fuzz_a | fuzz | 3235825792 | 6 | True | 120 | COMPLETED | [1] | 0 |

Preflight: `{"n": 3, "t_us": 2849559, "ev": "cli_resp", "cmd": "PREFLIGHT", "ok": true, "if": "i2c", "begin": "ok", "addr_ack": true, "diag_reply": true, "note": "address probe = DIAG write endTransmission()==0 (addr_ack); no reply does not prove DUT application alive"}`

Heartbeat before each run (ESP32 GPIO26, edges in 1.5 s): [('valid_a', 15), ('fuzz_a', 15), ('fuzz_b', 15), ('fuzz_c', 15), ('random_a', 15), ('valid_b', 15), ('repeat_fuzz_a', 15)]
