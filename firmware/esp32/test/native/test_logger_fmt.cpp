// UT-12 (logger): JSONL formatting, monotonic n, overflow / disconnect invalidation. HOST_TESTED.
#include "test_logger_fmt_sim.h"
#include <stdio.h>

void af_dump_jsonl(const std::string& text) {
    const char* p = getenv("AF_JSONL_DUMP"); if (!p || !*p) return;
    FILE* f = fopen(p, "ab"); if (!f) return; fwrite(text.data(), 1, text.size(), f); fclose(f);
}

static void lg_begin(MemSink& s) { native_clock_set_us(512); evlog::init(s.sink()); }

static void test_logger_exact_lines(void) {
    MemSink s; lg_begin(s);
    evlog::RunStartInfo i; memset(&i, 0, sizeof(i));
    i.fw = "0.1.0"; i.git = "abc1234"; i.flags = "MEASUREMENT"; i.profile = "nucleo_uart"; i.board = "nucleo"; i.iface = "uart"; i.rate = 115200;
    i.interval_ms = 50; i.reply_timeout_ms = 20; i.t_hb_ms = 350; i.seed = 3235823838u; i.prng = "xorshift32-reject-v2"; i.policy = "continue";
    i.mode = "fuzz"; i.adaptive = 0; i.duration_s = 60; i.fault_build = "unknown";
    TEST_ASSERT_TRUE(evlog::run_start(i));
    TestCase tc; memset(&tc, 0, sizeof(tc)); tc.idx = 0; tc.seq = 0; tc.wire_seq = 0; tc.cls = MutClass::VALID; tc.phase = Phase::BASELINE; tc.expect = Expect::ACK;
    tc.len_tx = 4; tc.len_full = 4; tc.bytes[0] = 0xA5; tc.bytes[1] = 0x01; tc.bytes[2] = 0x00; tc.bytes[3] = 0x0F; tc.prng_before = 1; tc.prng_after = 270369;
    native_clock_set_us(600); TEST_ASSERT_TRUE(evlog::tx(tc));
    native_clock_set_us(5720); TEST_ASSERT_TRUE(evlog::rx(0, 0, 5120, MatchKind::MATCHED));
    TEST_ASSERT_TRUE(evlog::outcome(0, OutcomeDetail::CONFORMS));
    TEST_ASSERT_TRUE(evlog::outcome(3, OutcomeDetail::AMBIGUOUS, AmbiguityReason::SEQ_CONTAINS_SYNC));
    Diag d; d.valid = true; d.boot = 1; d.flags = 1; d.fault_count = 0; d.fault_seq = 0; TEST_ASSERT_TRUE(evlog::diag(d));
    uint16_t sq[3] = {1, 2, 65535}; TEST_ASSERT_TRUE(evlog::liveness_loss(412, sq, 3));
    TEST_ASSERT_TRUE(evlog::recovery(890, 2));
    TEST_ASSERT_TRUE(evlog::replay("cold", 5, 5, "DETERMINISTIC", 3));
    uint8_t mb[2] = {0xA5, 0x7E}; TEST_ASSERT_TRUE(evlog::minimise(3, 51, 8, 23, mb, 2));
    TEST_ASSERT_TRUE(evlog::transport_error(7, "addr_nack", 2));
    TEST_ASSERT_TRUE(evlog::cli_error("bad \"arg\"\\", "SEED"));
    TEST_ASSERT_TRUE(evlog::cli_resp("STATUS", "\"ok\":true"));
    evlog::RunEndInfo e; memset(&e, 0, sizeof(e)); e.packets = 2; e.counts[0] = 2; e.per_class[0][0] = 2; e.per_class_n[0] = 2; e.verdict = "COMPLETED";
    TEST_ASSERT_TRUE(evlog::run_end(e));
    evlog::flush(100);
    const char* expect[] = {
      "{\"n\":1,\"t_us\":512,\"ev\":\"run_start\",\"fw\":\"0.1.0\",\"git\":\"abc1234\",\"flags\":\"MEASUREMENT\",\"profile\":\"nucleo_uart\",\"board\":\"nucleo\",\"if\":\"uart\",\"rate\":115200,\"interval_ms\":50,\"reply_timeout_ms\":20,\"t_hb_ms\":350,\"seed\":3235823838,\"prng\":\"xorshift32-reject-v2\",\"policy\":\"continue\",\"mode\":\"fuzz\",\"adaptive\":0,\"duration_s\":60,\"fault_build\":\"unknown\"}",
      "{\"n\":2,\"t_us\":600,\"ev\":\"tx\",\"seq\":0,\"wire_seq\":0,\"idx\":0,\"cls\":\"VALID\",\"phase\":\"BASELINE\",\"expect\":\"ACK\",\"len_tx\":4,\"len_full\":4,\"bytes\":\"A501000F\",\"prng_before\":1,\"prng_after\":270369}",
      "{\"n\":3,\"t_us\":5720,\"ev\":\"rx\",\"seq\":0,\"status\":0,\"lat_us\":5120,\"match\":\"MATCHED\"}",
      "{\"n\":4,\"t_us\":5720,\"ev\":\"outcome\",\"seq\":0,\"outcome\":\"CONFORMS\"}",
      "{\"n\":5,\"t_us\":5720,\"ev\":\"outcome\",\"seq\":3,\"outcome\":\"AMBIGUOUS\",\"reason\":\"SEQ_CONTAINS_SYNC\"}",
      "{\"n\":6,\"t_us\":5720,\"ev\":\"diag\",\"boot\":1,\"flags\":1,\"fcount\":0,\"fseq\":0}",
      "{\"n\":7,\"t_us\":5720,\"ev\":\"liveness_loss\",\"age_ms\":412,\"last_seqs\":[1,2,65535]}",
      "{\"n\":8,\"t_us\":5720,\"ev\":\"recovery\",\"ms\":890,\"boot\":2}",
      "{\"n\":9,\"t_us\":5720,\"ev\":\"replay\",\"mode\":\"cold\",\"R\":5,\"k\":5,\"class\":\"DETERMINISTIC\",\"rec\":3}",
      "{\"n\":10,\"t_us\":5720,\"ev\":\"minimise\",\"rec\":3,\"orig\":51,\"min\":8,\"probes\":23,\"bytes\":\"A57E\"}",
      "{\"n\":11,\"t_us\":5720,\"ev\":\"transport_error\",\"seq\":7,\"code\":\"addr_nack\",\"consecutive\":2}",
      "{\"n\":12,\"t_us\":5720,\"ev\":\"cli_error\",\"msg\":\"bad \\\"arg\\\"\\\\\",\"cmd\":\"SEED\"}",
      "{\"n\":13,\"t_us\":5720,\"ev\":\"cli_resp\",\"cmd\":\"STATUS\",\"ok\":true}",
      "{\"n\":14,\"t_us\":5720,\"ev\":\"run_end\",\"packets\":2,\"counts\":{\"CONFORMS\":2},\"per_class\":{\"VALID\":{\"n\":2,\"CONFORMS\":2}},\"verdict\":\"COMPLETED\",\"log_overflow\":0,\"hb_overflow\":0}",
    };
    std::vector<std::string> v = lines_of(s.out);
    TEST_ASSERT_EQUAL_UINT32(14, (uint32_t)v.size());
    for (size_t k = 0; k < v.size(); ++k) TEST_ASSERT_EQUAL_STRING(expect[k], v[k].c_str());
    af_dump_jsonl(s.out);
}

