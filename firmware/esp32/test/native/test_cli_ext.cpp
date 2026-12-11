// Validation-runner CLI additions: TX, EXPECT, INTERVAL, CLASS, PREFLIGHT, HBRAW <window>, VERSION image id. HOST_TESTED only (mock transports).
#include "test_logger_fmt_sim.h"
#include "test_spi_mock.h"
#include "ui/cli_parser.h"
#include "transport/spi_transport.h"
using namespace cli;

static Err P(const char* s, Parsed& o) { return parse_line(s, strlen(s), false, o); }

struct AppRig {
    Rig r; app::App a; transport::SpiTransport* spi; transport::I2cTransport* i2c;
    explicit AppRig(const char* flags = "TEST", transport::SpiTransport* s = nullptr, transport::I2cTransport* i = nullptr) : spi(s), i2c(i) {
        app::Hooks h; memset(&h, 0, sizeof(h)); h.uart = &r.uart; h.spi = s; h.i2c = i; h.reset = &r.reset; h.hb = &r.hb; h.store = &r.store;
        h.fw = "0.1.0"; h.git = "native"; h.flags = flags; a.init(h);
    }
    void cmd(const char* c) { a.exec_line(c, strlen(c), now_us()); }
    void step(uint32_t ms) { for (uint32_t i = 0; i < ms; ++i) { native_clock_advance_us(1000); const uint64_t n = now_us(); r.hbs.tick(n); r.io.tick(); a.tick(n); } }
    bool until_idle(uint32_t max_ms) { for (uint32_t i = 0; i < max_ms && a.busy(); ++i) step(1); evlog::flush(1000); return !a.busy(); }
    std::vector<std::string> V() { evlog::flush(1000); return lines_of(r.sink.out, true); }
};
static std::string strip(const std::string& l) { return l.size() && l[0] == '#' ? l.substr(1) : l; }
static std::string last_of(const std::vector<std::string>& v, const char* ev) { std::string o; for (auto& l : v) if (jstr(strip(l), "ev") == ev) o = strip(l); return o; }

static const char* kFrame() {   // valid DATA frame, SEQ 0x1234, 8-byte payload
    static char hex[64]; static bool done = false;
    if (!done) { uint8_t p[8] = {1,2,3,4,5,6,7,8}, f[64]; size_t n = frame_build_valid(f, AF_CMD_DATA, 0x1234, p, 8); for (size_t i = 0; i < n; ++i) sprintf(hex + 2 * i, "%02X", f[i]); done = true; }
    return hex;
}
static void cfg_uart(AppRig& g) { g.cmd("PROFILE uno_uart"); g.cmd("DIAGPOLL 0"); }

