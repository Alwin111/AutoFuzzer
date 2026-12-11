# Fixes applied (all re-tested on hardware, not only on the host)

1. **Heartbeat age wrap (ESP32)** - `firmware/esp32/src/core/oracle.cpp` `heartbeat_age_us()`; runner uses it for liveness age; native test `test_hb_edge_newer_than_now_is_alive_not_wrapped`.
   Hardware effect: false HEARTBEAT_LOSS 30/99 -> 0.
2. **Nucleo system clock from ST-LINK HSE** - `firmware/dut/stm32/src/clock.cpp` (overrides the core's weak `SystemClock_Config`; HSI fallback if HSE does not start).
   Hardware effect: heartbeat period 97.5 ms -> 100.0 ms (ESP32 HBRAW min/max 99991/100001 us). RCC_CR shows HSEON/HSERDY/HSEBYP, PLLSRC=HSE.
3. **Backwards-step-safe time arithmetic in the shared DUT parser** - `firmware/dut/common/af_dut_protocol.h` `elapsed_us()`; Nucleo UART loop samples `micros()` before masking interrupts; native test `test_dut_clock_step_back_mid_frame_is_not_a_timeout`.
   Hardware effect: known-valid frame replies 3/20 -> 40/40.
4. **Same fix in the SPI slave model stale expiry** - `firmware/dut/avr/src/af_spi_slave_model.h` (host model test 73 checks, 0 failed).
   Hardware effect (seed 3235823838, 200 packets): SILENT_GAP 22 -> 0.
5. Experiments reverted: polled USART TX (no effect), temporary timing instrumentation (removed).

Not changed: the default `nucleo_uart` profile (115200) still disagrees with the 9600 Nucleo firmware; the Uno-era `AfHeartbeat` helper.
