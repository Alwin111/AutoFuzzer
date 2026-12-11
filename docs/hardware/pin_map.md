# Pin map (Stage 0) — transcribed from MASTER_SPECIFICATION §8.4, §8.5, NC-01..NC-10

Status: DESIGN TARGET ONLY. No physical pin, header position or alternate function has been verified by measurement.
Evidence state (NC-15) of every entry below: `DESIGNED` at most.

## Tag definitions

| Tag | Meaning |
|---|---|
| CONFIRMED | Fixed by the normative specification as a design decision and not dependent on an unresolved physical fact. It may be coded into `config/pins.h`. It is NOT a claim that the wire has been built or measured. |
| CONDITIONAL | Valid only if a named condition (register item, NC item or measurement) is satisfied. Do not wire or code as final until the condition is closed. |
| UNKNOWN | Not determined. Do not wire, do not assume. |

The spec tags `[V]` (verified in legacy code, not in hardware) and `[D]` (new design decision) are reproduced in the "Spec src" column. `[V]` is NOT physical evidence (legacy data is unverified, §24.3).

## 1. Controller (ESP32 DevKit) pin map — §8.4

Physical identity of the controller: UNKNOWN. Host evidence only: a Silicon Labs CP2102 USB-UART bridge is on `/dev/ttyUSB0` (udevadm). That says nothing about the module (WROOM-32 vs WROVER vs other) or DevKit revision. Photo + `esptool chip_id/flash_id` needed (U-05, ST0-01).

| Function | GPIO | Dir | Spec src | Tag | Condition / note |
|---|---|---|---|---|---|
| OLED + DUT I²C SDA | 21 | I/O | [V] | CONDITIONAL | Shared OLED/DUT bus (NC-05). Pull-up total from U-12. OLED address 0x3C/0x3D UNKNOWN. May need to be electrically isolated during DUT I²C validation (see DL-003 item 4). |
| OLED + DUT I²C SCL | 22 | I/O | [V] | CONDITIONAL | as above |
| UART TX2 -> DUT RX | 17 | out | [V] | CONDITIONAL | U-05: WROOM-32 required; WROVER/PSRAM modules use GPIO16/17 internally |
| UART RX2 <- DUT TX | 16 | in | [V] | CONDITIONAL | U-05; only after a divider for 5 V DUTs (HW-02, ST0-03) |
| Heartbeat in | 26 | in (int. pull-down) | [V] | CONFIRMED | README says 25 (wrong), code 26 (spec §8.4). 5 V sources only through measured divider. |
| SPI SCK | 18 | out | [V] | CONFIRMED | VSPI. Used only in Stage 2 |
| SPI MISO | 19 | in | [V] | CONDITIONAL | 10 kOhm pull-up to 3V3 (HW-10); not yet fitted/measured |
| SPI MOSI | 23 | out | [V] | CONFIRMED | |
| SPI CS | 5 | out | [V] | CONDITIONAL | GPIO5 is a strapping pin (from memory, verify in ESP32 datasheet, U-18). Idle-high output claimed fine; unverified. |
| LED PASS (green) | 2 | out | [V] | CONDITIONAL | Strapping pin; LED+resistor to GND only. Many DevKit V1 boards already have an on-board LED on GPIO2 (from memory, verify) - DevKit revision UNKNOWN |
| LED FAIL (red) | 4 | out | [V] | CONFIRMED | |
| LED ACTIVE (blue) | 15 | out | [V] | CONDITIONAL | Strapping pin (from memory, verify); LED+resistor to GND only |
| Buzzer drive | 32 | out | [V] | CONDITIONAL | Buzzer type UNKNOWN (U-03). Default `AF_BUZZER=NONE`; nothing connected until identified |
| Button UP | 12 | in, int. pull-up | [V] | CONDITIONAL | GPIO12 = MTDI strapping pin (flash voltage). No external pull-up. Spec rationale "do not hold UP while resetting" needs review (DL-003 item 2) |
| Button DOWN | 13 | in, int. pull-up | [V] | CONFIRMED | |
| Button BACK | 14 | in, int. pull-up | [V] | CONFIRMED | |
| Button SELECT | 25 | in, int. pull-up | [V] | CONFIRMED | |
| DUT_RST | 33 | out | [D] | CONDITIONAL | Gate of BSS138/2N7002-class FET, 10 kOhm gate-to-GND, idle LOW = DUT running. Reset polarity/pulse per board UNVERIFIED (NC-10, HW-06). Drain left unconnected in Stage 0. |
| Avoid: 0, 1, 3, 6-11, 27, 34-39 | - | - | - | CONFIRMED (as an exclusion list) | 0/1/3 boot+USB-UART; 6-11 flash; 27 had a ground short on the prototype (legacy claim, unverified); 34-39 input-only, no internal pull-ups |

Pin-table self-consistency (UT-16 candidate, checked by reading only, not run): 18 GPIOs used (21,22,17,16,26,18,19,23,5,2,4,15,32,12,13,14,25,33), no duplicates, none from the avoid list, no use of input-only pins 34-39. Strapping pins in use: 2, 5, 12, 15 (four). See `docs/decision_log.md` DL-003.

