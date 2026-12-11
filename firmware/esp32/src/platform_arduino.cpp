// Arduino/ESP32 implementation of core/platform.h. Not part of the native build. Evidence: DESIGNED (not compiled).
#ifdef ARDUINO
#include <Arduino.h>
#include "core/platform.h"
extern "C" int64_t esp_timer_get_time(void);
uint64_t now_us() { return (uint64_t)esp_timer_get_time(); }
uint32_t now_ms() { return (uint32_t)(esp_timer_get_time() / 1000); }
#endif
