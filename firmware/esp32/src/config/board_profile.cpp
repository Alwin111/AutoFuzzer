#include "board_profile.h"
#include "profiles.h"

static const BoardProfile kBoards[] = {
    { BoardId::UNO_R3,    "uno",    "ATmega328P (R3; R4 unsupported, NC-02)", 5000, false, 2, { "uno_uart", "uno_i2c", nullptr, nullptr } },
    { BoardId::NANO,      "nano",   "ATmega328P (optional, outside stages)",  5000, false, 2, { "nano_uart", "nano_i2c", nullptr, nullptr } },
    { BoardId::NUCLEO,    "nucleo", "UNKNOWN until Stage 0 inventory (NC-01)", 3300, false, 4,
      { "nucleo_uart", "nucleo_uart_9600", "nucleo_spi", "nucleo_i2c" } },
    { BoardId::ESP32_DUT, "esp32",  "ESP32 (optional second board)",          3300, false, 1, { "esp32_uart", nullptr, nullptr, nullptr } },
};
static const uint8_t kN = sizeof(kBoards) / sizeof(kBoards[0]);
static bool eq(const char* a, const char* b) { if (!a || !b) return false; while (*a && *a == *b) { ++a; ++b; } return *a == *b; }

const BoardProfile* board_profile_get(const char* name) {
    for (uint8_t i = 0; i < kN; ++i) if (eq(kBoards[i].name, name)) return &kBoards[i];
    return nullptr;
}
bool board_allows_profile(const BoardProfile& b, const char* id) {
    for (uint8_t i = 0; i < b.n_profiles; ++i) if (eq(b.profile_ids[i], id)) return profile_get(id) != nullptr;
    return false;
}
BoardId board_from_profile_id(const char* id) {
    for (uint8_t i = 0; i < kN; ++i) if (board_allows_profile(kBoards[i], id)) return kBoards[i].id;
    return BoardId::UNKNOWN;
}
