// Runner / transport integration on the host: real core + real DUT parser behind a mock UART; JSONL output is checked
// structurally here and validated against schemas/run.schema.json externally (AF_JSONL_DUMP). HOST_TESTED (no hardware).
#include "test_logger_fmt_sim.h"
#include "transport/spi_transport.h"

static std::vector<std::string> V(Rig& r) { return lines_of(r.sink.out); }

static void check_n_monotonic(const std::vector<std::string>& v) {
    long pn = 0; for (auto& l : v) { long n = jnum(l, "n"); TEST_ASSERT_EQUAL_INT((int)(pn + 1), (int)n); pn = n; }
}

static void test_runner_clean_dut_full_campaign(void) {
    Rig r; const char* e = ""; auto c = r.cfg("uno_uart", 20260101u, 40);
    TEST_ASSERT_TRUE(r.run.start(c, r.deps(), now_us(), &e));
    TEST_ASSERT_TRUE(r.run_until_idle(60000));
    auto v = V(r);
    TEST_ASSERT_EQUAL_STRING("run_start", jstr(v.front(), "ev").c_str()); TEST_ASSERT_EQUAL_STRING("run_end", jstr(v.back(), "ev").c_str());
    TEST_ASSERT_EQUAL_INT(1, (int)jnum(v.front(), "n")); check_n_monotonic(v);
    TEST_ASSERT_EQUAL_STRING("xorshift32-reject-v2", jstr(v.front(), "prng").c_str());
    TEST_ASSERT_EQUAL_STRING("COMPLETED", jstr(v.back(), "verdict").c_str());
    TEST_ASSERT_EQUAL_INT(0, (int)jnum(v.back(), "log_overflow")); TEST_ASSERT_FALSE(evlog::run_invalid());
    const long packets = jnum(v.back(), "packets"); TEST_ASSERT_TRUE(packets > 100);
    TEST_ASSERT_EQUAL_UINT32((uint32_t)packets, (uint32_t)count_ev(v, "tx"));
    // every tx has exactly one outcome (clean DUT, heartbeat alive): none of the DUT-failure labels may appear
    size_t outcomes = 0;
    for (auto& l : v) if (jstr(l, "ev") == "outcome") {
        ++outcomes; const std::string o = jstr(l, "outcome");
        TEST_ASSERT_TRUE(o == "CONFORMS" || o == "EXPECTED_SILENCE" || o == "AMBIGUOUS");
        if (o == "AMBIGUOUS") TEST_ASSERT_EQUAL_STRING("SEQ_CONTAINS_SYNC", jstr(l, "reason").c_str());
    }
    TEST_ASSERT_EQUAL_UINT32((uint32_t)packets, (uint32_t)outcomes);
    TEST_ASSERT_TRUE(count_ev(v, "diag") >= (size_t)(packets / 50));                 // DIAG every K=50 frames + at end
    af_dump_jsonl(r.sink.out);
}

static void test_runner_is_deterministic_for_same_seed(void) {
    std::string a, b;
    for (int k = 0; k < 2; ++k) {
        Rig r; const char* e = ""; auto c = r.cfg("uno_uart", 99u, 12); r.run.start(c, r.deps(), now_us(), &e); r.run_until_idle(30000);
        // strip t_us (virtual-time identical anyway) -> compare the full stream byte for byte
        (k ? b : a) = r.sink.out;
    }
    TEST_ASSERT_TRUE(a.size() > 1000); TEST_ASSERT_TRUE(a == b);
}

static void test_runner_no_dut_aborts(void) {
    Rig r; r.io.dead = true; r.hbs.on = false; const char* e = ""; auto c = r.cfg("uno_uart", 5, 60);
    TEST_ASSERT_TRUE(r.run.start(c, r.deps(), now_us(), &e));
    TEST_ASSERT_TRUE(r.run_until_idle(20000));
    auto v = V(r); TEST_ASSERT_EQUAL_STRING("ABORTED_NO_DUT", jstr(v.back(), "verdict").c_str());
    TEST_ASSERT_TRUE(jnum(v.back(), "packets") <= 15);
    af_dump_jsonl(r.sink.out);
}

