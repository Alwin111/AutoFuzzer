# Integration campaign CAMP-INT-20261211T150244Z - result and cause
510 tests: I2C 294 PASS + 6 REJECTED (300 tests, 0 failures); UART 205 TIMEOUT + 5 REJECTED (all UART runs lost); SPI runs did not complete (0 tests).
Cause (not a firmware fault): wire check with the wiretest sketch after the I2C rewiring showed SPI CS (GPIO5->PB6), UART TX (GPIO17->PC11) and UART RX (GPIO16<-PC10) NOT connected; SPI MOSI/SCK/MISO pass. I2C confirmed crossed (GPIO21->PB8, GPIO22->PB9), matching the ESP32 pin swap.
Standalone UART re-check (CAMP-UARTCHK-20261211T151437Z) also 140/140 TIMEOUT with the same wiring, so the earlier 576/620 UART PASS results remain valid for the earlier wiring but UART/SPI cannot be re-run until reconnected.

## Update: UART wiring crossed, fixed in ESP32 config
Drive tests (Nucleo pin driven by SWD, ESP32 level read by the wiretest sketch): GPIO17 follows PC10 (Nucleo TX), GPIO16 follows PC11 (Nucleo RX). So UART is wired TX-to-TX / RX-to-RX relative to the old config. Fix: firmware/esp32/src/config/pins.h UART_TX2=16, UART_RX2=17 (no rewiring). Re-check CAMP-UARTCHK-20261211T152948Z: 140/140 PASS.
SPI CS: GPIO5 does not follow PB6 nor any scanned Nucleo header/morpho pin (PA0-10, PB0-15, PC0-9/12/13, PD2). CS appears unconnected or on a pin not scanned. SPI blocked until CS location is known.