## 2. Boot-strap / special-pin review (from memory of ESP32 behaviour; every line must be checked against the ESP32 datasheet, U-18)

| GPIO | Role in this design | Strapping concern (from memory, verify) | Status |
|---|---|---|---|
| 2 | LED PASS | Must be low/floating for serial download boot; LED to GND is compatible. On-board LED may coexist | CONDITIONAL |
| 5 | SPI CS | Strapping (SDIO slave timing); idle-high output; Stage 2 only | CONDITIONAL |
| 12 | Button UP | MTDI: level at reset selects flash voltage (1.8 V vs 3.3 V). Default is low via internal pull-down; a button to GND keeps it low. A pull-up or a driven-high level at reset is the hazard, not the button press | CONDITIONAL |
| 15 | LED ACTIVE | MTDO: low at reset silences boot log; LED to GND is compatible | CONDITIONAL |
| 0 | unused | boot/download select | avoided |
| 14 | Button BACK | emits a PWM signal at boot on some silicon (from memory) - harmless for a button input | CONFIRMED (low risk) |
| 34-39 | unused | input-only | avoided |

## 3. DUT-side pin maps

### 3.1 Nucleo-F446RE — TARGET CHANGED TO NUCLEO (2026-12-10, lead direction; DL-NUC01). Identity UNVERIFIED (NC-01)

This section REPLACES the earlier spec-transcribed Nucleo map (USART1 PA9/PA10, SPI1 SCK on PB3, CS on PA4, I2C PB7/PB6), which is no longer used. Tag meanings: CONFIRMED = stated by the lead as the wiring decision (NOT measured, NOT a claim that a wire exists); `from memory, verify` = my recollection of the STM32F446 AF table / UM1724, unchecked (no datasheet read in this task); UNVERIFIED = nothing known.

Target identity evidence (host, read-only, 2026-12-10): `lsusb` shows `0483:374b STMicroelectronics ST-LINK/V2.1`, iProduct "STM32 STLink", iSerial 066CFF525282494867244536. No `/dev/ttyACM*` exists (no VCP, no mass-storage mount); the USB device is unconfigured, so openocd/st-info cannot open it. This proves only that an ST-LINK/V2-1 probe is on the bus. It does NOT prove the target MCU is an STM32F446RE, the board is a NUCLEO-F446RE, or that the target side works. NC-01 and U-06 stay OPEN/BLOCKED.

Link voltage: 3.3 V both sides, direct wires, NO dividers or level shifters (NC-03/NC-04 divider requirements apply to the Uno only).

| Signal | ESP32 GPIO | Nucleo MCU pin / function | Header | Tag (wiring) | AF check (from memory, verify in DS) |
|---|---|---|---|---|---|
| UART RX (DUT) | 17 (Serial2 TX) | PC11 USART3_RX (AF7), 9600 8N1 | Morpho CN7 (no Arduino label) | CONFIRMED (lead) | PC11 = USART3_RX AF7 (also UART4_RX AF8); plausible, from memory, verify |
| UART TX (DUT) | 16 (Serial2 RX) | PC10 USART3_TX (AF7) | Morpho CN7 | CONFIRMED (lead) | PC10 = USART3_TX AF7 (also UART4_TX AF8); from memory, verify |
| SPI MOSI | 23 | PA7 SPI1_MOSI (AF5), D11 | CN5/CN9 D11 | CONFIRMED (lead) | from memory, verify |
| SPI MISO | 19 | PA6 SPI1_MISO (AF5), D12 | D12 | CONFIRMED (lead) | from memory, verify; 10 kOhm pull-up to ESP32 3V3 still advised (spec A6) |
| SPI SCK | 18 | PA5 SPI1_SCK (AF5), D13 | D13 | CONFIRMED (lead) | from memory, verify. PA5 also drives the user LED LD2 (load, see safety checklist) |
| SPI CS | 5 | PB6 GPIO input + EXTI line 6, soft NSS (not HW NSS), D10 | D10 | CONFIRMED (lead) | PB6 is also I2C1_SCL AF4 / USART1_TX AF7: must be configured as plain GPIO input/EXTI, NOT I2C. from memory, verify |
| I2C SDA | 21 | **PB9 I2C1_SDA (AF4), D14** | CN5 D14 | **CORRECTED, see WARNING; lead's table said PB8** | from memory, verify |
| I2C SCL | 22 | **PB8 I2C1_SCL (AF4), D15** | CN5 D15 | **CORRECTED, see WARNING; lead's table said PB9** | from memory, verify |
| Heartbeat | 26 | PB5 output, D4 | D4 | CONFIRMED (lead) | plain GPIO |
| GND | GND | GND | any GND | CONFIRMED | continuity, unpowered |
| NRST / DUT_RST | 33 via FET | NRST | RESET | not part of the lead's new table: UNVERIFIED, not wired (HW-06 NOT TESTED, `AF_RESET_VALIDATED=0`) | ST-LINK also drives NRST (from memory) |

