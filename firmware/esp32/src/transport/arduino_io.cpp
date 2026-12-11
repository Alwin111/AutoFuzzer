#include <Arduino.h>
#include <Wire.h>
#include "arduino_io.h"
#include "config/pins.h"

namespace transport {
namespace {
struct Serial2Io : ByteIO {
    void open(uint32_t baud) override { Serial2.end(); Serial2.setRxBufferSize(512); Serial2.begin(baud, SERIAL_8N1, pins::UART_RX2, pins::UART_TX2); }
    void close() override { Serial2.end(); }
    int rx_available() override { return Serial2.available(); }
    int rx_read() override { return Serial2.read(); }
    size_t tx_free() override { return (size_t)Serial2.availableForWrite(); }
    size_t tx_write(const uint8_t* p, size_t n) override { return Serial2.write(p, n); }
};
struct WireBus : I2cBus {
    bool open(uint32_t hz) override { Wire.begin(pins::I2C_SDA, pins::I2C_SCL); Wire.setClock(hz); return true; }
    uint8_t write(uint8_t addr, const uint8_t* p, size_t n) override { Wire.beginTransmission(addr); Wire.write(p, n); return Wire.endTransmission(); }
    size_t read(uint8_t addr, uint8_t* out, size_t n) override {
        const size_t got = Wire.requestFrom((int)addr, (int)n);
        size_t i = 0; while (i < got && Wire.available()) out[i++] = (uint8_t)Wire.read();
        return i;
    }
};
Serial2Io g_s2; WireBus g_wire;
}
ByteIO& serial2_io() { return g_s2; }
I2cBus& wire_bus() { return g_wire; }
}