static void test_ext_parser_tx(void) {
    Parsed p;
    TEST_ASSERT_EQUAL_INT((int)Err::OK, (int)P("TX a5010800", p)); TEST_ASSERT_TRUE(p.cmd == Cmd::TX); TEST_ASSERT_EQUAL_UINT8(4, p.nbytes); TEST_ASSERT_EQUAL_UINT8(0xA5, p.bytes[0]); TEST_ASSERT_EQUAL_UINT32(1, p.num[0]);
    TEST_ASSERT_EQUAL_INT((int)Err::OK, (int)P("tx 00FF 100", p)); TEST_ASSERT_EQUAL_UINT8(0xFF, p.bytes[1]); TEST_ASSERT_EQUAL_UINT32(100, p.num[0]);
    TEST_ASSERT_EQUAL_INT((int)Err::MISSING_ARG, (int)P("TX", p));
    TEST_ASSERT_EQUAL_INT((int)Err::BAD_ARG, (int)P("TX abc", p)); TEST_ASSERT_EQUAL_INT((int)Err::BAD_ARG, (int)P("TX zz", p));
    TEST_ASSERT_EQUAL_INT((int)Err::BAD_ARG, (int)P("TX 00 0", p)); TEST_ASSERT_EQUAL_INT((int)Err::BAD_ARG, (int)P("TX 00 101", p));
    TEST_ASSERT_EQUAL_INT((int)Err::EXTRA_ARG, (int)P("TX 00 1 2", p));
    std::string b64 = "TX " + std::string(128, 'A'), b65 = "TX " + std::string(130, 'A');           // 64 / 65 bytes
    TEST_ASSERT_EQUAL_INT((int)Err::OK, (int)parse_line(b64.data(), b64.size(), false, p)); TEST_ASSERT_EQUAL_UINT8(64, p.nbytes);
    std::string b64c = b64 + " 100"; TEST_ASSERT_EQUAL_INT((int)Err::OK, (int)parse_line(b64c.data(), b64c.size(), false, p)); TEST_ASSERT_EQUAL_UINT32(100, p.num[0]);
    TEST_ASSERT_EQUAL_INT((int)Err::BAD_ARG, (int)parse_line(b65.data(), b65.size(), false, p));
    std::string longnon(129, 'A'); TEST_ASSERT_EQUAL_INT((int)Err::TOO_LONG, (int)parse_line(longnon.data(), longnon.size(), false, p));
    std::string tx_toolong = "TX " + std::string(140, 'A'); TEST_ASSERT_EQUAL_INT((int)Err::TOO_LONG, (int)parse_line(tx_toolong.data(), tx_toolong.size(), false, p));
    LineAssembler a; a.init(); std::string l = b64c + "\n"; int lines = 0; for (char ch : l) if (a.feed(ch) == LineAssembler::LINE) ++lines;
    TEST_ASSERT_EQUAL_INT(1, lines);
    a.init(); std::string bad = "STOP" + std::string(200, ' ') + "\n"; int too = 0; for (char ch : bad) if (a.feed(ch) == LineAssembler::TOO_LONG) ++too; TEST_ASSERT_EQUAL_INT(1, too);
}
static void test_ext_parser_others(void) {
    Parsed p;
    TEST_ASSERT_EQUAL_INT((int)Err::OK, (int)P("EXPECT nak_crc", p)); TEST_ASSERT_EQUAL_UINT8(2, p.sel);
    TEST_ASSERT_EQUAL_INT((int)Err::OK, (int)P("EXPECT NAK_LENGTH", p)); TEST_ASSERT_EQUAL_UINT8(1, p.sel);
    TEST_ASSERT_EQUAL_INT((int)Err::OK, (int)P("EXPECT none", p)); TEST_ASSERT_EQUAL_UINT8(3, p.sel);
    TEST_ASSERT_EQUAL_INT((int)Err::OK, (int)P("EXPECT unknown", p)); TEST_ASSERT_EQUAL_UINT8(4, p.sel);
    TEST_ASSERT_EQUAL_INT((int)Err::BAD_ARG, (int)P("EXPECT maybe", p)); TEST_ASSERT_EQUAL_INT((int)Err::MISSING_ARG, (int)P("EXPECT", p));
    TEST_ASSERT_EQUAL_INT((int)Err::OK, (int)P("INTERVAL 0", p)); TEST_ASSERT_EQUAL_INT((int)Err::OK, (int)P("INTERVAL 60000", p)); TEST_ASSERT_EQUAL_UINT32(60000, p.num[0]);
    TEST_ASSERT_EQUAL_INT((int)Err::BAD_ARG, (int)P("INTERVAL 60001", p)); TEST_ASSERT_EQUAL_INT((int)Err::BAD_ARG, (int)P("INTERVAL -1", p));
    TEST_ASSERT_EQUAL_INT((int)Err::OK, (int)P("CLASS all", p)); TEST_ASSERT_EQUAL_UINT8(10, p.sel);
    TEST_ASSERT_EQUAL_INT((int)Err::OK, (int)P("CLASS BAD_CRC", p)); TEST_ASSERT_EQUAL_UINT8(4, p.sel);
    TEST_ASSERT_EQUAL_INT((int)Err::OK, (int)P("CLASS bad_checksum", p)); TEST_ASSERT_EQUAL_UINT8(4, p.sel);
    TEST_ASSERT_EQUAL_INT((int)Err::OK, (int)P("CLASS SEQ_JUMP", p)); TEST_ASSERT_EQUAL_UINT8(9, p.sel);
    TEST_ASSERT_EQUAL_INT((int)Err::BAD_ARG, (int)P("CLASS nope", p));
    TEST_ASSERT_EQUAL_INT((int)Err::OK, (int)P("PREFLIGHT i2c", p)); TEST_ASSERT_EQUAL_UINT8(1, p.sel); TEST_ASSERT_EQUAL_INT((int)Err::BAD_ARG, (int)P("PREFLIGHT usb", p));
    TEST_ASSERT_EQUAL_INT((int)Err::MISSING_ARG, (int)P("PREFLIGHT", p));
    TEST_ASSERT_EQUAL_INT((int)Err::OK, (int)P("HBRAW", p)); TEST_ASSERT_EQUAL_UINT32(0, p.num[0]);
    TEST_ASSERT_EQUAL_INT((int)Err::OK, (int)P("HBRAW 100", p)); TEST_ASSERT_EQUAL_INT((int)Err::OK, (int)P("HBRAW 10000", p));
    TEST_ASSERT_EQUAL_INT((int)Err::BAD_ARG, (int)P("HBRAW 99", p)); TEST_ASSERT_EQUAL_INT((int)Err::BAD_ARG, (int)P("HBRAW 10001", p));
}

