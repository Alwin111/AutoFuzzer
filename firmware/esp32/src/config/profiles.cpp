#include "profiles.h"

struct Entry { Profile p; Iface iface; };
//                         id                 rate     int  rto  thb  max ovr  addr
// nucleo_spi: nominal 100 kHz (lead's Nucleo wiring, 3.3 V direct). The spec D-17 default of 1 MHz is NOT used until an
// analyzer capture verifies it (HW-14); it is reachable only through -DAF_SPI_CLOCK_HZ=1000000 (+ -DAF_SPI_ANALYZER_FS_HZ).
// run_start logs the transport's ACTUAL clock (runner.cpp), so this nominal value can never mislabel a 1 MHz build.
static const Entry kTable[] = {
    { { "uno_uart",         9600,    100, 40, 350, 32, 45, 0    }, Iface::UART },
    { { "uno_i2c",          100000,  50,  20, 350, 16, 24, 0x10 }, Iface::I2C  },
    { { "nucleo_uart",      115200,  50,  20, 350, 32, 45, 0    }, Iface::UART },
    { { "nucleo_uart_9600", 9600,    100, 40, 350, 32, 45, 0    }, Iface::UART },
    { { "nucleo_spi",       100000,  50,  20, 350, 32, 45, 0    }, Iface::SPI  },
    { { "nucleo_i2c",       100000,  50,  20, 350, 16, 24, 0x10 }, Iface::I2C  },
    { { "nano_uart",        9600,    100, 40, 350, 32, 45, 0    }, Iface::UART },
    { { "nano_i2c",         100000,  50,  20, 350, 16, 24, 0x10 }, Iface::I2C  },
    { { "esp32_uart",       115200,  50,  20, 350, 32, 45, 0    }, Iface::UART },
};
static const uint8_t kCount = sizeof(kTable) / sizeof(kTable[0]);

static bool str_eq(const char* a, const char* b) {
    while (*a && *a == *b) { ++a; ++b; }
    return *a == *b;
}
uint8_t profile_count() { return kCount; }
const Profile* profile_at(uint8_t i) { return i < kCount ? &kTable[i].p : nullptr; }
const Profile* profile_get(const char* id) {
    if (id == nullptr) return nullptr;
    for (uint8_t i = 0; i < kCount; ++i) if (str_eq(kTable[i].p.id, id)) return &kTable[i].p;
    return nullptr;
}
Iface profile_iface(const Profile* p) {
    for (uint8_t i = 0; i < kCount; ++i) if (&kTable[i].p == p) return kTable[i].iface;
    return Iface::UART;
}
bool profile_valid(const Profile& p) {
    return p.id != nullptr && p.rate > 0 && p.max_payload > 0 && p.max_payload <= 32 &&
           p.overlength_len > p.max_payload && p.overlength_len <= AF_PAYLOAD_LIMIT &&
           p.reply_timeout_ms > 0 && p.t_hb_ms > 0 && p.interval_ms >= p.reply_timeout_ms;
}
uint32_t uart_frame_time_us(uint32_t bytes, uint32_t baud) {
    if (baud == 0) return 0;
    return (uint32_t)(((uint64_t)bytes * 10u * 1000000u) / baud);
}
bool profile_interval_sufficient(const Profile& p, uint32_t margin_ms) {
    if (profile_iface(&p) != Iface::UART) return p.interval_ms >= p.reply_timeout_ms;
    const uint32_t frame_us = uart_frame_time_us((uint32_t)AF_FRAME_OVERHEAD + p.overlength_len, p.rate);
    return (uint32_t)p.interval_ms * 1000u >= AF_DUT_INTERBYTE_TIMEOUT_MS * 1000u + frame_us + margin_ms * 1000u;
}
