# Pre-power go / no-go checklist (builder-facing) — one block per step of MASTER_SPECIFICATION §8.8

Read before touching anything. Rules (§Non-negotiable, §8.6, §20): ESP32 GPIO is 3.3 V only, never 5 V directly. One DUT connected at a time. Controller and DUT each on their OWN USB supply, grounds joined, no board powers another. Ground first, power last, no hot-plugging signal wires. Do not use resistance mode on a powered circuit. If any answer is NO or UNKNOWN: STOP, do not power, send the photo/measurement to the agent.

Every "photo" means: sharp, whole board plus a close-up of the marking, taken before power. Name files `docs/hardware/photos/<step>_<what>_<n>.jpg` and list them in `results/test_evidence/ST0-01/photo_index.csv`.
Limits quoted as "working values" are UNVERIFIED until `datasheet_values.md` is filled (U-18). A reading outside a verified limit = STOP.

Overall status of each step now: NOT STARTED.

---
## Step 1 — Stage 0: power nothing; GND bus; verify WROOM-32 (U-05) and multimeter (U-02)
| Check | Required evidence | GO if | STOP if |
|---|---|---|---|
| Nothing powered, USB unplugged | statement + photo of bench | all boards unplugged | any board powered |
| ESP32 module marking | photo of shield print | reads WROOM-32 (or "ESP-WROOM-32") | WROVER, PSRAM, unreadable, or unknown -> do not use GPIO16/17, ask |
| Chip info | `esptool chip_id/flash_id` output (agent runs it after you confirm) | ESP32-D0WD, no "Embedded PSRAM" | PSRAM shown |
| DMM works | photo of meter model; photo of DMM reading controller `3V3` pin and USB 5 V after you plug the controller in alone | ~3.3 V and ~5 V, stable | reading far off, meter wobbles, or no meter (then Stage 1 hardware is BLOCKED) |
| Continuity on GND bus (unpowered, continuity mode) | note which pins beep | GND pins of the ESP32 beep together | GND beeps to 3V3/VIN (short) |

## Step 2 — Assemble OLED, buttons, LEDs (§8.5.E); no buzzer; flash bring-up; HW-08, AT-01
| Check | Required evidence | GO if | STOP if |
|---|---|---|---|
| OLED module | photo front/back; note pin order (VCC/GND/SDA/SCL varies) and any "3.3 V only" print | pin order read from silkscreen | order unclear -> do not connect |
| LED polarity and resistors | photo; resistor colour bands or DMM reading of each (unpowered) | 100/220 ohm values read as expected within tolerance | resistor <=47 ohm or unknown, or LED reversed |
| LED current check | after power: DMM in series is NOT required; instead read the resistor voltage drop with controller powered and LED lit | (3.3 - Vf)/R <= ~10 mA (working value) | >10 mA or LED hot |
| Buttons | photo of wiring; continuity unpowered | each button open when released, GND when pressed | any button reads shorted released |
| Buzzer | NOT connected | not connected | any buzzer wire to GPIO32 -> remove |
| Power-up | controller on its own USB, hands off wiring | boots, OLED shows UI, no heating, no smell | warm regulator, smoke, reset loop -> unplug immediately |
| HW-08 boot test | video: boot with each button released and pressed | boots normally every time; GPIO12 pressed case reviewed (DL-003 item 2) | fails to boot with a button held |
| AT-01 loopback | jumper GPIO17 -> GPIO16 only; photo; agent runs test; remove jumper after | jumper is the only added wire; both are 3.3 V pins | any other wire present; jumper left in during later steps |

## Step 3 — Add DUT_RST FET (drain NOT connected), MISO pull-up, I²C pull-ups (from U-12), analyzer tap header
| Check | Required evidence | GO if | STOP if |
|---|---|---|---|
| FET part | photo of marking; datasheet pin-out (G/D/S for that package) | marking is BSS138 or 2N7002; pinout read from datasheet | marking is 2N7000 or unreadable (threshold can approach 3 V) |
| FET wiring | photo; unpowered continuity gate->GPIO33, gate->GND via 10 kohm (measure ~10 kohm), source->GND, drain to nothing | matches | drain connected anywhere |
| Idle level | powered, DMM at GPIO33 | ~0 V when idle | >0.5 V (FET would be on) |
| MISO pull-up | resistor reads ~10 kohm unpowered; wired GPIO19 -> 3V3 | ~10 kohm | no reading / short |
| I²C pull-up | DO NOT FIT until U-12 measurement: unpowered resistance SDA->3V3 and SCL->3V3 with OLED fitted; compute Req | Req between 2 and 5 kohm (target) after any addition; never <1 kohm (spec minimum ~0.97 kohm) | Req <1.5 kohm (remove) or you cannot compute it |
| Analyzer header | photo; GND pin first on the header | 8 signal pins + GND | header pin wired to a 5 V net |
| Idle levels powered | DMM table filled in `wiring_tables.md` measured-value fields | all 3.3 V nets 3.0-3.4 V working window | any pin at 5 V or floating at mid-level |

