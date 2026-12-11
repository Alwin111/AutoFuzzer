#include <Arduino.h>
#include "indicators.h"
#include "config/pins.h"
#include "config/build_flags.h"
#include "campaign_runner/runner.h"

namespace indicators {
static void out(uint8_t p, bool v) { pinMode(p, OUTPUT); digitalWrite(p, v ? HIGH : LOW); }
void begin() {
    out(pins::LED_PASS, false); out(pins::LED_FAIL, false); out(pins::LED_ACTIVE, false);
#if AF_BUZZER_MODE != 0
    out(pins::BUZZER, false);
#endif
    pinMode(pins::BTN_SELECT, INPUT_PULLUP); pinMode(pins::BTN_BACK, INPUT_PULLUP);
}
void buzzer_beep(uint8_t) {
#if AF_BUZZER_MODE == 2
    digitalWrite(pins::BUZZER, HIGH); /* ACTIVE: DC on; turned off by next call path (no blocking delay) */
#endif
}
void run_state(bool active, int verdict) {
    digitalWrite(pins::LED_ACTIVE, active ? HIGH : LOW);
    if (active) { digitalWrite(pins::LED_PASS, LOW); digitalWrite(pins::LED_FAIL, LOW); return; }
    const bool good = verdict == (int)runner::Verdict::COMPLETED;
    digitalWrite(pins::LED_PASS, good ? HIGH : LOW);
    digitalWrite(pins::LED_FAIL, (verdict >= 0 && !good) ? HIGH : LOW);
}
Button poll_buttons(uint64_t now) {
    static bool prev[2] = {false, false}; static bool stable[2] = {false, false}; static uint64_t since[2] = {0, 0};
    const uint8_t pin[2] = {pins::BTN_SELECT, pins::BTN_BACK};
    for (int i = 0; i < 2; ++i) {
        const bool pressed = digitalRead(pin[i]) == LOW;                 // active low
        if (pressed != prev[i]) { prev[i] = pressed; since[i] = now; }
        else if (pressed != stable[i] && now - since[i] >= 50000u) { stable[i] = pressed; if (pressed) return i == 0 ? SELECT : BACK; }
    }
    return NONE;
}
}
