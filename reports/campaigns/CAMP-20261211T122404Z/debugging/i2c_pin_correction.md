# I2C pin mapping correction check (user note: SDA=GPIO21->PB9/D14, SCL=GPIO22->PB8/D15)
Software: already matched. firmware/dut/stm32/src/i2c_dut.cpp (PB8 SCL, PB9 SDA, AF_OD, GPIO_AF4_I2C1), esp32 config/pins.h (SDA=21, SCL=22). No source change needed; UART/SPI untouched.
Hardware register read over SWD with nucleo_i2c flashed: GPIOB MODER PB8/PB9 = AF (0xa0680), OTYPER 0x300 (open-drain), AFRH 0x44 (PB8=AF4, PB9=AF4), I2C1_CR1=0x401 (PE and ACK set), CR2=0x72d. Config VERIFIED.
Retest: PREFLIGHT i2c -> bus_error; PB8 and PB9 both read LOW (IDR 0x78), I2C1 SR2 BUSY. Bus electrically stuck/unpulled: NOT a pin-mapping or firmware error. 0 I2C tests run (BLOCKED BY HARDWARE). Address ack / data / recovery NOT verified.
