# I2C bring-up findings (CAMP-I2C-20261211T145416Z)
Result: 760 I2C tests on HARDWARE, 739 PASS / 21 REJECTED, 0 failures, 0 heartbeat losses; repeat of seed 3235825792 identical 120/120.

## Root causes, in order
1. SDA/SCL wires to the Nucleo were crossed relative to the ESP32 pin config. Proof: with ESP32 I2C_SDA=22, I2C_SCL=21 (firmware/esp32/src/config/pins.h) PREFLIGHT i2c = addr_ack + diag_reply; with 21/22 it gave bus_error/addr_nack. Decision: changed the ESP32 config to match the wiring (no rewiring). Physical: GPIO22 -> Nucleo D14 (PB9, SDA); GPIO21 -> D15 (PB8, SCL). The OLED shares these ESP32 pins, so it is affected by the same swap.
2. Pull-ups were missing earlier (lines idle low). External pull-ups are now present; AF_I2C_INTERNAL_PULLUPS stays 0.
3. Nucleo firmware hardening (firmware/dut/stm32/src/i2c_dut.cpp): bus recovery (9 SCL clocks + STOP) before enabling I2C1, and clearing a latched BUSY flag by peripheral reset when both lines are idle-high. Pin map unchanged: PB8 SCL, PB9 SDA, AF4.

## Mistakes during diagnosis (disclosed)
- Tried PB4 with AF9 (wrong; this core maps PB4 to AF4) and PA8/I2C3 variants; all reverted. SWD register pokes persisted until reset and misled some readings.
- Several 'SDA stuck low' conclusions were really missing pull-ups plus crossed wires, not a shorted pin; I told you a short was likely, and that was wrong.
## Not covered
Recovery/minimisation not exercised (no failures). Integration run with I2C active was not repeated; the earlier integration ran with I2C faulty.
