// af_stm32_config.h -- build-time selection, pin map and shared declarations for the Nucleo DUT (spec 9.4, NC-01).
// STATUS: COMPILED / HOST_TESTED only; nothing here has run on hardware. The board identity (NUCLEO-F446RE) is
// LEAD-STATED, NOT VERIFIED (NC-01): every alternate function below was checked only against the installed
// STM32duino pin tables (see decision_log DL-N01), not against the printed ST datasheet.
#ifndef AF_STM32_CONFIG_H
#define AF_STM32_CONFIG_H
#include <Arduino.h>
#include <stdint.h>

#define AF_CAT_(a, b) a##b
#define AF_CAT(a, b) AF_CAT_(a, b)
#define AF_IFTOK_UART 1
#define AF_IFTOK_SPI 2
#define AF_IFTOK_I2C 3
#define AF_IFTOK_ALL 4
#define AF_BDTOK_NUCLEO 1

#ifndef AF_FAULT
#error "AF_FAULT must be defined (-DAF_FAULT=0..5); build via tools/build_dut.py"
#endif
#ifndef AF_DUT_IF
#error "AF_DUT_IF must be defined (UART|SPI|I2C|ALL); build via tools/build_dut.py"
#endif
#ifndef AF_BOARD
#error "AF_BOARD must be defined (NUCLEO); build via tools/build_dut.py"
#endif
#if (AF_FAULT < 0) || (AF_FAULT > 5)
#error "AF_FAULT must be 0..5"
#endif
#if AF_CAT(AF_BDTOK_, AF_BOARD) != 1
#error "AF_BOARD must be NUCLEO for the STM32 DUT"
#endif
#if AF_CAT(AF_IFTOK_, AF_DUT_IF) == 1
#define AF_USE_UART 1
#define AF_USE_SPI 0
#define AF_USE_I2C 0
#elif AF_CAT(AF_IFTOK_, AF_DUT_IF) == 2
#define AF_USE_UART 0
#define AF_USE_SPI 1
#define AF_USE_I2C 0
#elif AF_CAT(AF_IFTOK_, AF_DUT_IF) == 3
#define AF_USE_UART 0
#define AF_USE_SPI 0
#define AF_USE_I2C 1
#elif AF_CAT(AF_IFTOK_, AF_DUT_IF) == 4
#define AF_USE_UART 1                 // combined build for the lead's combined-campaign test (EXTENSION of spec 9.1):
#define AF_USE_SPI 1                  // all three interfaces + heartbeat active at once, each with its own parser,
#define AF_USE_I2C 1                  // ONE shared .noinit AfState (fcount/fseq/boot are board-wide).
#else
#error "AF_DUT_IF must be UART, SPI, I2C or ALL for the Nucleo DUT"
#endif

// Per-interface profile payload limits (decision D-18: 32 UART/SPI, 16 I2C).
#define AF_PAYLOAD_UART 32
#define AF_PAYLOAD_SPI  32
#define AF_PAYLOAD_I2C  16

#ifndef DUT_DEBUG
#define DUT_DEBUG 0                   // no printing anywhere (spec 9.4.1)
#endif
#ifndef DUT_WDT
#define DUT_WDT 0                     // 1 = IWDG, ~1 s, optional reset-type tests; DIAG flags bit1
#endif
#ifndef AF_MANUAL_TRIGGER
#define AF_MANUAL_TRIGGER 0           // 1 = user button B1 (PC13, active low) injects the HW-12 trigger frame
#endif
#ifndef AF_HB_GATED
#define AF_HB_GATED 1                 // 1 = timer-ISR heartbeat toggles only while the main loop progresses (see heartbeat.cpp)
#endif
#ifndef AF_I2C_INTERNAL_PULLUPS
#define AF_I2C_INTERNAL_PULLUPS 0     // NC-06: OFF by default; 1 = bench-only internal ~40k pull-ups on PB8/PB9
#endif
#ifndef AF_SPI_CS_PULLUP
#define AF_SPI_CS_PULLUP 1            // internal pull-up on PB6 (CS) so a floating CS cannot make the DUT drive MISO
#endif
#ifndef AF_FW_VERSION
#define AF_FW_VERSION "unknown"
#endif
#ifndef AF_GIT_HASH
#define AF_GIT_HASH "unknown"
#endif

// ---- pin map (lead-specified; 3.3 V signalling, direct wiring) -----------------------------------------------------
//  UART  USART3  PC10=TX (-> ESP32 GPIO16 RX), PC11=RX (<- ESP32 GPIO17 TX), AF7, 9600 8N1   (Morpho CN7: PC10, PC11)
//  SPI   SPI1    PA5=SCK(D13, also LD2), PA6=MISO(D12), PA7=MOSI(D11) AF5; PB6=CS input (D10), software NSS, EXTI6
//  I2C   I2C3    PA8=SCL (D7), PB4=SDA (D5), AF4 open-drain, own address 0x10, 100 kHz
//  Heartbeat     PB5 (D4) output, TIM7 update ISR, 100 ms half period
#define AF_PIN_HB        PB5
#define AF_PIN_SPI_CS    PB6
#define AF_PIN_USER_BTN  PC13
static const uint8_t  AF_I2C_ADDR = 0x10;
static const uint32_t AF_UART_BAUD = 9600;            // NC-04 matched profile (the old 115200 text of 9.4.3 is superseded)

// ---- shared services (faults.cpp / heartbeat.cpp) ------------------------------------------------------------------
#include "af_dut_protocol.h"
extern AfState g_af_state;                            // .noinit ground-truth state (D-19), retention NOT assumed
void af_state_setup();                                // build-tag check + af_state_boot()
void af_patch_diag(uint8_t* reply, uint8_t len);      // DIAG flags bit1 (watchdog) + XOR recompute
void af_do_effect(uint8_t fx);                        // HANG/RESET never return; STALL returns after 2000 ms
void af_wdt_start();
void af_wdt_kick();
void af_hb_setup();
extern volatile uint32_t g_loop_progress;             // incremented once per loop() iteration (heartbeat gate input)
uint32_t af_irq_save();                               // PRIMASK save/disable
void     af_irq_restore(uint32_t primask);

// ---- per-interface glue (each file is empty unless its interface is compiled in) -----------------------------------
void af_uart_setup();  void af_uart_poll();  void af_uart_manual_trigger();
void af_spi_setup();   void af_spi_poll();   void af_spi_manual_trigger();
void af_i2c_setup();   void af_i2c_poll();   void af_i2c_manual_trigger();
#endif
