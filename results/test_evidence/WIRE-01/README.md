# WIRE-01 - ESP32 <-> NUCLEO-F446RE wire continuity (2026-12-11)
Evidence level: CONFIG_VERIFIED (continuity only, no communication claim).
Method: ESP32 `firmware/tools/wiretest` pulls one pin low at a time; Nucleo input registers read over SWD
(`tools/wire_check.py`). Reverse direction: Nucleo pin driven low over SWD (GPIO MODER/ODR, restored after), ESP32 levels read.
Repeated 6x per pin; floating pins and the PB5 heartbeat filtered out.

| ESP32 pin | Expected Nucleo pin | Observed connection |
|---|---|---|
| GPIO23 (MOSI) | PA7 | PB6 (CS pin) - WRONG |
| GPIO5 (CS) | PB6 | PA7 (MOSI pin) - WRONG |
| GPIO18 (SCK) | PA5 | PA6 (MISO pin) - WRONG |
| GPIO19 (MISO) | PA6 | PA5 (SCK pin) - WRONG |
| GPIO17 (UART TX) | PC11 | no response on PC11 - not connected |
| GPIO16 (UART RX) | PC10 | PC11 - WRONG (should be PC10; PC10 shows no connection) |
| GPIO21 (I2C SDA) | PB9 | PB9 - OK |
| GPIO22 (I2C SCL) | PB8 | reads LOW with pull-up enabled and Nucleo held in reset - tied to ground/short, fault |
| GPIO26 (heartbeat) | PB5 | OK (HBRAW: 31 edges / 3 s, 97.5 ms interval) |

## Re-check after rewiring (same day)
SPI (GPIO23/18/5 -> PA7/PA5/PB6, PA6 -> GPIO19) and UART (GPIO17 -> PC11, PC10 -> GPIO16): all PASS (wire_check.py, raw JSON in wire_check.json).
I2C: still FAIL. Drive test: GPIO21 -> PB8 and GPIO22 -> PB9 (swapped; F446 I2C1 needs SDA=PB9, SCL=PB8, so GPIO21 -> PB9, GPIO22 -> PB8).
GPIO22 reads LOW with INPUT_PULLUP when released (drives high/low normally) -> external load on that ESP32 pin (suspected onboard LED); needs 4.7k external pull-ups on SDA/SCL.
