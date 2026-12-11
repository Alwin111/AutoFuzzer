#ifndef AF_UI_OLED_UI_H
#define AF_UI_OLED_UI_H
#include <stdint.h>
#include "ui_config.h"
namespace oled_ui {
#if AF_OLED
void begin();                                  // probes 0x3C then 0x3D; if absent the UI stays disabled (never an error)
void show(const char* l1, const char* l2, const char* l3, uint64_t now_us);   // <= 10 Hz
void display_on(bool on);                      // SSD1306 DISPLAYOFF during runs (NC-05: not an electrical disconnect)
bool present();
#else
inline void begin() {}
inline void show(const char*, const char*, const char*, uint64_t) {}
inline void display_on(bool) {}
inline bool present() { return false; }
#endif
}
#endif
