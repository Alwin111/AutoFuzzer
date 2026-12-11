# I2C summary (CAMP-20261211T114824Z)

**BLOCKED BY HARDWARE - 0 tests executed.**

Preflight: `{"n": 3, "t_us": 3848106, "ev": "cli_resp", "cmd": "PREFLIGHT", "ok": false, "if": "i2c", "begin": "ok", "send_diag": "bus_error"}`

The I2C preflight (DIAG write/read to address 0x10) failed, so no I2C test was run and none is claimed. See reports/debugging/issues_found.md for the bus evidence (SCL held low).
