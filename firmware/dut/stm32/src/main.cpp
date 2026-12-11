// AutoFuzzer STM32 Nucleo DUT -- reference firmware (spec 9.4, 9.4.3, 19.1, NC-01/04/05/06/07/08).
// One source tree; envs nucleo_uart / nucleo_spi / nucleo_i2c / nucleo_all select -DAF_DUT_IF=UART|SPI|I2C|ALL; tools/build_dut.py
// injects -DAF_FAULT=0..5 -DAF_DUT_IF -DAF_BOARD=NUCLEO. Fault builds are SYNTHETIC and disclosed (spec 9.4.2).
// STATUS: COMPILED / HOST_TESTED only; NOT run on hardware. Board identity NUCLEO-F446RE is lead-stated, not verified (NC-01).
// Structure: faults.cpp (state, effects, IWDG) | heartbeat.cpp (TIM7 ISR) | uart_dut.cpp | spi_dut.cpp | i2c_dut.cpp,
// logic in af_stm32_logic.h (host-tested) and the shared parser firmware/dut/common/af_dut_protocol.h.
#include "af_stm32_config.h"

#if AF_MANUAL_TRIGGER
#include "af_trigger_frames.h"                           // from firmware/dut/avr/src (-I../avr/src)
const uint8_t* af_trigger_bytes(uint8_t* n, uint8_t maxp) {
    static uint8_t f[64];
    *n = af_build_trigger(AF_FAULT, maxp, 0x1234, f);    // seq 0x1234: no 0xA5 byte (DL-C02)
    return f;
}
static void manual_trigger() {
    static bool armed = true;
    const bool low = (digitalRead(AF_PIN_USER_BTN) == LOW);
    if (low && armed) { armed = false; af_uart_manual_trigger(); af_spi_manual_trigger(); af_i2c_manual_trigger(); }
    else if (!low) armed = true;
}
#endif

void setup() {
    af_state_setup();                                    // before any interface can parse a frame
    af_hb_setup();                                       // PB5 low, TIM7 100 ms
#if AF_MANUAL_TRIGGER
    pinMode(AF_PIN_USER_BTN, INPUT_PULLUP);
#endif
    af_wdt_start();
    af_uart_setup();
    af_spi_setup();
    af_i2c_setup();
}

void loop() {
    ++g_loop_progress;                                   // heartbeat gate input (heartbeat.cpp)
    af_wdt_kick();
    af_uart_poll();
    af_spi_poll();
    af_i2c_poll();
#if AF_MANUAL_TRIGGER
    manual_trigger();
#endif
}
