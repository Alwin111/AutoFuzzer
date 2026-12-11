// HW-02 level test, Arduino Uno R3 (spec 10.5). STATIC levels only: no serial, no comms, no timers beyond millis().
// D2 (UART TX) and D4 (heartbeat) are driven together: HIGH for 30 s, then LOW for 30 s, repeating from reset.
// Measure with a multimeter at the pin side AFTER the 1k/2k divider (black lead on GND). Also record the 5V pin.
// All other pins stay inputs (D0/D1 untouched, D3/A4/A5 not driven). COMPILED ONLY; not run on hardware.
#include <Arduino.h>

static const uint8_t PIN_TX = 2, PIN_HB = 4;
static const uint32_t PHASE_MS = 30000UL;

void setup() {
    pinMode(PIN_TX, OUTPUT); pinMode(PIN_HB, OUTPUT);
    digitalWrite(PIN_TX, HIGH); digitalWrite(PIN_HB, HIGH);      // first phase HIGH
}

void loop() {
    static bool high = true; static uint32_t t0 = 0;
    if ((uint32_t)(millis() - t0) >= PHASE_MS) {
        t0 += PHASE_MS; high = !high;
        digitalWrite(PIN_TX, high ? HIGH : LOW); digitalWrite(PIN_HB, high ? HIGH : LOW);
    }
}
