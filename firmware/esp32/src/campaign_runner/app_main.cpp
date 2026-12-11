// campaign_runner/app_main.cpp -- Arduino glue: wires hardware to the pure App (spec 9.9). COMPILED only (no hardware run).
#include <Arduino.h>
#include "esp_task_wdt.h"
#include "esp_timer.h"
#include "app_main.h"
#include "app.h"
#include "config/pins.h"
#include "config/build_flags.h"
#include "logging/event_logger.h"
#include "monitoring/heartbeat_isr.h"
#include "transport/uart_transport.h"
#include "transport/i2c_transport.h"
#include "transport/spi_transport.h"
#include "transport/arduino_spi.h"
#include "transport/arduino_io.h"
#include "ui/indicators.h"
#include "ui/oled_ui.h"
#include "ui/ui_config.h"

#if defined(AF_MEASUREMENT_BUILD)
#define AF_FLAGS_STR "MEASUREMENT"
#elif defined(AF_TEST_BUILD)
#define AF_FLAGS_STR "TEST"
#else
#define AF_FLAGS_STR "UNSPECIFIED"
#endif

static transport::UartTransport g_uart(transport::serial2_io());
static transport::I2cTransport  g_i2c(transport::wire_bus());
static transport::SpiTransport  g_spi(transport::arduino_spi_bus());
static DutReset g_reset;
static FailureStore g_store;
static app::App g_app;
#ifdef AF_TEST_BUILD
static bool g_fakehb = false, g_fakehb_stall = false; static uint64_t g_fake_next_us = 0; static uint8_t g_fake_level = 0;
#endif

static void reset_pin(void*, bool asserted) { digitalWrite(pins::DUT_RST, asserted ? HIGH : LOW); }   // FET gate; DUT RESET is never driven high
static size_t sink_write(void*, const uint8_t* p, size_t n) { return Serial.write(p, n); }
static size_t sink_room(void*) { return (size_t)Serial.availableForWrite(); }
static void on_run(void*, bool active, int verdict) {
    indicators::run_state(active, verdict);
    oled_ui::display_on(!active);                       // display off during runs; results shown after
}
static void fakehb_ctl(void*, bool on, bool stalled) {
#ifdef AF_TEST_BUILD
    if (on && !g_fakehb) heartbeat_end(); else if (!on && g_fakehb) heartbeat_begin(pins::HEARTBEAT_IN);
    g_fakehb = on; g_fakehb_stall = stalled; g_fake_next_us = (uint64_t)esp_timer_get_time();
#else
    (void)on; (void)stalled;
#endif
}

void app_setup() {
    // safe pin states first (spec 9.9 step 1)
    pinMode(pins::DUT_RST, OUTPUT); digitalWrite(pins::DUT_RST, LOW);
    indicators::begin();
    Serial.setTxBufferSize(4096);
    Serial.begin(AF_LOG_BAUD);
    static const evlog::Sink sink = {nullptr, sink_write, sink_room};
    evlog::init(sink);
    Serial.printf("AutoFuzzer fw=%s git=%s flags=%s\n", AF_FW_VERSION, AF_GIT_HASH, AF_FLAGS_STR);   // preamble: not a '{' line
    static const DutReset::Pin rp = {nullptr, reset_pin};
    g_reset.init(rp);
    heartbeat_begin(pins::HEARTBEAT_IN);
    oled_ui::begin();                                   // absent display is not an error
    app::Hooks h; memset(&h, 0, sizeof(h));
    h.uart = &g_uart; h.i2c = &g_i2c; h.spi = &g_spi; h.reset = &g_reset; h.hb = &heartbeat_ring(); h.store = &g_store;
#ifdef AF_TEST_BUILD
    h.test_build = true;
#else
    h.test_build = false;
#endif
    h.on_run = on_run; h.fakehb = fakehb_ctl; h.fw = AF_FW_VERSION; h.git = AF_GIT_HASH; h.flags = AF_FLAGS_STR;
    g_app.init(h);
    esp_task_wdt_init(5, true); esp_task_wdt_add(NULL);   // 5 s task watchdog on the main task
}

void app_loop() {
    const uint64_t now = (uint64_t)esp_timer_get_time();
    esp_task_wdt_reset();
    for (int i = 0; i < 64 && Serial.available() > 0; ++i) g_app.on_byte((char)Serial.read(), now);   // bounded per loop
    switch (indicators::poll_buttons(now)) {
        case indicators::SELECT: g_app.exec_line("START", 5, now); break;
        case indicators::BACK: g_app.exec_line("STOP", 4, now); break;
        default: break;
    }
#ifdef AF_TEST_BUILD
    if (g_fakehb && !g_fakehb_stall && now >= g_fake_next_us) { g_fake_level ^= 1; heartbeat_ring().push_from_isr(now, g_fake_level); g_fake_next_us += 100000u; }   // ISR detached while FAKEHB is on
#endif
    g_app.tick(now);
    oled_ui::show(g_app.run().active() ? "RUN" : "IDLE", "", "", now);
}