static void test_runner_silent_gap_only_when_dut_present_and_reply_required(void) {
    Rig r; const char* e = ""; auto c = r.cfg("uno_uart", 3, 6); r.io.silent = true;     // heartbeat alive, replies suppressed (F4-like)
    TEST_ASSERT_TRUE(r.run.start(c, r.deps(), now_us(), &e));
    TEST_ASSERT_TRUE(r.run_until_idle(20000));
    auto v = V(r); size_t gaps = 0, silence = 0;
    for (auto& l : v) if (jstr(l, "ev") == "outcome") { if (jstr(l, "outcome") == "SILENT_GAP") ++gaps; if (jstr(l, "outcome") == "EXPECTED_SILENCE") ++silence; }
    TEST_ASSERT_TRUE(gaps > 0);
    TEST_ASSERT_EQUAL_STRING("COMPLETED", jstr(v.back(), "verdict").c_str());           // heartbeat alive => not aborted, SILENT_GAP is not EVENTS_FOUND by 4.x definition
}

static void test_runner_liveness_loss_policy_stop_freezes_record(void) {
    Rig r; const char* e = ""; auto c = r.cfg("uno_uart", 11, 60); c.policy = runner::Policy::STOP;
    TEST_ASSERT_TRUE(r.run.start(c, r.deps(), now_us(), &e));
    r.step(1500); r.hbs.on = false; r.io.dead = true;                                   // DUT hangs
    TEST_ASSERT_TRUE(r.run_until_idle(5000));
    auto v = V(r); TEST_ASSERT_EQUAL_UINT32(1, (uint32_t)count_ev(v, "liveness_loss"));
    TEST_ASSERT_EQUAL_STRING("EVENTS_FOUND", jstr(v.back(), "verdict").c_str());
    TEST_ASSERT_EQUAL_UINT32(1, r.store.count());
    const FailureRecord* rec = r.store.get(0); TEST_ASSERT_NOT_NULL(rec);
    TEST_ASSERT_TRUE(rec->n_cases >= 1 && rec->n_cases <= 16); TEST_ASSERT_TRUE(failure_trigger_case(*rec) != nullptr);
    for (auto& l : v) if (jstr(l, "ev") == "liveness_loss") TEST_ASSERT_TRUE(jnum(l, "age_ms") >= 350);
    // the frozen last case equals the last tx event bytes (verbatim)
    std::string lasttx; for (auto& l : v) if (jstr(l, "ev") == "tx") lasttx = jstr(l, "bytes");
    const TestCase* t = failure_trigger_case(*rec); char hex[140] = ""; for (uint8_t i = 0; i < t->len_tx; ++i) sprintf(hex + 2 * i, "%02X", t->bytes[i]);
    TEST_ASSERT_EQUAL_STRING(lasttx.c_str(), hex);
    af_dump_jsonl(r.sink.out);
}

static void test_runner_recovery_with_validated_reset(void) {
    Rig r; r.reset.set_validated(true); const char* e = ""; auto c = r.cfg("uno_uart", 12, 12);
    TEST_ASSERT_TRUE(r.run.start(c, r.deps(), now_us(), &e));
    r.step(1500); r.hbs.on = false;                                                     // heartbeat stalls
    uint32_t t = 0; bool back = false;
    for (; t < 3000 && !back; ++t) { r.step(1); if (r.pin.asserts == 1 && !back && !r.pin.asserted) { r.io.st.magic = af_dut::STATE_MAGIC; af_state_boot(r.io.st); r.hbs.on = true; r.hbs.next = now_us() + 500000; back = true; } }
    TEST_ASSERT_TRUE(back); TEST_ASSERT_EQUAL_UINT32(1, r.pin.asserts); TEST_ASSERT_FALSE(r.pin.asserted);
    TEST_ASSERT_TRUE(r.run_until_idle(60000));
    auto v = V(r); TEST_ASSERT_EQUAL_UINT32(1, (uint32_t)count_ev(v, "liveness_loss")); TEST_ASSERT_EQUAL_UINT32(1, (uint32_t)count_ev(v, "recovery"));
    for (auto& l : v) if (jstr(l, "ev") == "recovery") { TEST_ASSERT_TRUE(jnum(l, "ms") < 3000); TEST_ASSERT_EQUAL_INT(2, (int)jnum(l, "boot")); }
    size_t reset_detected = 0; for (auto& l : v) if (jstr(l, "outcome") == "RESET_DETECTED") ++reset_detected;
    TEST_ASSERT_TRUE(reset_detected >= 1);                                              // boot counter changed 1 -> 2
    TEST_ASSERT_EQUAL_STRING("EVENTS_FOUND", jstr(v.back(), "verdict").c_str());
    af_dump_jsonl(r.sink.out);
}