static void test_logger_out_of_run_prefix_and_counter(void) {
    MemSink s; lg_begin(s);
    TEST_ASSERT_TRUE(evlog::cli_resp("SEED", "\"ok\":true"));
    TEST_ASSERT_FALSE(evlog::in_run());
    evlog::flush(10);
    TEST_ASSERT_EQUAL_CHAR('#', s.out[0]);
    TEST_ASSERT_EQUAL_UINT32(0, evlog::last_n());                         // run counter untouched by idle lines
    evlog::RunStartInfo i; memset(&i, 0, sizeof(i)); i.fw = i.git = i.flags = i.profile = i.board = i.iface = i.prng = i.policy = i.mode = i.fault_build = "x"; i.seed = 1;
    evlog::run_start(i); evlog::flush(10);
    std::vector<std::string> v = lines_of(s.out);            // '#' lines are skipped by the helper
    TEST_ASSERT_EQUAL_INT(1, (int)jnum(v[0], "n"));          // run_start is n=1 (tools/logger.py requires it)
}

static void test_logger_n_strictly_increasing_and_t_us_monotonic(void) {
    MemSink s; lg_begin(s);
    evlog::RunStartInfo i; memset(&i, 0, sizeof(i)); i.fw = i.git = i.flags = i.profile = i.board = i.iface = i.prng = i.policy = i.mode = i.fault_build = "x"; i.seed = 1;
    evlog::run_start(i);
    for (int k = 0; k < 200; ++k) { native_clock_advance_us(37); evlog::rx((uint16_t)k, 0, 1, MatchKind::MATCHED); evlog::pump(); }
    evlog::flush(1000);
    std::vector<std::string> v = lines_of(s.out); long pn = 0, pt = -1;
    for (auto& l : v) { long n = jnum(l, "n"), t = jnum(l, "t_us"); TEST_ASSERT_EQUAL_INT(pn + 1, (int)n); TEST_ASSERT_TRUE(t >= pt); pn = n; pt = t; }
    TEST_ASSERT_EQUAL_INT(201, (int)v.size());
}

