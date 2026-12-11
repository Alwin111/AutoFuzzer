// transport/arduino_spi.h -- Arduino SPI adaptor (VSPI, SCK 18 MISO 19 MOSI 23, manual CS GPIO5). COMPILED only.
#ifndef AF_TRANSPORT_ARDUINO_SPI_H
#define AF_TRANSPORT_ARDUINO_SPI_H
#include "spi_transport.h"
namespace transport { SpiBus& arduino_spi_bus(); }
#endif
