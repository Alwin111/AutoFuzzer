// config/profiles.h -- per-interface timing/size profiles (spec 6 "Final per-profile parameters").
#ifndef AF_CONFIG_PROFILES_H
#define AF_CONFIG_PROFILES_H
#include "../core/types.h"
enum class Iface : uint8_t { UART, SPI, I2C };

const Profile* profile_get(const char* id);          // unknown/null id -> nullptr (caller aborts run: ABORTED_NO_DUT)
const Profile* profile_at(uint8_t index);            // nullptr past the end
uint8_t        profile_count();
Iface          profile_iface(const Profile* p);      // p must come from this table
bool           profile_valid(const Profile& p);      // bounds: max_payload<=32, overlength>max, frame fits 64 B, interval sane

// Pacing arithmetic (UT-13): 8N1 = 10 bit times per byte.
uint32_t uart_frame_time_us(uint32_t bytes, uint32_t baud);
// interval_ms >= DUT inter-byte timeout (30 ms) + overlength frame time + margin  (D-11). margin_ms >= 0.
bool     profile_interval_sufficient(const Profile& p, uint32_t margin_ms);
static const uint32_t AF_DUT_INTERBYTE_TIMEOUT_MS = 30;
static const uint32_t AF_SPI_REPLY_GAP_US = 1000;
#endif