static void test_runner_dut_dead_without_recovery_and_no_reset_when_unvalidated(void) {
    Rig r; const char* e = ""; auto c = r.cfg("uno_uart", 13, 60);                      // reset NOT validated (default)
    TEST_ASSERT_TRUE(r.run.start(c, r.deps(), now_us(), &e));
    r.step(1500); r.hbs.on = false; r.io.dead = true;
    TEST_ASSERT_TRUE(r.run_until_idle(10000));
    auto v = V(r); TEST_ASSERT_EQUAL_STRING("ABORTED_DUT_DEAD", jstr(v.back(), "verdict").c_str());
    TEST_ASSERT_EQUAL_UINT32(0, r.pin.asserts);                                         // reset line never touched
    af_dump_jsonl(r.sink.out);
}

struct NackBus : transport::I2cBus { uint8_t code; size_t got; NackBus() : code(2), got(0) {}
    bool open(uint32_t) override { return true; } uint8_t write(uint8_t, const uint8_t*, size_t) override { return code; }
    size_t read(uint8_t, uint8_t* o, size_t n) override { for (size_t i = 0; i < got && i < n; ++i) o[i] = 0xFF; return got; } };

static void test_runner_transport_errors_abort_after_five_and_are_not_dut_outcomes(void) {
    Rig r; NackBus bus; transport::I2cTransport i2c(bus); r.hbs.on = false; const char* e = ""; auto c = r.cfg("uno_i2c", 4, 60); c.iface = Iface::I2C; c.iface_name = "i2c";
    TEST_ASSERT_TRUE(r.run.start(c, r.deps(&i2c), now_us(), &e));
    TEST_ASSERT_TRUE(r.run_until_idle(2000));
    auto v = V(r); TEST_ASSERT_EQUAL_UINT32(5, (uint32_t)count_ev(v, "transport_error"));
    TEST_ASSERT_EQUAL_STRING("ABORTED_NO_DUT", jstr(v.back(), "verdict").c_str());
    for (auto& l : v) { if (jstr(l, "ev") == "transport_error") TEST_ASSERT_EQUAL_STRING("addr_nack", jstr(l, "code").c_str());
                        if (jstr(l, "ev") == "outcome") TEST_ASSERT_EQUAL_STRING("TRANSPORT_ERROR", jstr(l, "outcome").c_str()); }
    TEST_ASSERT_EQUAL_UINT32(0, (uint32_t)count_ev(v, "tx"));                           // nothing was transmitted
    af_dump_jsonl(r.sink.out);
}

static void test_runner_spi_not_implemented_refuses_start(void) {
    Rig r; transport::SpiTransport spi; const char* e = ""; auto c = r.cfg("nucleo_spi", 4, 5); c.iface = Iface::SPI; c.iface_name = "spi";
    TEST_ASSERT_FALSE(r.run.start(c, r.deps(&spi), now_us(), &e)); TEST_ASSERT_EQUAL_STRING("not_implemented", e); TEST_ASSERT_FALSE(r.run.active());
}

