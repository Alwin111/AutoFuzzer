// faults.cpp -- shared DUT services: .noinit state, build tag, DIAG patch, seeded-fault effects (spec 9.4.2), IWDG.
#include "af_stm32_config.h"

// .noinit: the Arduino-STM32 linker script has no explicit .noinit output section, so this is an ORPHAN section;
// whether the linker keeps it out of .data/.bss (i.e. not copied and not zeroed at startup) is verified from
// the built ELF (arm-none-eabi-nm/objdump), see decision_log DL-N01 item 9. RETENTION ACROSS RESET/POWER IS NOT ASSUMED
// (HW-13 / U-14). Expected, UNVERIFIED: SRAM survives NVIC_SystemReset, NRST pin reset and IWDG reset on STM32F4
// but NOT a power cycle (contents then random: the magic check rejects them with probability 1 - 2^-32).
AfState  g_af_state __attribute__((section(".noinit")));
static uint32_t g_build_tag __attribute__((section(".noinit")));
volatile uint32_t g_loop_progress = 0;

#define AF_STR2_(x) #x
#define AF_STR_(x) AF_STR2_(x)
static uint32_t build_tag() {            // FNV-1a over build identity (no __TIME__: reproducible builds)
    static const char id[] = "AFNUC" AF_FW_VERSION "|" AF_GIT_HASH "|IF" AF_STR_(AF_DUT_IF) "|F" AF_STR_(AF_FAULT);
    uint32_t h = 2166136261u;
    for (uint8_t i = 0; id[i]; ++i) { h ^= (uint8_t)id[i]; h *= 16777619u; }
    return h;
}

void af_state_setup() {
    if (g_build_tag != build_tag()) { g_af_state.magic = 0; g_build_tag = build_tag(); }   // other firmware: reinit
    af_state_boot(g_af_state);
}

uint32_t af_irq_save() { uint32_t p = __get_PRIMASK(); __disable_irq(); return p; }
void af_irq_restore(uint32_t p) { __set_PRIMASK(p); }

void af_patch_diag(uint8_t* r, uint8_t len) {
    if (DUT_WDT && len == af_dut::MAX_REPLY_BYTES && r[0] == af_dut::DIAG_SYNC) {
        r[6] |= 2; uint8_t x = 0; for (uint8_t i = 1; i <= 9; ++i) x ^= r[i]; r[10] = x;
    }
}

void af_do_effect(uint8_t fx) {          // the fault is already recorded (D-19)
    switch (fx) {
        case AF_FX_HANG:  for (;;) { __asm__ __volatile__(""); }       // while(1); interrupts stay ENABLED
        case AF_FX_STALL_2000MS: { const uint32_t t = millis(); while ((uint32_t)(millis() - t) < af_dut::STALL_MS_F2) { } break; }
        case AF_FX_RESET: NVIC_SystemReset(); for (;;) { }            // reset in a few microseconds (no 50 ms wait)
        default: break;
    }
}

#if DUT_WDT
static IWDG_HandleTypeDef g_iwdg;
void af_wdt_start() {
    // LSI ~32 kHz nominal (F4 LSI is 17-47 kHz, NOT calibrated: timeout is ~0.7-1.9 s). /32 -> ~1 kHz, reload 1000.
    g_iwdg.Instance = IWDG; g_iwdg.Init.Prescaler = IWDG_PRESCALER_32; g_iwdg.Init.Reload = 1000;
    HAL_IWDG_Init(&g_iwdg);
}
void af_wdt_kick() { HAL_IWDG_Refresh(&g_iwdg); }
#else
void af_wdt_start() {}
void af_wdt_kick() {}
#endif
