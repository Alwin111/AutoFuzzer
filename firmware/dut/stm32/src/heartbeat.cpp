// heartbeat.cpp -- PB5 (D4) heartbeat, 100 ms half period, initial LOW, driven from TIM7's update ISR.
//
// SEMANTICS (read this): spec 9.4.1 says "toggle from the main loop (no timer interrupt)" and 9.4.2 faults F1-F4 rely
// on a hung/stalled main loop STOPPING the heartbeat (that is what the heartbeat oracle must detect). The lead asked for
// a timer-ISR heartbeat for timing independence. Both are satisfied by AF_HB_GATED=1 (DEFAULT): the ISR owns the 100 ms
// timing, but toggles only if the main loop incremented g_loop_progress since the previous tick (AfHbGate). Then:
//   F0 clean            : heartbeat runs.
//   F1/F3/F4 (hang)     : main loop stuck -> no progress -> heartbeat STOPS (after at most one more toggle, i.e. up to ~100 ms later
//                         than the hang; the SPI/I2C interrupt handlers keep answering with "busy" replies, UART goes silent).
//   F2 (2000 ms stall)  : heartbeat stops for ~2 s, then resumes.
//   F5 (reset)          : MCU resets; heartbeat stops (pin returns to input/low at reset) for the boot time (reset in microseconds).
//   Gate limits: a tight loop that still increments the counter would not be detected (none of our effects do that).
// AF_HB_GATED=0 : pure timer toggle; the heartbeat then SURVIVES hangs/stalls of the main loop, so F1-F4 are NOT visible on the
//   heartbeat (only via missing replies / DIAG / reset evidence). Only an ISR stall (e.g. interrupts masked) or reset stops it.
//   Use only to study "heartbeat blind spots"; any such use must be labelled as a non-spec build.
// The ISR does a BSRR write and a few loads/stores: no blocking, no printing, no allocation. Timing is UNVERIFIED on hardware.
#include "af_stm32_config.h"
#include "af_stm32_logic.h"
#include <new>

static AfHbGate g_gate(AF_HB_GATED != 0);

static void hb_isr() {                                   // TIM7 update interrupt (via HardwareTimer callback)
    if (g_gate.tick(g_loop_progress)) {
        GPIOB->BSRR = g_gate.level ? (1u << 5) : (1u << (5 + 16));   // PB5 set / reset, atomic
    }
}

void af_hb_setup() {
    pinMode(AF_PIN_HB, OUTPUT);
    digitalWrite(AF_PIN_HB, LOW);                    // initial LOW
    static uint8_t storage[sizeof(HardwareTimer)] __attribute__((aligned(8)));
    HardwareTimer* t = new (storage) HardwareTimer(TIM7);   // placement new: no heap
    t->setOverflow(af_dut::HEARTBEAT_HALF_PERIOD_MS * 1000UL, MICROSEC_FORMAT);
    t->attachInterrupt(hb_isr);
    t->setInterruptPriority(3, 0);                       // below SPI/I2C/EXTI/UART handlers
    t->resume();
}