static void test_ext_tx_declared_expect_is_classified(void) {
    AppRig g; cfg_uart(g); g.cmd("EXPECT ACK"); std::string c = std::string("TX ") + kFrame() + " 3"; g.cmd(c.c_str());
    TEST_ASSERT_TRUE(g.a.run().active()); TEST_ASSERT_TRUE(g.until_idle(5000));
    auto v = g.V(); std::string rs = last_of(v, "run_start");
    TEST_ASSERT_EQUAL_STRING("manual", jstr(rs, "mode").c_str()); TEST_ASSERT_EQUAL_INT(0, (int)jnum(rs, "seed")); TEST_ASSERT_EQUAL_INT(1, (int)jnum(rs, "manual_id"));
    TEST_ASSERT_EQUAL_STRING("ACK", jstr(rs, "manual_expect").c_str());
    size_t tx = 0, ok = 0; for (auto& l : v) { std::string s = strip(l); if (jstr(s, "ev") == "tx") { ++tx; TEST_ASSERT_EQUAL_STRING("MANUAL", jstr(s, "cls").c_str()); TEST_ASSERT_EQUAL_STRING(kFrame(), jstr(s, "bytes").c_str()); TEST_ASSERT_TRUE(s.find("\"manual\":true") != std::string::npos); }
        if (jstr(s, "ev") == "outcome" && jstr(s, "outcome") == "CONFORMS") ++ok; }
    TEST_ASSERT_EQUAL_UINT32(3, (uint32_t)tx); TEST_ASSERT_EQUAL_UINT32(3, (uint32_t)ok);
    TEST_ASSERT_EQUAL_STRING("COMPLETED", jstr(last_of(v, "run_end"), "verdict").c_str());
    af_dump_jsonl(g.r.sink.out);
    // wrong declared expectation -> real oracle verdict (DUT acks, we declared NAK_CRC)
    AppRig h; cfg_uart(h); h.cmd("EXPECT NAK_CRC"); h.cmd(c.c_str()); TEST_ASSERT_TRUE(h.until_idle(5000));
    size_t ws = 0; for (auto& l : h.V()) if (jstr(strip(l), "outcome") == "WRONG_STATUS") ++ws;
    TEST_ASSERT_EQUAL_UINT32(3, (uint32_t)ws); TEST_ASSERT_EQUAL_STRING("EVENTS_FOUND", jstr(last_of(h.V(), "run_end"), "verdict").c_str());
}
static void test_ext_tx_unknown_expect_is_unconfirmed(void) {
    AppRig g; cfg_uart(g); std::string c = std::string("TX ") + kFrame() + " 2"; g.cmd(c.c_str()); TEST_ASSERT_TRUE(g.until_idle(5000));
    auto v = g.V(); std::string rs = last_of(v, "run_start"); TEST_ASSERT_EQUAL_STRING("UNKNOWN", jstr(rs, "manual_expect").c_str());
    size_t oc = 0; for (auto& l : v) { std::string s = strip(l); if (jstr(s, "ev") == "outcome") ++oc; if (jstr(s, "ev") == "tx") TEST_ASSERT_EQUAL_STRING("UNKNOWN", jstr(s, "expect").c_str()); }
    TEST_ASSERT_EQUAL_UINT32(0, (uint32_t)oc);
    std::string re = last_of(v, "run_end"); TEST_ASSERT_EQUAL_INT(2, (int)jnum(re, "unconfirmed")); TEST_ASSERT_EQUAL_STRING("COMPLETED", jstr(re, "verdict").c_str());
    TEST_ASSERT_EQUAL_INT(2, (int)jnum(re, "packets"));
    af_dump_jsonl(g.r.sink.out);
}
static void test_ext_tx_arbitrary_bytes_and_busy_and_ids(void) {
    AppRig g; cfg_uart(g); g.cmd("EXPECT NONE"); g.cmd("TX 0102"); TEST_ASSERT_EQUAL_UINT8(2, g.r.io.last_tx.size() ? 0 : 2);   // not yet sent: first tick sends
    g.cmd("TX 03"); auto v0 = g.V(); TEST_ASSERT_EQUAL_UINT32(1, (uint32_t)count_ev(std::vector<std::string>{strip(last_of(v0, "cli_error"))}, "cli_error"));   // busy
    TEST_ASSERT_TRUE(g.until_idle(5000)); TEST_ASSERT_EQUAL_UINT32(2, (uint32_t)g.r.io.last_tx.size());
    TEST_ASSERT_EQUAL_UINT8(0x01, g.r.io.last_tx[0]);
    g.cmd("TX 03"); TEST_ASSERT_TRUE(g.until_idle(5000)); auto v = g.V(); size_t n = 0; long id2 = 0;
    for (auto& l : v) { std::string s = strip(l); if (jstr(s, "ev") == "run_start") { ++n; id2 = jnum(s, "manual_id"); } }
    TEST_ASSERT_EQUAL_UINT32(2, (uint32_t)n); TEST_ASSERT_EQUAL_INT(2, (int)id2);                 // unique, incrementing
    TEST_ASSERT_EQUAL_UINT32(1, (uint32_t)g.r.io.last_tx.size()); TEST_ASSERT_EQUAL_UINT8(0x03, g.r.io.last_tx[0]);
    af_dump_jsonl(g.r.sink.out);
}
static void test_ext_tx_failure_store_capable(void) {
    AppRig g; cfg_uart(g); g.cmd("EXPECT ACK"); std::string c = std::string("TX ") + kFrame() + " 50"; g.cmd(c.c_str()); g.cmd("POLICY stop");
    g.step(300); g.r.hbs.on = false; g.r.io.dead = true; TEST_ASSERT_TRUE(g.until_idle(6000));
    TEST_ASSERT_EQUAL_UINT32(1, g.r.store.count()); const FailureRecord* rec = g.r.store.get(0); TEST_ASSERT_NOT_NULL(rec);
    TEST_ASSERT_EQUAL_UINT32(0, rec->seed); const TestCase* t = failure_trigger_case(*rec); TEST_ASSERT_NOT_NULL(t); TEST_ASSERT_EQUAL_UINT8(14, t->len_tx);
    g.cmd("EXPORT"); auto v = g.V(); bool found = false; for (auto& l : v) if (l.find("\"seed\":\"manual\"") != std::string::npos) found = true; TEST_ASSERT_TRUE(found);
}
static void test_ext_interval_reflected_and_effective(void) {
    uint64_t t_fast = 0, t_slow = 0; std::string rs;
    for (int k = 0; k < 2; ++k) {
        AppRig g; cfg_uart(g); g.cmd(k ? "INTERVAL 200" : "INTERVAL 0"); std::string c = std::string("TX ") + kFrame() + " 5"; g.cmd(c.c_str());
        const uint64_t t0 = now_us(); TEST_ASSERT_TRUE(g.until_idle(8000)); (k ? t_slow : t_fast) = now_us() - t0;
        rs = last_of(g.V(), "run_start"); TEST_ASSERT_EQUAL_INT(k ? 200 : 0, (int)jnum(rs, "interval_ms"));
    }
    TEST_ASSERT_TRUE(t_slow >= 800000u); TEST_ASSERT_TRUE(t_fast < t_slow / 2);
    AppRig g; cfg_uart(g); g.cmd("SEED 5"); g.cmd("START"); auto v = g.V(); TEST_ASSERT_EQUAL_INT(100, (int)jnum(last_of(v, "run_start"), "interval_ms"));   // default untouched (uno_uart profile)
    g.cmd("STOP"); g.until_idle(2000);
}
static std::string run_fuzz(const char* class_cmd, uint32_t* tx_count = nullptr, std::string* first_cls = nullptr) {
    AppRig g; cfg_uart(g); g.cmd("SEED 4242"); g.cmd("DURATION 6"); if (class_cmd) g.cmd(class_cmd); g.cmd("START"); g.until_idle(12000);
    auto v = g.V(); if (tx_count) *tx_count = (uint32_t)count_ev(v, "tx");
    if (first_cls) { for (auto& l : v) { std::string s = strip(l); if (jstr(s, "ev") == "tx" && first_cls->empty()) *first_cls = "ok"; } }
    if (class_cmd && strstr(class_cmd, "EMPTY")) { for (auto& l : v) { std::string s = strip(l); if (jstr(s, "ev") == "tx") TEST_ASSERT_EQUAL_STRING("EMPTY", jstr(s, "cls").c_str()); } }
    if (class_cmd && strstr(class_cmd, "BAD_CRC")) { for (auto& l : v) { std::string s = strip(l); if (jstr(s, "ev") == "tx") TEST_ASSERT_EQUAL_STRING("BAD_CHECKSUM", jstr(s, "cls").c_str()); } }
    af_dump_jsonl(g.r.sink.out);
    std::string o; for (auto& l : lines_of(g.r.sink.out)) o += l + "\n";   // run lines only (idle '#' command echoes differ by design)
    return o;
}
static void test_ext_class_force_and_all_is_identical(void) {
    uint32_t n0 = 0, n1 = 0; std::string base = run_fuzz(nullptr, &n0), all = run_fuzz("CLASS ALL", &n1);
    TEST_ASSERT_TRUE(n0 > 20); TEST_ASSERT_TRUE(base == all);                                    // ALL: byte-identical stream (no force_class field, same PRNG draws)
    std::string e = run_fuzz("CLASS EMPTY"); TEST_ASSERT_TRUE(e.find("\"force_class\":\"EMPTY\"") != std::string::npos);
    std::string b = run_fuzz("CLASS BAD_CRC"); TEST_ASSERT_TRUE(b.find("\"force_class\":\"BAD_CHECKSUM\"") != std::string::npos);
    TEST_ASSERT_TRUE(base.find("force_class") == std::string::npos);
    AppRig g; cfg_uart(g); g.cmd("SEED 3"); g.cmd("MODE valid_only"); g.cmd("CLASS EMPTY"); g.cmd("START"); TEST_ASSERT_FALSE(g.a.run().active());   // forcing is fuzz-mode only
}
static void test_ext_preflight_uart(void) {
    { AppRig g; cfg_uart(g); g.cmd("PREFLIGHT uart"); TEST_ASSERT_TRUE(g.until_idle(2000)); std::string s = last_of(g.V(), "cli_resp");
      TEST_ASSERT_EQUAL_STRING("PREFLIGHT", jstr(s, "cmd").c_str()); TEST_ASSERT_TRUE(s.find("\"diag_reply\":true") != std::string::npos); TEST_ASSERT_TRUE(s.find("\"loop_free\":true") != std::string::npos);
      TEST_ASSERT_TRUE(s.find("no passive probe") != std::string::npos); TEST_ASSERT_EQUAL_UINT32(0, (uint32_t)count_ev(g.V(), "tx")); }
    { AppRig g; cfg_uart(g); g.r.io.silent = true; g.cmd("PREFLIGHT uart"); TEST_ASSERT_TRUE(g.until_idle(2000)); std::string s = last_of(g.V(), "cli_resp");   // DUT silent: no reply, still loop-free
      TEST_ASSERT_TRUE(s.find("\"diag_reply\":false") != std::string::npos); TEST_ASSERT_TRUE(s.find("\"loop_free\":true") != std::string::npos); }
    { struct EchoIO : MockDutIO { size_t tx_write(const uint8_t* p, size_t n) override { for (size_t i = 0; i < n; ++i) rx.push_back(p[i]); return n; } };
      EchoIO echo; transport::UartTransport u(echo); Rig rr; app::App a; app::Hooks h; memset(&h, 0, sizeof(h)); h.uart = &u; h.reset = &rr.reset; h.hb = &rr.hb; h.store = &rr.store; h.fw = "x"; h.git = "y"; h.flags = "z"; a.init(h);
      a.exec_line("PROFILE uno_uart", 16, now_us()); a.exec_line("PREFLIGHT uart", 14, now_us());
      for (int i = 0; i < 1000 && a.busy(); ++i) { native_clock_advance_us(1000); a.tick(now_us()); } evlog::flush(1000);
      std::string s = last_of(lines_of(rr.sink.out, true), "cli_resp"); TEST_ASSERT_TRUE(s.find("\"loop_free\":false") != std::string::npos); }
    { AppRig g; cfg_uart(g); g.cmd("PREFLIGHT spi"); TEST_ASSERT_TRUE(last_of(g.V(), "cli_error").find("different interface") != std::string::npos); }
}
struct NackBus2 : transport::I2cBus { bool open(uint32_t) override { return true; } uint8_t write(uint8_t, const uint8_t*, size_t) override { return 2; } size_t read(uint8_t, uint8_t*, size_t) override { return 0; } };
struct AckBus : transport::I2cBus { bool open(uint32_t) override { return true; } uint8_t write(uint8_t, const uint8_t*, size_t) override { return 0; } size_t read(uint8_t, uint8_t* o, size_t n) override { memset(o, 0xFF, n); return n; } };
static void test_ext_preflight_i2c_and_spi(void) {
    { NackBus2 bus; transport::I2cTransport i2c(bus); AppRig g("TEST", nullptr, &i2c); g.cmd("PROFILE uno_i2c"); g.cmd("PREFLIGHT i2c"); g.until_idle(100);
      std::string s = last_of(g.V(), "cli_resp"); TEST_ASSERT_TRUE(s.find("\"ok\":false") != std::string::npos); TEST_ASSERT_TRUE(s.find("\"send_diag\":\"addr_nack\"") != std::string::npos); TEST_ASSERT_FALSE(g.a.busy()); }
    { AckBus bus; transport::I2cTransport i2c(bus); AppRig g("TEST", nullptr, &i2c); g.cmd("PROFILE uno_i2c"); g.cmd("PREFLIGHT i2c"); TEST_ASSERT_TRUE(g.until_idle(500));
      std::string s = last_of(g.V(), "cli_resp"); TEST_ASSERT_TRUE(s.find("\"addr_ack\":true") != std::string::npos); TEST_ASSERT_TRUE(s.find("\"diag_reply\":false") != std::string::npos); }
    { MockSpiSlave m; transport::SpiTransport spi(m); AppRig g("TEST", &spi); g.cmd("PROFILE nucleo_spi"); g.cmd("PREFLIGHT spi");
      std::string s = last_of(g.V(), "cli_resp"); TEST_ASSERT_TRUE(s.find("\"preflight_passed\":true") != std::string::npos); TEST_ASSERT_TRUE(s.find("\"ok\":true") != std::string::npos); TEST_ASSERT_EQUAL_INT(1, m.n_w); TEST_ASSERT_FALSE(m.opened); }
    { MockSpiSlave m; m.mode = MockSpiSlave::ABSENT_FF; transport::SpiTransport spi(m); AppRig g("TEST", &spi); g.cmd("PROFILE nucleo_spi"); g.cmd("PREFLIGHT spi");
      std::string s = last_of(g.V(), "cli_resp"); TEST_ASSERT_TRUE(s.find("\"ok\":false") != std::string::npos); TEST_ASSERT_TRUE(s.find("\"preflight_passed\":false") != std::string::npos); TEST_ASSERT_TRUE(s.find("slave_absent") != std::string::npos); }
}
static void test_ext_hbraw_window(void) {
    AppRig g; g.cmd("HBRAW 99"); TEST_ASSERT_TRUE(last_of(g.V(), "cli_error").find("bad argument") != std::string::npos);
    g.cmd("HBRAW 1000"); TEST_ASSERT_TRUE(g.a.busy()); g.cmd("START"); TEST_ASSERT_TRUE(last_of(g.V(), "cli_error").find("busy") != std::string::npos);
    TEST_ASSERT_TRUE(g.until_idle(2000));
    std::string s = last_of(g.V(), "cli_resp"); TEST_ASSERT_EQUAL_STRING("HBRAW", jstr(s, "cmd").c_str());
    TEST_ASSERT_TRUE(jnum(s, "edges") >= 9 && jnum(s, "edges") <= 11); TEST_ASSERT_EQUAL_INT(100000, (int)jnum(s, "min_interval_us")); TEST_ASSERT_EQUAL_INT(100000, (int)jnum(s, "max_interval_us"));
    TEST_ASSERT_EQUAL_INT(1000, (int)jnum(s, "window_ms")); TEST_ASSERT_EQUAL_INT(0, (int)jnum(s, "overflow")); TEST_ASSERT_TRUE(jnum(s, "last_edge_us") > jnum(s, "first_edge_us"));
    g.cmd("HBRAW"); TEST_ASSERT_TRUE(last_of(g.V(), "cli_resp").find("\"depth\"") != std::string::npos);                 // legacy snapshot unchanged
    AppRig q; q.r.hbs.on = false; q.cmd("HBRAW 100"); TEST_ASSERT_TRUE(q.until_idle(500)); s = last_of(q.V(), "cli_resp"); TEST_ASSERT_EQUAL_INT(0, (int)jnum(s, "edges"));
}
static void test_ext_version_image_id(void) {
    char a[9], b[9], c[9]; app::image_id("0.1.0", "native", "TEST", a); app::image_id("0.1.0", "native", "TEST", b); app::image_id("0.1.0", "native", "MEASUREMENT", c);
    TEST_ASSERT_EQUAL_STRING(a, b); TEST_ASSERT_TRUE(strcmp(a, c) != 0); TEST_ASSERT_EQUAL_UINT32(8, (uint32_t)strlen(a));
    for (int i = 0; i < 8; ++i) TEST_ASSERT_TRUE((a[i] >= '0' && a[i] <= '9') || (a[i] >= 'a' && a[i] <= 'f'));
    app::image_id("0.1.0", "ab", "c", a); app::image_id("0.1.0", "a", "bc", b); TEST_ASSERT_TRUE(strcmp(a, b) != 0);     // field boundaries are part of the hash
    AppRig g; g.cmd("VERSION"); std::string s = last_of(g.V(), "cli_resp"); app::image_id("0.1.0", "native", "TEST", a);
    TEST_ASSERT_EQUAL_STRING(a, jstr(s, "image").c_str()); TEST_ASSERT_TRUE(s.find("\"fw\":\"0.1.0\"") != std::string::npos);
}
static void test_ext_reset_clears_overrides(void) {
    AppRig g; cfg_uart(g); g.cmd("INTERVAL 7"); g.cmd("CLASS EMPTY"); g.cmd("EXPECT ACK"); g.cmd("RESET"); cfg_uart(g); g.cmd("SEED 9"); g.cmd("DURATION 1"); g.cmd("START");
    std::string rs = last_of(g.V(), "run_start"); TEST_ASSERT_EQUAL_INT(100, (int)jnum(rs, "interval_ms")); TEST_ASSERT_TRUE(rs.find("force_class") == std::string::npos);
    g.cmd("STOP"); g.until_idle(2000);
}

void run_cli_ext_tests() {
    RUN_TEST(test_ext_parser_tx); RUN_TEST(test_ext_parser_others);
    RUN_TEST(test_ext_tx_declared_expect_is_classified); RUN_TEST(test_ext_tx_unknown_expect_is_unconfirmed);
    RUN_TEST(test_ext_tx_arbitrary_bytes_and_busy_and_ids); RUN_TEST(test_ext_tx_failure_store_capable);
    RUN_TEST(test_ext_interval_reflected_and_effective); RUN_TEST(test_ext_class_force_and_all_is_identical);
    RUN_TEST(test_ext_preflight_uart); RUN_TEST(test_ext_preflight_i2c_and_spi); RUN_TEST(test_ext_hbraw_window);
    RUN_TEST(test_ext_version_image_id); RUN_TEST(test_ext_reset_clears_overrides);
}
// Registered through a linker wrap on run_ddmin_tests (see platformio.ini [env:native]); test_main.cpp is not edited.
extern "C" void __real__Z15run_ddmin_testsv();
extern "C" void __wrap__Z15run_ddmin_testsv() { __real__Z15run_ddmin_testsv(); run_cli_ext_tests(); }