static void test_runner_pause_excludes_time_and_stop(void) {
    Rig r; const char* e = ""; auto c = r.cfg("uno_uart", 17, 60); TEST_ASSERT_TRUE(r.run.start(c, r.deps(), now_us(), &e));
    r.step(1000); TEST_ASSERT_TRUE(r.run.toggle_pause(now_us())); r.step(300);          // takes effect at next SEND_WAIT
    TEST_ASSERT_TRUE(r.run.state() == runner::Runner::State::PAUSED);
    const uint32_t p0 = r.run.packets(); const uint32_t el0 = r.run.elapsed_ms(now_us()); r.step(5000);
    TEST_ASSERT_EQUAL_UINT32(p0, r.run.packets()); TEST_ASSERT_TRUE(r.run.elapsed_ms(now_us()) - el0 < 10);     // paused time excluded
    TEST_ASSERT_FALSE(r.run.toggle_pause(now_us())); r.step(500); TEST_ASSERT_TRUE(r.run.packets() > p0);
    r.run.request_stop(); TEST_ASSERT_TRUE(r.run_until_idle(2000));
    auto v = V(r); TEST_ASSERT_EQUAL_STRING("run_end", jstr(v.back(), "ev").c_str());
}

static void test_runner_log_overflow_marks_run_invalid(void) {
    Rig r; r.sink.unlimited = false; r.sink.room = 0; const char* e = ""; auto c = r.cfg("uno_uart", 21, 5);
    TEST_ASSERT_TRUE(r.run.start(c, r.deps(), now_us(), &e));
    r.step(3000);                                                                       // sink stalled: ring fills, lines are lost, never blocking the loop
    TEST_ASSERT_TRUE(evlog::run_invalid()); TEST_ASSERT_TRUE(evlog::overflow_count() > 0);
}

static void test_runner_wiring_loopback_mode(void) {
    // loopback: TX echoed to RX
    struct EchoIO : MockDutIO { size_t tx_write(const uint8_t* p, size_t n) override { for (size_t i = 0; i < n; ++i) rx.push_back(p[i]); return n; } };
    Rig r; EchoIO echo; transport::UartTransport u(echo); r.hbs.on = false; const char* e = ""; auto c = r.cfg("esp32_uart", 8, 3); c.mode = runner::Mode::WIRING; c.iface_name = "loopback"; c.board = "esp32";
    TEST_ASSERT_TRUE(r.run.start(c, r.deps(&u), now_us(), &e)); TEST_ASSERT_TRUE(r.run_until_idle(10000));
    auto v = V(r); TEST_ASSERT_EQUAL_STRING("COMPLETED", jstr(v.back(), "verdict").c_str());
    for (auto& l : v) if (jstr(l, "ev") == "outcome") TEST_ASSERT_EQUAL_STRING("CONFORMS", jstr(l, "outcome").c_str());
    TEST_ASSERT_EQUAL_UINT32(0, (uint32_t)count_ev(v, "diag"));
    af_dump_jsonl(r.sink.out);
}

void run_runner_tests() {
    RUN_TEST(test_runner_clean_dut_full_campaign);
    RUN_TEST(test_runner_is_deterministic_for_same_seed);
    RUN_TEST(test_runner_no_dut_aborts);
    RUN_TEST(test_runner_silent_gap_only_when_dut_present_and_reply_required);
    RUN_TEST(test_runner_liveness_loss_policy_stop_freezes_record);
    RUN_TEST(test_runner_recovery_with_validated_reset);
    RUN_TEST(test_runner_dut_dead_without_recovery_and_no_reset_when_unvalidated);
    RUN_TEST(test_runner_transport_errors_abort_after_five_and_are_not_dut_outcomes);
    RUN_TEST(test_runner_spi_not_implemented_refuses_start);
    RUN_TEST(test_runner_pause_excludes_time_and_stop);
    RUN_TEST(test_runner_log_overflow_marks_run_invalid);
    RUN_TEST(test_runner_wiring_loopback_mode);
}
