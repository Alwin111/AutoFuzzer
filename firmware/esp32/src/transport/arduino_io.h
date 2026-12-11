// transport/arduino_io.h -- Arduino adaptors for the transport interfaces (Serial2, Wire). COMPILED only.
#ifndef AF_TRANSPORT_ARDUINO_IO_H
#define AF_TRANSPORT_ARDUINO_IO_H
#include "transport.h"
namespace transport {
ByteIO& serial2_io();      // Serial2, RX=GPIO16 TX=GPIO17 (config/pins.h), 512 B RX buffer
I2cBus& wire_bus();        // Wire on SDA=21 SCL=22
}
#endif
