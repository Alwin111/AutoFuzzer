#include <Arduino.h>
#include "heartbeat_isr.h"
#include "esp_timer.h"
#include "soc/gpio_struct.h"

static HbRing g_ring;
static uint8_t g_pin = 255;

static void IRAM_ATTR hb_isr() {
    const uint8_t lvl = (uint8_t)((GPIO.in >> g_pin) & 1u)   /* g_pin < 32 (GPIO26); register read is ISR-safe */;
    g_ring.push_from_isr((uint64_t)esp_timer_get_time(), lvl);
}
HbRing& heartbeat_ring() { return g_ring; }
void heartbeat_begin(uint8_t pin) {
    g_pin = pin; pinMode(pin, INPUT_PULLDOWN);
    attachInterrupt(digitalPinToInterrupt(pin), hb_isr, CHANGE);
}
void heartbeat_end() { if (g_pin != 255) detachInterrupt(digitalPinToInterrupt(g_pin)); g_pin = 255; }
