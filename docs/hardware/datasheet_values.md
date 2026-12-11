# Datasheet values used for pass/fail (U-18)

Rule: every number needs a citation (document, revision, page, table). A value marked `from memory, verify` is NOT evidence and must not be used as a gate limit until verified. `UNVERIFIED` means no value has been looked up. No value in this file has been verified from a datasheet as of creation (2026-12-10).

| ID | Device / document | Parameter | Value | Status | Citation (doc, rev, page) | Used by | Verified by / date |
|---|---|---|---|---|---|---|---|
| DS-01 | ESP32 datasheet (Espressif) | Abs. max input voltage on GPIO | working assumption 3.6 V (spec); typical datasheet statement VDD3P3 + 0.3 V (from memory, verify) | UNVERIFIED | UNVERIFIED | HW-02, ST0-03 | |
| DS-02 | ESP32 | VIH (min) | working 0.75 x VDD (spec); from memory, verify | UNVERIFIED | UNVERIFIED | HW-02 lower bound 2.5 V | |
| DS-03 | ESP32 | VIL (max) | UNVERIFIED | UNVERIFIED | UNVERIFIED | HW-02 | |
| DS-04 | ESP32 | GPIO source / sink current (per pin, max) | working ~10 mA per LED pin (spec); datasheet value UNVERIFIED | UNVERIFIED | UNVERIFIED | LED resistors | |
| DS-05 | ESP32 | Internal pull-up / pull-down resistance | from memory ~45 kohm, verify | UNVERIFIED | UNVERIFIED | buttons, heartbeat | |
| DS-06 | ESP32 | Strapping pins list and default levels (GPIO0, 2, 5, 12, 15) | from memory, verify (GPIO12 default low; GPIO15 default high; GPIO2 low/floating for download; GPIO5 default high) | UNVERIFIED | UNVERIFIED | pin_map review, DL-003 items 2-3 | |
| DS-07 | ESP32 DevKit board schematic (actual revision) | on-board LED GPIO, regulator type, USB-UART chip | UNKNOWN (DevKit revision UNKNOWN) | UNKNOWN | UNKNOWN | pin_map | |
| DS-08 | AMS1117-3.3 (if the DevKit regulator) | dropout voltage | working ~1.1 V (spec); from memory, verify; regulator type on the actual board UNKNOWN | UNVERIFIED | UNVERIFIED | battery option only | |
| DS-09 | ATmega328P datasheet (Microchip) | VIH at VCC=5 V | working 0.6 x VCC (spec); from memory, verify | UNVERIFIED | UNVERIFIED | HW-02 buffer output check | |
| DS-10 | ATmega328P | VOH / VOL, per-pin current | UNVERIFIED | UNVERIFIED | UNVERIFIED | divider load | |
| DS-11 | Uno R3 schematic | RESET pin circuit, 5V rail source | UNKNOWN | UNKNOWN | UNKNOWN | HW-06 | |
| DS-12 | 3.3 V -> 5 V buffer (e.g. 74AHCT125 class) | VIH min at VCC=5 V, VCC range, output drive | UNKNOWN (part not chosen); 74AHCT125 VIH ~2.0 V from memory, verify | UNVERIFIED | UNVERIFIED | NC-03, ST0-03 | |
| DS-13 | BSS138 | Vgs(th) range, Rds(on) at Vgs=3.3 V | from memory Vgs(th) ~0.8-1.5 V, verify | UNVERIFIED | UNVERIFIED | DUT_RST FET, I²C shifter | |
| DS-14 | 2N7002 (alt FET) | Vgs(th), Rds(on) | UNVERIFIED | UNVERIFIED | UNVERIFIED | DUT_RST | |
| DS-15 | I²C-bus specification (NXP UM10204) | standard-mode rise time max 1000 ns; Vol, 3 mA sink | spec uses 1000 ns, 3 mA, 0.4 V; from memory, verify | UNVERIFIED | UNVERIFIED | pull-up sizing, U-12 | |
| DS-16 | SSD1306 datasheet | supply range, I²C address options (0x3C/0x3D) | from memory 0x3C/0x3D, verify; module variant UNKNOWN | UNVERIFIED | UNVERIFIED | U-12 | |
| DS-17 | STM32F446RE datasheet (ST) | I/O VIH/VIL, abs max, 5 V tolerance of PA9/PA10/PB5/PB6/PB7 (FT pins) | UNVERIFIED | UNVERIFIED | UNVERIFIED | Stage 2 | |
| DS-18 | STM32F446RE | AF table: PB3, PA4, PA6, PA7 as SPI1 (AF5); PB6/PB7 as I2C1 (AF4) | from memory, verify | UNVERIFIED | UNVERIFIED | U-08, U-11 | |
| DS-19 | ST UM1724 (Nucleo-64 user manual) | Arduino/Morpho pin tables, CN2/JP5 jumpers, NRST routing, solder bridges | UNVERIFIED | UNVERIFIED | UNVERIFIED | U-06, U-07 | |
| DS-20 | Logic analyzer manual (model UNKNOWN) | channels, max sample rate per channel count, input voltage range/5 V tolerance, threshold options, isolation | "8 ch, advertised 24 MHz" (builder, not verified) | UNKNOWN | UNKNOWN | U-01, SPI cap | |
| DS-21 | Multimeter manual (model UNKNOWN) | DC V range, accuracy, resistance mode | UNKNOWN | UNKNOWN | UNKNOWN | all DMM tests | |
| DS-22 | CP2102 (Silicon Labs) | USB-UART bridge behaviour, DTR/RTS auto-reset | host shows VID 10c4 PID ea60 (verified from host output only) | host-observed | `udevadm info /dev/ttyUSB0` | none (identity of bridge, not board) | host, 2026-12-10 |
| DS-23 | TP4056 / DW01 / 8205 / MT3608 | optional battery option | UNVERIFIED | UNVERIFIED | UNVERIFIED | Stage 3 optional | |
| DS-24 | STM32F446RE datasheet (ST), AF table | USART3_TX/RX on PC10/PC11 = AF7; SPI1 SCK/MISO/MOSI = PA5/PA6/PA7 AF5; I2C1 SCL = PB6/PB8, SDA = PB7/PB9 (AF4) | from memory, verify (NOT read in this task) | UNVERIFIED | UNVERIFIED | Nucleo target (DL-NUC01), I2C wiring warning | |
| DS-25 | UM1724 (Nucleo-64) | ST-LINK VCP = USART2 PA2/PA3 (SB13/SB14, SB62/SB63); PA5 = LD2; CN2 both jumpers, JP5 U5V/E5V; IOREF = 3.3 V; Arduino names D10=PB6 D11=PA7 D12=PA6 D13=PA5 D14=PB9 D15=PB8 D4=PB5; Morpho CN7 pins 1/2 = PC10/PC11 | from memory, verify | UNVERIFIED | UNVERIFIED | Nucleo safety checklist | |
| DS-26 | host `lsusb` | ST-LINK/V2.1 0483:374b "STM32 STLink", serial 066CFF525282494867244536 enumerates; no ttyACM | host-observed 2026-12-10 | host-observed | `lsusb -d 0483:` | identifies the probe only, NOT the target MCU | host |

Derived values (recompute after DS-xx are verified):
- Divider node at 5.00 V in, ideal 1 k / 2 k: 5 x 2/3 = 3.33 V (arithmetic, valid).
- I²C pull-up bounds: Rp,min = (VDD - 0.4 V)/3 mA = (3.3 - 0.4)/3 mA = 0.967 kohm; Rp,max = t_r/(0.8473 x Cb) = 1000 ns/(0.8473 x 100 pF) = 11.8 kohm (arithmetic valid; Cb UNMEASURED, constants from memory of UM10204, verify DS-15).
- Parallel resistors: 1/Req = sum(1/Ri).
