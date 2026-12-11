// SPI master transport against a mock NC-07 slave. HOST_TESTED only (no hardware).
#include "test_spi_mock.h"
#include "native_platform.h"
using namespace transport;

static const Profile* spi_prof() { return profile_get("nucleo_spi"); }
static size_t mk_frame(uint8_t* f, uint16_t seq) { uint8_t pl[4] = {1, 2, 3, 4}; return frame_build_valid(f, AF_CMD_DATA, seq, pl, 4); }

static void test_spi_clock_rule(void) {
    TEST_ASSERT_EQUAL_UINT32(100000, spi_max_claimable_hz(0));
    TEST_ASSERT_EQUAL_UINT32(1000000, spi_max_claimable_hz(4000000)); TEST_ASSERT_EQUAL_UINT32(1000000, spi_max_claimable_hz(7999999));
    TEST_ASSERT_EQUAL_UINT32(2000000, spi_max_claimable_hz(8000000)); TEST_ASSERT_EQUAL_UINT32(4000000, spi_max_claimable_hz(24000000));
    TEST_ASSERT_EQUAL_UINT32(4000000, spi_max_claimable_hz(100000000)); TEST_ASSERT_EQUAL_UINT32(250000, spi_max_claimable_hz(1000000));
    TEST_ASSERT_TRUE(spi_clock_permitted(100000, 0)); TEST_ASSERT_FALSE(spi_clock_permitted(100001, 0)); TEST_ASSERT_FALSE(spi_clock_permitted(1000000, 0));
    TEST_ASSERT_TRUE(spi_clock_permitted(1000000, 4000000)); TEST_ASSERT_FALSE(spi_clock_permitted(2000000, 4000000)); TEST_ASSERT_FALSE(spi_clock_permitted(999, 24000000));
    TEST_ASSERT_TRUE(spi_clock_permitted(AF_SPI_CLOCK_HZ, AF_SPI_ANALYZER_FS_HZ));      // build default must be claimable
}
static void test_spi_no_bus_is_not_implemented(void) {
    SpiTransport s; Reply r; Diag d; uint8_t b[2] = {0xA5, 0};
    TEST_ASSERT_TRUE(s.begin(*spi_prof()) == Status::NOT_IMPLEMENTED); TEST_ASSERT_TRUE(s.send(b, 2, 0) == Status::NOT_IMPLEMENTED);
    TEST_ASSERT_TRUE(s.poll(0, r, d) == PollKind::NONE); TEST_ASSERT_TRUE(s.last_error() == Status::NOT_IMPLEMENTED);
}
static void test_spi_status_mapping(void) {
    TEST_ASSERT_TRUE(spi_status_to_transport(SpiStatus::MISO_ALL_FF) == Status::SLAVE_ABSENT); TEST_ASSERT_TRUE(spi_status_to_transport(SpiStatus::MISO_ALL_00) == Status::SLAVE_ABSENT);
    TEST_ASSERT_TRUE(spi_status_to_transport(SpiStatus::NO_READY) == Status::SLAVE_ABSENT); TEST_ASSERT_TRUE(spi_status_to_transport(SpiStatus::STALE_NOT_CLEARED) == Status::BUS_ERROR);
    TEST_ASSERT_TRUE(spi_status_to_transport(SpiStatus::BAD_ARG) == Status::BAD_ARG); TEST_ASSERT_TRUE(spi_status_to_transport(SpiStatus::OK) == Status::OK);
    TEST_ASSERT_EQUAL_STRING("miso_all_ff", spi_status_name(SpiStatus::MISO_ALL_FF)); TEST_ASSERT_EQUAL_STRING("slave_absent", status_name(Status::SLAVE_ABSENT));
}
static void test_spi_preflight_ok_and_bus_discipline(void) {
    MockSpiSlave m; SpiTransport s(m);
    TEST_ASSERT_TRUE(s.begin(*spi_prof()) == Status::OK); TEST_ASSERT_TRUE(s.preflight_passed()); TEST_ASSERT_TRUE(s.spi_status() == SpiStatus::OK);
    TEST_ASSERT_EQUAL_UINT32(AF_SPI_CLOCK_HZ, m.hz); TEST_ASSERT_EQUAL_UINT32(AF_SPI_CLOCK_HZ, s.clock_hz()); TEST_ASSERT_EQUAL_UINT32(0x0102, s.last_diag_boot());
    TEST_ASSERT_EQUAL_INT(0, m.violations); TEST_ASSERT_FALSE(m.cs_low);                       // CS idle high, never double-asserted
    TEST_ASSERT_EQUAL_INT(1, m.n_w);
    TEST_ASSERT_EQUAL_UINT(12, m.r_lens[1]);                                                    // DIAG read = RDY + 11 = 12 bytes
    TEST_ASSERT_EQUAL_UINT(5, m.r_lens[0]); TEST_ASSERT_EQUAL_UINT(5, m.r_lens[2]);
    TEST_ASSERT_EQUAL_UINT32(1, s.stats().w_count);
}
static void test_spi_preflight_failures_classified_as_absence(void) {
    { MockSpiSlave m; m.mode = MockSpiSlave::ABSENT_FF; SpiTransport s(m);
      TEST_ASSERT_TRUE(s.begin(*spi_prof()) == Status::SLAVE_ABSENT); TEST_ASSERT_TRUE(s.spi_status() == SpiStatus::MISO_ALL_FF); TEST_ASSERT_FALSE(s.preflight_passed());
      uint8_t f[16]; size_t n = mk_frame(f, 1); const int w0 = m.n_w;
      TEST_ASSERT_TRUE(s.send(f, n, 0) == Status::NOT_BEGUN); TEST_ASSERT_EQUAL_INT(w0, m.n_w);   // nothing transmitted before preflight passes
      TEST_ASSERT_EQUAL_INT(0, m.violations); }
    { MockSpiSlave m; m.mode = MockSpiSlave::STUCK_LOW; SpiTransport s(m);
      TEST_ASSERT_TRUE(s.begin(*spi_prof()) == Status::SLAVE_ABSENT); TEST_ASSERT_TRUE(s.spi_status() == SpiStatus::MISO_ALL_00); }
    { MockSpiSlave m; m.mode = MockSpiSlave::SILENT_NO_STAGE; SpiTransport s(m);         // all-00 reads, slave "present" but never ready
      TEST_ASSERT_TRUE(s.begin(*spi_prof()) == Status::SLAVE_ABSENT); TEST_ASSERT_TRUE(s.spi_status() == SpiStatus::MISO_ALL_00); }
    { MockSpiSlave m; m.mode = MockSpiSlave::JUNK_NOT_READY; SpiTransport s(m);
      TEST_ASSERT_TRUE(s.begin(*spi_prof()) == Status::SLAVE_ABSENT); TEST_ASSERT_TRUE(s.spi_status() == SpiStatus::NO_READY); }
    { MockSpiSlave m; m.mode = MockSpiSlave::NO_CLEAR; SpiTransport s(m);
      TEST_ASSERT_TRUE(s.begin(*spi_prof()) == Status::BUS_ERROR); TEST_ASSERT_TRUE(s.spi_status() == SpiStatus::STALE_NOT_CLEARED); }
    { MockSpiSlave m; m.mode = MockSpiSlave::BAD_DIAG; SpiTransport s(m);
      TEST_ASSERT_TRUE(s.begin(*spi_prof()) == Status::BUS_ERROR); TEST_ASSERT_TRUE(s.spi_status() == SpiStatus::BAD_REPLY); }
    { MockSpiSlave m; m.mode = MockSpiSlave::GARBAGE_RDY; SpiTransport s(m);
      TEST_ASSERT_TRUE(s.begin(*spi_prof()) == Status::BUS_ERROR); TEST_ASSERT_TRUE(s.spi_status() == SpiStatus::BAD_REPLY); }
    { MockSpiSlave m; m.fail_xfer = true; SpiTransport s(m);
      TEST_ASSERT_TRUE(s.begin(*spi_prof()) == Status::BUS_ERROR); TEST_ASSERT_TRUE(s.spi_status() == SpiStatus::BUS_XFER_FAIL); TEST_ASSERT_EQUAL_INT(0, m.violations); TEST_ASSERT_FALSE(m.cs_low); }
}
static void test_spi_write_then_read_flow(void) {
    MockSpiSlave m; SpiTransport s(m); TEST_ASSERT_TRUE(s.begin(*spi_prof()) == Status::OK);
    uint8_t f[16]; const size_t n = mk_frame(f, 0x0107); Reply r; Diag d; memset(&r, 0, sizeof r);
    const uint64_t t0 = 1000000; m.t = t0; TEST_ASSERT_TRUE(s.send(f, n, t0) == Status::OK);
    TEST_ASSERT_EQUAL_MEMORY(f, m.last_w.data(), n);                                            // verbatim bytes
    const uint64_t wire = ((uint64_t)n * 8u * 1000000u + AF_SPI_CLOCK_HZ - 1) / AF_SPI_CLOCK_HZ;
    TEST_ASSERT_EQUAL_UINT64(t0 + AF_SPI_CS_SETUP_US + wire + AF_SPI_CS_HOLD_US, s.tx_end_us());
    const int r0 = m.n_r; m.t = s.tx_end_us() + 500;
    TEST_ASSERT_TRUE(s.poll(m.t, r, d) == PollKind::NONE); TEST_ASSERT_EQUAL_INT(r0, m.n_r);   // before reply_gap: no read at all
    m.t = s.tx_end_us() + SpiTransport::kReplyGapUs;
    TEST_ASSERT_TRUE(s.poll(m.t, r, d) == PollKind::REPLY); TEST_ASSERT_EQUAL_INT(r0 + 1, m.n_r); TEST_ASSERT_EQUAL_UINT(5, m.r_lens.back());
    TEST_ASSERT_EQUAL_UINT16(0x0107, r.seq); TEST_ASSERT_EQUAL_UINT8(0, r.status); TEST_ASSERT_TRUE(r.valid);
    m.t += 5000; TEST_ASSERT_TRUE(s.poll(m.t, r, d) == PollKind::NONE); TEST_ASSERT_EQUAL_INT(r0 + 1, m.n_r);   // consumed; no further reads
    TEST_ASSERT_EQUAL_INT(0, m.violations);
}
static void test_spi_slow_staging_bounded_rereads(void) {
    MockSpiSlave m; SpiTransport s(m); TEST_ASSERT_TRUE(s.begin(*spi_prof()) == Status::OK);
    uint8_t f[16]; const size_t n = mk_frame(f, 9); Reply r; Diag d; m.t = 50000; m.stage_delay_us = 2500; s.send(f, n, m.t);
    int reads = 0; PollKind k = PollKind::NONE; const int r0 = m.n_r;
    for (int i = 0; i < 40 && k == PollKind::NONE; ++i) { m.t = s.tx_end_us() + 1000 + 500u * i; k = s.poll(m.t, r, d); }
    TEST_ASSERT_TRUE(k == PollKind::REPLY); reads = m.n_r - r0; TEST_ASSERT_TRUE(reads >= 2 && reads <= SpiTransport::kMaxReads); TEST_ASSERT_EQUAL_UINT16(9, r.seq);
    // slave that stages later than the window: conclusive NONE, then reads stop
    MockSpiSlave m2; SpiTransport s2(m2); s2.begin(*spi_prof()); m2.t = 90000; m2.stage_delay_us = 20000; s2.send(f, n, m2.t);
    const int q0 = m2.n_r; for (int i = 0; i < 100; ++i) { m2.t = s2.tx_end_us() + 1000 + 500u * i; TEST_ASSERT_TRUE(s2.poll(m2.t, r, d) == PollKind::NONE); }
    TEST_ASSERT_TRUE(m2.n_r - q0 <= SpiTransport::kMaxReads); TEST_ASSERT_TRUE(m2.n_r - q0 >= 1);
    const int q1 = m2.n_r; m2.t += 100000; s2.poll(m2.t, r, d); TEST_ASSERT_EQUAL_INT(q1, m2.n_r);
}
static void test_spi_expect_none_and_late_reply_never_leak(void) {
    MockSpiSlave m; SpiTransport s(m); s.begin(*spi_prof()); uint8_t f[16]; const size_t n = mk_frame(f, 3); Reply r; Diag d;
    m.mode = MockSpiSlave::SILENT_NO_STAGE; m.t = 10000; s.send(f, n, m.t);                      // slave stages nothing (e.g. BAD_HEADER)
    for (int i = 0; i < 50; ++i) { m.t = s.tx_end_us() + 1000 + 700u * i; TEST_ASSERT_TRUE(s.poll(m.t, r, d) == PollKind::NONE); }
    TEST_ASSERT_TRUE(m.n_r - 3 <= SpiTransport::kMaxReads + 1);
    // stale: reply staged for frame A is never read; frame B's W discards it and B's reply carries B's SEQ
    m.mode = MockSpiSlave::HEALTHY; m.t += 1000; s.send(f, mk_frame(f, 0x00AA), m.t);
    m.t += 10000; const size_t n2 = mk_frame(f, 0x00BB); s.send(f, n2, m.t);
    m.t = s.tx_end_us() + 1000; TEST_ASSERT_TRUE(s.poll(m.t, r, d) == PollKind::REPLY); TEST_ASSERT_EQUAL_UINT16(0x00BB, r.seq);
}
static void test_spi_diag_read_12_bytes(void) {
    MockSpiSlave m; SpiTransport s(m); s.begin(*spi_prof()); Reply r; Diag d; m.boot = 0x0A0B; m.t = 7000;
    TEST_ASSERT_TRUE(s.send_diag(0x0042, m.t) == Status::OK);
    m.t = s.tx_end_us() + 1000; TEST_ASSERT_TRUE(s.poll(m.t, r, d) == PollKind::DIAG); TEST_ASSERT_EQUAL_UINT(12, m.r_lens.back());
    TEST_ASSERT_TRUE(d.valid); TEST_ASSERT_EQUAL_UINT16(0x0A0B, d.boot); TEST_ASSERT_EQUAL_UINT8(3, d.fault_count); TEST_ASSERT_EQUAL_UINT16(0x1234, d.fault_seq);
}
static void test_spi_post_preflight_absence_and_malformed_and_errors(void) {
    uint8_t f[16]; const size_t n = mk_frame(f, 1); Reply r; Diag d;
    { MockSpiSlave m; SpiTransport s(m); s.begin(*spi_prof()); m.t = 1000; s.send(f, n, m.t); m.mode = MockSpiSlave::ABSENT_FF;   // slave vanishes
      m.t = s.tx_end_us() + 1000; TEST_ASSERT_TRUE(s.poll(m.t, r, d) == PollKind::ERROR); TEST_ASSERT_TRUE(s.last_error() == Status::SLAVE_ABSENT);
      TEST_ASSERT_EQUAL_UINT32(1, s.stats().absent_count);
      ErrorTracker e; e.init(); for (int i = 0; i < 5; ++i) e.error(); TEST_ASSERT_TRUE(e.abort_now()); }
    // RDY=1 with a bad header byte: malformed application reply, NOT a transport error
    { MockSpiSlave m; SpiTransport s(m); s.begin(*spi_prof()); m.t = 1000; m.mode = MockSpiSlave::BAD_REPLY_BYTES; s.send(f, n, m.t);
      m.t = s.tx_end_us() + 1000; TEST_ASSERT_TRUE(s.poll(m.t, r, d) == PollKind::MALFORMED); TEST_ASSERT_FALSE(r.valid); TEST_ASSERT_EQUAL_UINT32(1, s.stats().malformed_count); }
    { MockSpiSlave m; SpiTransport s(m); s.begin(*spi_prof()); m.t = 1000; s.send(f, n, m.t); m.fail_xfer = true;
      m.t = s.tx_end_us() + 1000; TEST_ASSERT_TRUE(s.poll(m.t, r, d) == PollKind::ERROR); TEST_ASSERT_TRUE(s.last_error() == Status::BUS_ERROR); TEST_ASSERT_FALSE(m.cs_low);
      TEST_ASSERT_TRUE(s.send(f, n, 5000) == Status::BUS_ERROR); TEST_ASSERT_FALSE(m.cs_low); }
    { MockSpiSlave m; SpiTransport s(m); s.begin(*spi_prof()); const int w = m.n_w;
      TEST_ASSERT_TRUE(s.send(nullptr, 4, 0) == Status::BAD_ARG); TEST_ASSERT_TRUE(s.send(f, 0, 0) == Status::BAD_ARG);
      uint8_t big[65]; memset(big, 0xA5, sizeof big); TEST_ASSERT_TRUE(s.send(big, 65, 0) == Status::BAD_ARG); TEST_ASSERT_EQUAL_INT(w, m.n_w); }
    { MockSpiSlave m; SpiTransport s(m); TEST_ASSERT_TRUE(s.send(f, n, 0) == Status::NOT_BEGUN); }                      // before begin
}
static void test_spi_pins_do_not_collide(void) {
    const uint8_t sp[4] = {pins::SPI_SCK, pins::SPI_MISO, pins::SPI_MOSI, pins::SPI_CS};
    const uint8_t oth[] = {pins::I2C_SDA, pins::I2C_SCL, pins::UART_TX2, pins::UART_RX2, pins::HEARTBEAT_IN, pins::LED_PASS, pins::LED_FAIL, pins::LED_ACTIVE,
                           pins::BUZZER, pins::BTN_UP, pins::BTN_DOWN, pins::BTN_BACK, pins::BTN_SELECT, pins::DUT_RST};
    for (uint8_t a : sp) { TEST_ASSERT_FALSE(pins::forbidden(a)); for (uint8_t b : oth) TEST_ASSERT_TRUE(a != b); }
    TEST_ASSERT_EQUAL_UINT8(5, pins::SPI_CS); TEST_ASSERT_EQUAL_UINT8(18, pins::SPI_SCK); TEST_ASSERT_EQUAL_UINT8(19, pins::SPI_MISO); TEST_ASSERT_EQUAL_UINT8(23, pins::SPI_MOSI);
}

void run_spi_tests() {
    RUN_TEST(test_spi_clock_rule); RUN_TEST(test_spi_no_bus_is_not_implemented); RUN_TEST(test_spi_status_mapping);
    RUN_TEST(test_spi_preflight_ok_and_bus_discipline); RUN_TEST(test_spi_preflight_failures_classified_as_absence);
    RUN_TEST(test_spi_write_then_read_flow); RUN_TEST(test_spi_slow_staging_bounded_rereads); RUN_TEST(test_spi_expect_none_and_late_reply_never_leak);
    RUN_TEST(test_spi_diag_read_12_bytes); RUN_TEST(test_spi_post_preflight_absence_and_malformed_and_errors); RUN_TEST(test_spi_pins_do_not_collide);
}
// test_main.cpp / test_heartbeat_edges.cpp are owned by other agents: append after run_replay_tests() with a second linker wrap
// (-Wl,--wrap=_Z16run_replay_testsv in platformio.ini [env:native]).
extern "C" void __real__Z16run_replay_testsv();
extern "C" void __wrap__Z16run_replay_testsv() { __real__Z16run_replay_testsv(); run_spi_tests(); }
