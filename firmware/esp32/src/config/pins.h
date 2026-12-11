// config/pins.h -- single source of truth for controller pins (spec 8.4). Arduino-free (plain constexpr).
// GPIO numbers are conditional on the physical board/revision check in Stage 0 (HW evidence: NOT TESTED).
#ifndef AF_CONFIG_PINS_H
#define AF_CONFIG_PINS_H
#include <stdint.h>
namespace pins {
constexpr uint8_t I2C_SDA = 22, I2C_SCL = 21;          // OLED + DUT I2C (shared, NC-05)
constexpr uint8_t UART_TX2 = 16, UART_RX2 = 17;        // Serial2
constexpr uint8_t HEARTBEAT_IN = 26;
constexpr uint8_t SPI_SCK = 18, SPI_MISO = 19, SPI_MOSI = 23, SPI_CS = 5;
constexpr uint8_t LED_PASS = 2, LED_FAIL = 4, LED_ACTIVE = 15;
constexpr uint8_t BUZZER = 32;
constexpr uint8_t BTN_UP = 12, BTN_DOWN = 13, BTN_BACK = 14, BTN_SELECT = 25;
constexpr uint8_t DUT_RST = 33;

// Avoid list (spec 8.4): 0,1,3 boot/USB-UART; 6-11 flash; 27 prototype ground-short; 34-39 input-only/no pull-ups.
constexpr bool forbidden(uint8_t p) {
    return p == 0 || p == 1 || p == 3 || (p >= 6 && p <= 11) || p == 27 || (p >= 34 && p <= 39);
}
// Pins that must be distinct. SDA/SCL are one function each; shared use with the OLED is by address, not by pin.
constexpr uint8_t kAll[] = { I2C_SDA, I2C_SCL, UART_TX2, UART_RX2, HEARTBEAT_IN, SPI_SCK, SPI_MISO, SPI_MOSI, SPI_CS,
                             LED_PASS, LED_FAIL, LED_ACTIVE, BUZZER, BTN_UP, BTN_DOWN, BTN_BACK, BTN_SELECT, DUT_RST };
constexpr uint8_t kCount = sizeof(kAll) / sizeof(kAll[0]);
constexpr bool pin_unique_from(uint8_t i, uint8_t j) {
    return i >= kCount ? true
         : j >= kCount ? pin_unique_from((uint8_t)(i + 1), (uint8_t)(i + 2))
         : (kAll[i] != kAll[j]) && pin_unique_from(i, (uint8_t)(j + 1));
}
constexpr bool none_forbidden(uint8_t i) { return i >= kCount ? true : (!forbidden(kAll[i]) && none_forbidden((uint8_t)(i + 1))); }
static_assert(pin_unique_from(0, 1), "config/pins.h: a GPIO is assigned twice");
static_assert(none_forbidden(0), "config/pins.h: a forbidden GPIO is used");
}  // namespace pins
#endif