**WARNING - probable wiring error in the lead's I2C row, fix BEFORE powering the I2C subsystem.** The lead's table says GPIO21 (SDA) -> PB8 and GPIO22 (SCL) -> PB9. On the STM32F446 I2C1 is available on PB6/PB7 and PB8/PB9 with **SCL = PB6 or PB8, SDA = PB7 or PB9** (from memory, verify in the datasheet AF table). So PB8 is SCL and PB9 is SDA; Arduino header names D15 = PB8 (SCL) and D14 = PB9 (SDA) on Nucleo-64 (from memory, verify in UM1724). Wiring SDA to PB8 and SCL to PB9 would swap the two lines (a slave pin configured as I2C1 SCL on PB8 would see the controller's SDA). Correct wiring: GPIO21 (SDA) -> PB9 (D14); GPIO22 (SCL) -> PB8 (D15). If the DUT firmware agent instead configures PB8 as SDA that is impossible on I2C1 (PB8 has no I2C1_SDA AF) so the table must be fixed, not the firmware. U-11 (pins by analyzer ACK) stays the arbiter.

Other items to check (none verified):
- USART3 free? On Nucleo-64 the ST-LINK virtual COM port is USART2 on PA2/PA3 (solder bridges SB13/SB14 and SB62/SB63, from memory, verify in UM1724), so USART3 on PC10/PC11 should be free of the ST-LINK. Do not assume: check in UM1724 that no solder bridge or on-board circuitry connects PC10/PC11 (I recall none; Morpho CN7 pins 1/2 are PC10/PC11, from memory, verify). Note the spec (§8.1 table, Stage 2 line 415) says USART1; the lead's USART3 is a deviation of the DUT-firmware side and of the spec (DL-NUC01). PC10/PC11 have no Arduino-header label: header positions must be found on the Morpho connector with the analyzer toggle test (U-07).
- DUT firmware pin roles: PB6 is both the CS/EXTI input here and I2C1_SCL AF4 elsewhere: the I2C and SPI firmwares are separate builds, so no conflict as long as only one interface is built and wired at a time (wiring_tables: wire one subsystem at a time).
- PA5 doubles as the LD2 user LED (from memory, verify): on a slave PA5 is an input, the ESP32 SCK output then drives the LED (small load, see safety checklist).
- Not used and not to be wired: PA2/PA3 (ST-LINK VCP), PA13/PA14 (SWD), PC13 (user button).

### 3.2 Arduino Uno R3 (Stage 1) — NC-02: Uno R3 identity UNVERIFIED (U-20)

Condition: board is Uno R3 with ATmega328P. R4 (Renesas RA4M1) is unsupported -> stop and ask. Physical positions of D2, D3, D4, A4, A5, RESET, 5V, GND: UNKNOWN until U-20 step 6.

| Signal | Uno pin | Controller side | Tag | Note |
|---|---|---|---|---|
| UART RX (SoftwareSerial, 9600 8N1, NC-04) | D3 | GPIO17 via 3.3 V -> 5 V translator | CONDITIONAL | Translator part UNKNOWN (NC-03). The spec's BSS138 module for this link is superseded by NC-03 |
| UART TX | D2 | GPIO16 via 1 kOhm/2 kOhm divider | CONDITIONAL | divider node must be measured (HW-02) |
| Heartbeat | D4 | GPIO26 via its own 1 kOhm/2 kOhm divider | CONDITIONAL | one divider per signal (see DL-003 item 5) |
| I²C SDA / SCL (slave 0x10) | A4 / A5 | GPIO21 / GPIO22 via bidirectional MOSFET translator | CONDITIONAL | AVR internal pull-ups off; pull-ups per U-12/U-17/NC-06 |
| RESET | RESET pin (power header) | GPIO33 FET drain | CONDITIONAL | HW-06; NC-10 |
| Do-not-use | D0/D1 | - | CONFIRMED | shared with USB-serial |
| 5V, GND | 5V pin, GND | translator HV reference, common ground | CONDITIONAL | 5 V rail must be measured (U-20 step 5) |

### 3.3 Optional second ESP32 (§8.5.D) — whether it exists: UNKNOWN (U-04). Entire table CONDITIONAL on U-04; not required for any gate.

### 3.4 Logic-analyzer channel plan (§8.5.F, §10.2) — CONDITIONAL on U-01 (analyzer model, threshold, input tolerance UNKNOWN)

Default: CH0 GPIO17, CH1 GPIO16 (Uno: divided node), CH2 GPIO26, CH3 GPIO5, CH4 GPIO18, CH5 GPIO23, CH6 GPIO19, CH7 GPIO33. I²C runs: CH3 SDA(21), CH4 SCL(22). EV-05 latency runs: CH3 = GPIO4 (FAIL LED marker), CH4 = GPIO33. Note: §8.5.F says SDA/SCL on "CH5, CH6" while §10.2 says CH3/CH4 - inconsistency (DL-003 item 6); §10.2 is used as the plan of record, flagged for the lead.
