// Static level test for the Nucleo DUT OUTPUT pins (no comms, no peripherals, no interrupts). COMPILED ONLY.
// Drives together: PC10 (USART3 TX net), PA6 (SPI MISO net), PB5 (heartbeat net): HIGH 30 s, LOW 30 s, repeating from reset.
// Measure each at the ESP32 end of the wire (3.3 V expected, 0 V low), GND common.
// PA6 (MISO) is driven here only for the test; in the DUT it is high-Z unless CS is low.
// INPUT-only pins (left as inputs, NOT driven): PC11 (UART RX), PA5 (SCK, also LD2), PA7 (MOSI), PB6 (CS).
// I2C pins PB8 (SCL) / PB9 (SDA): left as inputs (open-drain bus; measure pull-up idle level ~3.3 V with external pull-ups).
// PA2/PA3 (ST-LINK VCP) untouched.
#include <Arduino.h>
static const uint8_t PIN_TX = PC10, PIN_MISO = PA6, PIN_HB = PB5;
static const uint32_t PHASE_MS = 30000UL;
static void drive(bool h) { digitalWrite(PIN_TX, h); digitalWrite(PIN_MISO, h); digitalWrite(PIN_HB, h); }
void setup() {
    pinMode(PIN_TX, OUTPUT); pinMode(PIN_MISO, OUTPUT); pinMode(PIN_HB, OUTPUT);
    drive(true);
}
void loop() {
    static bool high = true; static uint32_t t0 = 0;
    if ((uint32_t)(millis() - t0) >= PHASE_MS) { t0 += PHASE_MS; high = !high; drive(high); }
}
