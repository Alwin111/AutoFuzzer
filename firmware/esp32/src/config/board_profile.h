// config/board_profile.h -- board identity, voltage domain, allowed protocol profiles (spec 21 `config/board_profile`).
// Refuses unknown boards. Nucleo SKU is UNVERIFIED (NC-01): `identity_verified` stays false until Stage 0 evidence.
#ifndef AF_CONFIG_BOARD_PROFILE_H
#define AF_CONFIG_BOARD_PROFILE_H
#include "../core/types.h"
enum class BoardId : uint8_t { UNO_R3, NANO, NUCLEO, ESP32_DUT, UNKNOWN };
struct BoardProfile {
    BoardId     id;
    const char* name;               // manifest `board` value; never shared between result sets (D-23)
    const char* mcu_expected;       // expected MCU, to be confirmed from the physical marking
    uint16_t    logic_mv;           // DUT logic level: 5000 needs level shifting (NC-03); 3300 direct
    bool        identity_verified;  // true only with recorded evidence (none yet)
    uint8_t     n_profiles;
    const char* profile_ids[4];
};
const BoardProfile* board_profile_get(const char* name);   // unknown -> nullptr (refuse)
BoardId             board_from_profile_id(const char* profile_id);   // UNKNOWN if the profile id is not in any board
bool                board_allows_profile(const BoardProfile& b, const char* profile_id);
#endif
