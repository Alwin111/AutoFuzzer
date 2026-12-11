// ui/indicators.h -- LEDs, optional buzzer, debounced SELECT/BACK buttons. Arduino-only (COMPILED).
// Only BTN_SELECT(25) and BTN_BACK(14) are configured; BTN_UP (GPIO12, MTDI strapping) and BTN_DOWN are left untouched
// until the strapping review (DL-003 item 2) is closed.
#ifndef AF_UI_INDICATORS_H
#define AF_UI_INDICATORS_H
#include <stdint.h>
namespace indicators {
void begin();                       // all outputs LOW (safe state), buzzer pin untouched when AF_BUZZER=NONE
void run_state(bool active, int verdict);   // verdict: runner::Verdict or -1
void buzzer_beep(uint8_t pattern);
enum Button : uint8_t { NONE = 0, SELECT = 1, BACK = 2 };
Button poll_buttons(uint64_t now_us);       // debounced (50 ms) press edge
}
#endif
