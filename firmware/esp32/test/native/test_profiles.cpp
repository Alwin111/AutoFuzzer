#include "test_logger_fmt_sim.h"
#include "test_spi_mock.h"
static void test_profile_table_matches_spec_section6(void) {
    struct E { const char* id; uint32_t rate; uint16_t itv, rto; uint8_t mx, ov, addr; Iface f; } e[] = {
        {"uno_uart", 9600, 100, 40, 32, 45, 0, Iface::UART}, {"uno_i2c", 100000, 50, 20, 16, 24, 0x10, Iface::I2C},
        {"nucleo_uart", 115200, 50, 20, 32, 45, 0, Iface::UART}, {"nucleo_uart_9600", 9600, 100, 40, 32, 45, 0, Iface::UART},
        {"nucleo_spi", 100000, 50, 20, 32, 45, 0, Iface::SPI}, {"nucleo_i2c", 100000, 50, 20, 16, 24, 0x10, Iface::I2C},
        {"nano_uart", 9600, 100, 40, 32, 45, 0, Iface::UART}, {"nano_i2c", 100000, 50, 20, 16, 24, 0x10, Iface::I2C},
        {"esp32_uart", 115200, 50, 20, 32, 45, 0, Iface::UART} };
    TEST_ASSERT_EQUAL_UINT8(9, profile_count());
    for (size_t i = 0; i < 9; ++i) {
        const Profile* p = profile_get(e[i].id); TEST_ASSERT_NOT_NULL(p);
        TEST_ASSERT_EQUAL_UINT32(e[i].rate, p->rate); TEST_ASSERT_EQUAL_UINT16(e[i].itv, p->interval_ms);
        TEST_ASSERT_EQUAL_UINT16(e[i].rto, p->reply_timeout_ms); TEST_ASSERT_EQUAL_UINT16(350, p->t_hb_ms);
        TEST_ASSERT_EQUAL_UINT8(e[i].mx, p->max_payload); TEST_ASSERT_EQUAL_UINT8(e[i].ov, p->overlength_len);
        TEST_ASSERT_EQUAL_UINT8(e[i].addr, p->i2c_addr); TEST_ASSERT_TRUE(profile_iface(p) == e[i].f);
        TEST_ASSERT_TRUE(profile_valid(*p));
        TEST_ASSERT_TRUE(profile_interval_sufficient(*p, 0));
    }
}
static void test_profile_unknown_returns_null_ut13(void) {
    TEST_ASSERT_NULL(profile_get("uno")); TEST_ASSERT_NULL(profile_get("")); TEST_ASSERT_NULL(profile_get(nullptr));
    TEST_ASSERT_NULL(profile_get("uno_uart ")); TEST_ASSERT_NULL(profile_at(200));
}
static void test_pacing_arithmetic_ut13(void) {
    TEST_ASSERT_UINT32_WITHIN(100, 53100, uart_frame_time_us(51, 9600));
    TEST_ASSERT_UINT32_WITHIN(100, 4200, uart_frame_time_us(4, 9600));
    TEST_ASSERT_UINT32_WITHIN(100, 4400, uart_frame_time_us(51, 115200));
    TEST_ASSERT_UINT32_WITHIN(100, 350, uart_frame_time_us(4, 115200));
    TEST_ASSERT_EQUAL_UINT32(0, uart_frame_time_us(51, 0));
    Profile p = *profile_get("uno_uart"); p.interval_ms = 60;                 // 30 + 53.1 ms needs > 83 ms
    TEST_ASSERT_FALSE(profile_interval_sufficient(p, 0));
}
static void test_profile_valid_rejects_bad(void) {
    Profile p = *profile_get("uno_uart");
    p.overlength_len = p.max_payload; TEST_ASSERT_FALSE(profile_valid(p));
    p = *profile_get("uno_uart"); p.max_payload = 0; TEST_ASSERT_FALSE(profile_valid(p));
    p = *profile_get("uno_uart"); p.rate = 0; TEST_ASSERT_FALSE(profile_valid(p));
}
static void test_board_profile_refuses_unknown(void) {
    TEST_ASSERT_NULL(board_profile_get("raspberry")); TEST_ASSERT_NULL(board_profile_get(nullptr));
    const BoardProfile* uno = board_profile_get("uno"); TEST_ASSERT_NOT_NULL(uno);
    TEST_ASSERT_EQUAL_UINT16(5000, uno->logic_mv); TEST_ASSERT_FALSE(uno->identity_verified);   // no evidence recorded
    TEST_ASSERT_TRUE(board_allows_profile(*uno, "uno_uart")); TEST_ASSERT_FALSE(board_allows_profile(*uno, "nucleo_spi"));
    TEST_ASSERT_FALSE(board_allows_profile(*uno, "uno_spi")); TEST_ASSERT_NULL(profile_get("uno_spi"));     // NC-13: Uno-SPI extension builds exist but are unused; no profile
    TEST_ASSERT_TRUE(board_from_profile_id("nucleo_spi") == BoardId::NUCLEO);
    TEST_ASSERT_TRUE(board_from_profile_id("bogus") == BoardId::UNKNOWN);
    TEST_ASSERT_FALSE(board_profile_get("nucleo")->identity_verified);   // NC-01
    // every profile belongs to exactly one board
    for (uint8_t i = 0; i < profile_count(); ++i) TEST_ASSERT_TRUE(board_from_profile_id(profile_at(i)->id) != BoardId::UNKNOWN);
}
// UT-16: the static_asserts in config/pins.h already guarantee uniqueness / no forbidden pins at COMPILE time.
static void test_pins_ut16(void) {
    TEST_ASSERT_EQUAL_UINT8(26, pins::HEARTBEAT_IN); TEST_ASSERT_EQUAL_UINT8(33, pins::DUT_RST);
    TEST_ASSERT_EQUAL_UINT8(16, pins::UART_RX2); TEST_ASSERT_EQUAL_UINT8(17, pins::UART_TX2);
    for (uint8_t i = 0; i < pins::kCount; ++i) {
        TEST_ASSERT_FALSE(pins::forbidden(pins::kAll[i]));
        for (uint8_t j = (uint8_t)(i + 1); j < pins::kCount; ++j) TEST_ASSERT_NOT_EQUAL(pins::kAll[i], pins::kAll[j]);
    }
    TEST_ASSERT_TRUE(pins::forbidden(27)); TEST_ASSERT_TRUE(pins::forbidden(34)); TEST_ASSERT_TRUE(pins::forbidden(6));
    TEST_ASSERT_EQUAL_UINT8(0, AF_BUZZER_MODE);       // default NONE
}
// Nucleo target (lead's change, 2026-12-10): SPI 100 kHz, never 1 MHz by default; link is 3.3 V direct.
static void test_nucleo_profiles_after_target_change(void) {
    const Profile* s = profile_get("nucleo_spi"); TEST_ASSERT_NOT_NULL(s);
    TEST_ASSERT_EQUAL_UINT32(100000, s->rate); TEST_ASSERT_TRUE(profile_iface(s) == Iface::SPI);
    TEST_ASSERT_EQUAL_UINT32(9600, profile_get("nucleo_uart_9600")->rate);          // lead's link: USART3 9600 8N1
    TEST_ASSERT_EQUAL_UINT32(100000, profile_get("nucleo_i2c")->rate); TEST_ASSERT_EQUAL_UINT8(0x10, profile_get("nucleo_i2c")->i2c_addr);
    const BoardProfile* n = board_profile_get("nucleo"); TEST_ASSERT_NOT_NULL(n);
    TEST_ASSERT_EQUAL_UINT16(3300, n->logic_mv); TEST_ASSERT_FALSE(n->identity_verified);   // identity still unverified (NC-01)
    TEST_ASSERT_TRUE(board_allows_profile(*n, "nucleo_spi")); TEST_ASSERT_TRUE(board_allows_profile(*n, "nucleo_uart_9600"));
    TEST_ASSERT_TRUE(AF_SPI_CLOCK_HZ <= 100000u || AF_SPI_ANALYZER_FS_HZ != 0);        // default build never claims 1 MHz without analyzer fs
}
// DL-C04: run_start `rate` equals the transport's real clock, not Profile::rate.
static void test_run_start_logs_actual_spi_clock(void) {
    Rig r; MockSpiSlave m; transport::SpiTransport spi(m); const char* e = "";
    auto c = r.cfg("nucleo_spi", 4, 5); c.iface = Iface::SPI; c.iface_name = "spi"; c.board = "nucleo";
    TEST_ASSERT_TRUE(r.run.start(c, r.deps(&spi), now_us(), &e));
    r.step(5);
    auto v = lines_of(r.sink.out); TEST_ASSERT_TRUE(!v.empty());
    TEST_ASSERT_EQUAL_STRING("run_start", jstr(v.front(), "ev").c_str());
    TEST_ASSERT_EQUAL_UINT32(spi.clock_hz(), (uint32_t)jnum(v.front(), "rate"));
    TEST_ASSERT_EQUAL_UINT32(AF_SPI_CLOCK_HZ, (uint32_t)jnum(v.front(), "rate"));
    TEST_ASSERT_EQUAL_UINT32(m.hz, (uint32_t)jnum(v.front(), "rate"));              // what the bus was really opened with
    TEST_ASSERT_EQUAL_UINT32(100000, (uint32_t)jnum(v.front(), "rate"));
    // a profile whose nominal rate differs must not leak into the log
    Profile fake = *profile_get("nucleo_spi"); fake.rate = 1000000;
    Rig r2; MockSpiSlave m2; transport::SpiTransport spi2(m2); auto c2 = r2.cfg("nucleo_spi", 4, 5); c2.profile = &fake; c2.iface = Iface::SPI; c2.iface_name = "spi";
    TEST_ASSERT_TRUE(r2.run.start(c2, r2.deps(&spi2), now_us(), &e)); r2.step(5);
    auto v2 = lines_of(r2.sink.out); TEST_ASSERT_EQUAL_UINT32(AF_SPI_CLOCK_HZ, (uint32_t)jnum(v2.front(), "rate"));
}
static void test_run_start_rate_uart_is_baud(void) {
    Rig r; const char* e = ""; auto c = r.cfg("nucleo_uart_9600", 4, 5); c.board = "nucleo";
    TEST_ASSERT_TRUE(r.run.start(c, r.deps(), now_us(), &e)); r.step(5);
    auto v = lines_of(r.sink.out); TEST_ASSERT_EQUAL_UINT32(9600, (uint32_t)jnum(v.front(), "rate"));
}
void run_profile_tests() {
    RUN_TEST(test_nucleo_profiles_after_target_change);
    RUN_TEST(test_run_start_logs_actual_spi_clock);
    RUN_TEST(test_run_start_rate_uart_is_baud);
    RUN_TEST(test_profile_table_matches_spec_section6);
    RUN_TEST(test_profile_unknown_returns_null_ut13);
    RUN_TEST(test_pacing_arithmetic_ut13);
    RUN_TEST(test_profile_valid_rejects_bad);
    RUN_TEST(test_board_profile_refuses_unknown);
    RUN_TEST(test_pins_ut16);
}