static void test_logger_overflow_invalidates_run_and_leaves_n_gap(void) {
    MemSink s; s.unlimited = false; s.room = 0; lg_begin(s);                 // sink accepts nothing
    evlog::RunStartInfo i; memset(&i, 0, sizeof(i)); i.fw = i.git = i.flags = i.profile = i.board = i.iface = i.prng = i.policy = i.mode = i.fault_build = "x"; i.seed = 1;
    evlog::run_start(i);
    TEST_ASSERT_FALSE(evlog::run_invalid());
    uint32_t dropped = 0;
    for (int k = 0; k < 400; ++k) { native_clock_advance_us(10); if (!evlog::rx((uint16_t)k, 0, 1, MatchKind::MATCHED)) ++dropped; }
    TEST_ASSERT_TRUE(dropped > 0);
    TEST_ASSERT_TRUE(evlog::run_invalid());
    TEST_ASSERT_TRUE(evlog::invalid_mask() & evlog::INV_LOG_OVERFLOW);
    TEST_ASSERT_EQUAL_UINT32(dropped, evlog::overflow_count());
    TEST_ASSERT_EQUAL_UINT32(1 + 400, evlog::last_n());                      // n advanced for dropped lines => host sees a gap
    s.unlimited = true; evlog::flush(1000);
    evlog::RunEndInfo e; memset(&e, 0, sizeof(e)); e.verdict = "COMPLETED"; evlog::run_end(e); evlog::flush(100);
    std::vector<std::string> v = lines_of(s.out); long prev = 0; bool gap = false;      // the dropped lines show up as an n gap before run_end
    for (auto& l : v) { long n = jnum(l, "n"); if (n != prev + 1) gap = true; prev = n; }
    TEST_ASSERT_TRUE(gap); TEST_ASSERT_EQUAL_INT((int)dropped, (int)jnum(v.back(), "log_overflow"));
}

static void test_logger_stalled_sink_is_disconnect(void) {
    MemSink s; s.unlimited = false; s.room = 0; lg_begin(s);
    evlog::RunStartInfo i; memset(&i, 0, sizeof(i)); i.fw = i.git = i.flags = i.profile = i.board = i.iface = i.prng = i.policy = i.mode = i.fault_build = "x"; i.seed = 1;
    evlog::run_start(i);
    TEST_ASSERT_TRUE(evlog::pending() > 0);
    evlog::pump(); TEST_ASSERT_EQUAL_UINT8(0, evlog::invalid_mask() & evlog::INV_DISCONNECT);
    native_clock_advance_us(evlog::STALL_US + 1); evlog::pump();
    TEST_ASSERT_TRUE(evlog::invalid_mask() & evlog::INV_DISCONNECT);
}

static void test_logger_string_escaping_and_truncation_is_never_silent(void) {
    MemSink s; lg_begin(s);
    evlog::RunStartInfo i; memset(&i, 0, sizeof(i)); i.fw = i.git = i.flags = i.profile = i.board = i.iface = i.prng = i.policy = i.mode = i.fault_build = "x"; i.seed = 1;
    evlog::run_start(i);
    std::string big(2100, 'a');
    TEST_ASSERT_FALSE(evlog::cli_error(big.c_str(), "X"));                  // longer than a line: rejected AND invalidates
    TEST_ASSERT_TRUE(evlog::invalid_mask() & evlog::INV_FORMAT);
    evlog::begin_run();
    TEST_ASSERT_TRUE(evlog::cli_error("tab\there\x01\xC3\xA9", "C")); evlog::flush(10);
    std::vector<std::string> v = lines_of(s.out);
    TEST_ASSERT_TRUE(v.back().find("tab?here???") != std::string::npos);    // control and non-ASCII bytes replaced
}

void run_logger_tests() {
    RUN_TEST(test_logger_exact_lines);
    RUN_TEST(test_logger_out_of_run_prefix_and_counter);
    RUN_TEST(test_logger_n_strictly_increasing_and_t_us_monotonic);
    RUN_TEST(test_logger_overflow_invalidates_run_and_leaves_n_gap);
    RUN_TEST(test_logger_stalled_sink_is_disconnect);
    RUN_TEST(test_logger_string_escaping_and_truncation_is_never_silent);
}
