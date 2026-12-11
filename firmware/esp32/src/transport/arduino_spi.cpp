#include <Arduino.h>
#include <SPI.h>
#include "esp_timer.h"
#include "arduino_spi.h"
#include "config/pins.h"

namespace transport {
namespace {
struct ArduinoSpi : SpiBus {
    SPIClass spi{VSPI};
    uint32_t hz = 0; bool opened = false;
    bool open(uint32_t f) override {
        if (opened) spi.end();
        pinMode(pins::SPI_CS, INPUT_PULLUP);                 // GPIO5 is a strapping pin: keep it high from the moment we own it
        digitalWrite(pins::SPI_CS, HIGH); pinMode(pins::SPI_CS, OUTPUT); digitalWrite(pins::SPI_CS, HIGH);
        spi.begin(pins::SPI_SCK, pins::SPI_MISO, pins::SPI_MOSI, -1);   // ss=-1: CS is manual, never the hardware CS
        pinMode(pins::SPI_MISO, INPUT);                      // external 10k pull-up to 3V3 (spec A6)
        hz = f; opened = true; return true;
    }
    void close() override { if (opened) spi.end(); opened = false; pinMode(pins::SPI_CS, INPUT_PULLUP); }
    void cs(bool asserted) override { digitalWrite(pins::SPI_CS, asserted ? LOW : HIGH); }
    bool xfer(const uint8_t* tx, uint8_t* rx, size_t n) override {
        if (!opened || n == 0 || n > 64 || tx == nullptr) return false;
        uint8_t scratch[64], out[64]; memcpy(out, tx, n);
        spi.beginTransaction(SPISettings(hz, MSBFIRST, SPI_MODE0));
        spi.transferBytes(out, rx ? rx : scratch, (uint32_t)n);
        spi.endTransaction(); return true;
    }
    void delay_us(uint32_t us) override { delayMicroseconds(us); }
    uint64_t now_us() override { return (uint64_t)esp_timer_get_time(); }
};
ArduinoSpi g_spi;
}
SpiBus& arduino_spi_bus() { return g_spi; }
}