## Step 4 — Stage 1: confirm exact Uno model (U-20); power the Uno ALONE from its own USB
| Check | Required evidence | GO if | STOP if |
|---|---|---|---|
| Model | photos both sides; silkscreen UNO R3; MCU print ATmega328P; USB chip identified | R3 + ATmega328P | R4/Renesas, no printing, clone with unknown MCU -> ask |
| Isolated bring-up | Uno on its own USB, nothing connected to the controller | enumerates, Blink uploads | no enumeration; warm parts |
| 5 V rail | DMM at Uno 5V pin vs GND, photo | within the VERIFIED limits (working: ~4.75-5.25 V, UNVERIFIED) | outside limits |
| Header positions | photo with D2, D3, D4, A4, A5, RESET, 5V, GND labelled | recorded in `pin_map.md` | any position uncertain |

## Step 5 — Build the Uno interface board; HW-02 static level test with Uno powered and NOTHING connected to the ESP32
| Check | Required evidence | GO if | STOP if |
|---|---|---|---|
| 3.3->5 V TX translator part | photo of IC marking; datasheet pages with VIH at the chosen VCC | part is a unidirectional buffer with datasheet-guaranteed VIH <= 3.3 V at VCC 5 V (NC-03) | part is the BSS138 module for UART, or no datasheet -> Stage 1 UART TX path BLOCKED |
| Divider resistors | each of 4 resistors measured unpowered | 1 kohm and 2 kohm each within tolerance (note actual values) | any value off by more than its tolerance or wrong |
| Two separate dividers | photo shows D2 and D4 each with own 1k/2k | yes (DL-003 item 5) | one shared divider |
| Divider node, Uno powered, ESP32 NOT connected | DMM at node, HIGH and LOW (level_test firmware, 30 s each), photo of each | HIGH <= 3.4 V and >= 2.5 V (working); LOW ~0 V | HIGH > 3.4 V, or > 3.3 V + any margin the datasheet forbids; floating node |
| Translator output into Uno D3 side | DMM, ESP32 TX held high by test firmware, Uno D3 not yet connected | >= 0.6 x measured Uno VCC (working value) | below |
| I²C translator | power-off resistance LV->LV channels and HV->HV channels (U-17); powered idle each side | LV side ~3.3 V, HV side ~5 V (measured Uno 5 V) | LV side at 5 V; HV side not at Uno 5 V |
| Nothing to ESP32 yet | photo | divider output leads still free | any divider output already attached |

## Step 6 — Connect UART wiring (8.5.B) and I²C wiring (8.5.C), reset FET drain to Uno RESET, common GND; photo BEFORE controller power-up
| Check | Required evidence | GO if | STOP if |
|---|---|---|---|
| Photo before power | clear photo of the whole assembly, each wire traceable, sent to the agent | agent confirms wiring matches table | not reviewed |
| Continuity (both boards unplugged) | each ESP32-side signal to its intended Uno-side node | correct; no beep between any signal and 5V | ESP32-side GPIO beeps to any 5 V net |
| GND first | order of connection: GND, then signals | done | reverse |
| UART and I²C never together | only 8.5.B OR 8.5.C wired | one set | both sets wired |
| Reset FET | drain to Uno RESET only; idle gate low | yes | drain to 5 V or a driven net |
| Power order | Uno USB first, then controller USB; hands off | no heat, no resets | warm part, ESP32 resets |
| First live check | DMM at GPIO16 and GPIO26 (ESP32 side) powered | <= verified abs-max margin (working: <= 3.4 V) | > 3.4 V: unplug at once |

## Step 7 — Stage 2: disconnect EVERY Uno signal wire (GND may stay); resolve U-06 and U-07 with the Nucleo ALONE
| Check | Required evidence | GO if | STOP if |
|---|---|---|---|
| Uno signal wires | photo of ESP32 header with no Uno wires | only GND remains | any Uno signal wire left |
| Nucleo identity | photos of both sides + sticker; MCU marking | NUCLEO-F446RE confirmed, else new pin map required (NC-01) | different SKU |
| ST-LINK / jumpers | photo of CN2 jumpers and JP5 | as UM1724 says (spec cites; verify) | jumpers missing |
| Nucleo own USB | DMM 3V3 and 5V | within verified limits | out of limits |
| U-07 toggle tests | analyzer capture per pin | each pin toggles on intended header label | any mismatch: do not wire that signal |

## Step 8 — Connect 8.5.A one subsystem at a time (UART, heartbeat/reset, SPI, I²C), analyzer check after each
| Check | Required evidence | GO if | STOP if |
|---|---|---|---|
| Per subsystem | capture after each, plus photo before power | decoded bytes sane, levels 3.3 V | contention, stuck line, any pin at 5 V |
| NRST | only a low-side pull via FET; no wire from any 3.3 V/5 V source | yes | NRST connected to a driven-high net |
| SPI MISO | 10 kohm to ESP32 3V3 fitted; absent slave reads 0xFF | yes | not fitted |
| 5 V present anywhere on Nucleo header wires | none expected (Nucleo is 3.3 V I/O; verify) | none | any 5 V wire on a GPIO line |

