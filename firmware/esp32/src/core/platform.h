// core/platform.h -- the ONLY hardware seam of core/. Arduino impl: src/platform_arduino.cpp (esp_timer_get_time);
// native impl: test/native/native_platform.cpp (virtual clock).
#ifndef AF_CORE_PLATFORM_H
#define AF_CORE_PLATFORM_H
#include <stdint.h>
uint64_t now_us();
uint32_t now_ms();
#endif
