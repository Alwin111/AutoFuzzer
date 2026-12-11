# Regression results (run after the final fix)

| Suite | Result |
|---|---|
| ESP32 native unit tests (`pio test -d firmware/esp32 -e native`) | 163 / 163 passed (includes 2 new tests: heartbeat edge newer than now; DUT clock step-back mid-frame) |
| Python host/model tests (`pytest tests --ignore=tests/vectors`) | 338 / 338 passed (after the schema `$id` fix below) |
| Golden vector header (`gen_golden_header.py --check`) | up to date |
| Host SPI slave model | 73 checks, 0 failed (run when the stale-expiry fix was made) |
| Nucleo builds nucleo_uart / nucleo_spi / nucleo_i2c / nucleo_all | built and flashed by the campaign driver (see `*/flash_nucleo_*.log`) |

## Regression found and fixed during this step
After the campaign, the Python suite showed 58 failures (all `jsonschema` `RefResolutionError`: `autofuzzer/autofuzzer/run.schema.json`).
Cause: `schemas/run.schema.json` and `failure.schema.json` used a relative `$id` (`autofuzzer/...`); the installed jsonschema 4.10.3 resolves `#/definitions/..` refs against it wrongly. I do not know why this passed earlier (no VCS here; `run.schema.json` has a modification time of 13:45 today, so an earlier edit of mine is possible but unconfirmed).
Fix: absolute-form `$id` (`https://autofuzzer.invalid/schemas/<name>.schema.json`). Result: 338/338. The campaign JSONL itself was not affected (the logger/schema check is separate from the campaign driver's own accounting).

## Hardware before/after
| Item | Before | After |
|---|---|---|
| Heartbeat period | 97.5 ms (HSI +2.56%) | 99.99-100.00 ms (HSE/PLL) |
| False HEARTBEAT_LOSS (age 1271310319 ms) | seen | 0 in 1690 tests |
| UART known-frame replies | 3/20 | 40/40; campaign 576 accepted by DUT parser = 576 PASS |
| SPI SILENT_GAP (seed 3235823838, 200 pkts) | 22 | 0 |