## Step 7N / 8N — NUCLEO-F446RE target (changed from Uno 2026-12-10, DL-NUC01). Replaces the Stage-2 wording above for the lead's wiring. NOT STARTED, no hardware verified
Link is 3.3 V direct: the Uno 5 V divider / translator requirements (Steps 4-6) do NOT apply to the Nucleo link. Everything else (GND first, own USB each, photos before power, one subsystem at a time) still applies. Every limit below is from memory (UM1724 / DS not read): verify.
| Check | Required evidence | GO if | STOP if |
|---|---|---|---|
| No Uno wires | photo of ESP32 header | only Nucleo wires + GND | any Uno net still wired |
| Identity | photos both sides, sticker, MCU print (U-06/NC-01). Host evidence so far: ST-LINK/V2.1 0483:374b, serial 066CFF525282494867244536, unconfigured, no ttyACM | board is NUCLEO-F446RE with STM32F446RET6 | other SKU/MCU: new pin map first |
| ST-LINK jumpers CN2 | photo; both CN2 jumpers fitted (ST-LINK connected to the target) | both fitted | missing/one fitted (target is then not programmable by the on-board ST-LINK; if CN2 is open the ST-LINK may drive an external target instead: never connect SWD wires to the ESP32) |
| Power jumper JP5 | photo; JP5 on U5V (Nucleo powered from its own USB) | U5V | E5V (powered externally) or no jumper |
| Nucleo alone on USB | DMM: 3V3 pin vs GND; 5V pin vs GND; IOREF pin vs GND (power header CN6) | 3V3 and IOREF = 3.3 V (within +-0.1 V, working), 5V ~5 V | IOREF not 3.3 V (I/O is not 3.3 V: do not wire) or 3V3 out of window |
| No 5 V joining | DMM continuity, unpowered: Nucleo 5V/E5V/VIN pins vs every wire going to the ESP32 | no beep | any beep; NEVER connect Nucleo 5V/3V3 to the ESP32 3V3/5V/VIN; ground only |
| Continuity mapping | unpowered, per wire: ESP32 GPIO17<->PC11, GPIO16<->PC10, GPIO23<->PA7, GPIO19<->PA6, GPIO18<->PA5, GPIO5<->PB6, GPIO26<->PB5, GPIO21<->PB9 (D14), GPIO22<->PB8 (D15) | each pair beeps, no cross-beeps (GPIO21 vs PB8 must NOT beep) | any cross-beep; I2C pair swapped (lead's original table) |
| USART3 vs ST-LINK VCP | confirm in UM1724 that PC10/PC11 have no solder bridge/connection to the ST-LINK (VCP = USART2 PA2/PA3 via SB13/SB14, from memory); ohm PC10/PC11 pads vs ST-LINK side if reachable | PC10/PC11 free, only Morpho CN7 | continuity to ST-LINK RX/TX |
| PA5 / LD2 | photo/schematic: LD2 on PA5 (from memory); SCK from the ESP32 will also drive this LED path | known; ESP32 GPIO18 load a few mA at most (LED + series resistor, from memory 510 ohm class; DMM idle level on SCK 3.0-3.4 V with Nucleo powered, SCK low when idle) | SCK line pulled below ~2.8 V or ESP32 GPIO18 heating |
| CS pin PB6 | PB6 configured as GPIO input/EXTI by DUT firmware, ESP32 GPIO5 idle high with pull-up | CS idle 3.0-3.4 V before ESP32 reset release | CS low at ESP32 reset (strapping pin GPIO5, spec DL-C04) |
| Idle levels powered | both boards, nothing running: DMM on every signal at the ESP32 header | each 3.0-3.4 V or 0 V as expected, no floating mid-level | any pin > 3.45 V or between 0.5 and 2.5 V |
| I2C pull-up (NC-06) | do the wiring_tables 8.5.A DMM list (items 1-6) BEFORE connecting A9/A10 | Req 2-5 kOhm, no shorts | Req < 1.5 kOhm or unmeasured |
| Subsystem order | UART -> heartbeat -> SPI -> I2C; capture after each; ST-LINK USB stays only for power/programming | decoded, 3.3 V | contention/stuck line |
| Open identity items | U-06, U-07, U-08, U-11, NC-01, U-18 stay OPEN until evidence files exist | listed in verification_register | any marked CLOSED without a file |

## Step 9 — Stage 3: wiring sets labelled, optional battery build (NC-14: omit unless everything verified)
| Check | Required evidence | GO if | STOP if |
|---|---|---|---|
| Battery option | U-15 photo with DW01 and 8205 ICs; DMM 5.00 V on boost BEFORE connecting; separate protected cell | all verified | unprotected TP4056, unmeasured boost, unattended charging |
| Wiring sets | labels on both sets; never both attached | yes | both attached |
