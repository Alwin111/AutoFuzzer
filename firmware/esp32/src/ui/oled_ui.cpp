#include "oled_ui.h"
#if AF_OLED
#include <Arduino.h>
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
namespace oled_ui {
static Adafruit_SSD1306 g_disp(128, 64, &Wire, -1);
static bool g_present = false; static uint64_t g_last_us = 0;
static bool probe(uint8_t a) { Wire.beginTransmission(a); return Wire.endTransmission() == 0; }
void begin() {
    uint8_t addr = probe(0x3C) ? 0x3C : (probe(0x3D) ? 0x3D : 0);
    if (!addr) return;
    g_present = g_disp.begin(SSD1306_SWITCHCAPVCC, addr);
}
bool present() { return g_present; }
void display_on(bool on) { if (g_present) g_disp.ssd1306_command(on ? SSD1306_DISPLAYON : SSD1306_DISPLAYOFF); }
void show(const char* a, const char* b, const char* c, uint64_t now) {
    if (!g_present || now - g_last_us < 100000u) return;
    g_last_us = now; g_disp.clearDisplay(); g_disp.setTextSize(1); g_disp.setTextColor(SSD1306_WHITE);
    g_disp.setCursor(0, 0); g_disp.println(a); g_disp.println(b); g_disp.println(c); g_disp.display();
}
}
#endif
