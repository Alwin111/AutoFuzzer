// CLI parser tests (spec 9.8; IT-06 candidate): structured errors, bounds, test-only commands. HOST_TESTED.
#include "test_logger_fmt_sim.h"
#include "ui/cli_parser.h"
using namespace cli;

static Err P(const char* s, Parsed& o, bool test = false) { return parse_line(s, strlen(s), test, o); }

static void test_cli_valid_commands(void) {
    Parsed p;
    const char* nullary[] = {"START","STOP","PAUSE","STATUS","EXPORT","RESET","RESULT","HBRAW","HELP","VERSION","DIAG","DUTRST"};
    for (const char* c : nullary) { TEST_ASSERT_EQUAL_INT((int)Err::OK, (int)P(c, p)); TEST_ASSERT_TRUE(p.cmd != Cmd::NONE); }
    TEST_ASSERT_EQUAL_INT((int)Err::OK, (int)P("  seed   4294967295 ", p)); TEST_ASSERT_TRUE(p.cmd == Cmd::SEED); TEST_ASSERT_EQUAL_UINT32(4294967295u, p.num[0]);
    TEST_ASSERT_EQUAL_INT((int)Err::OK, (int)P("DURATION 0", p)); TEST_ASSERT_EQUAL_INT((int)Err::OK, (int)P("DURATION 86400", p));
    TEST_ASSERT_EQUAL_INT((int)Err::OK, (int)P("BOARD nucleo", p)); TEST_ASSERT_EQUAL_UINT8(1, p.sel);
    TEST_ASSERT_EQUAL_INT((int)Err::OK, (int)P("PROTO i2c", p)); TEST_ASSERT_EQUAL_UINT8(2, p.sel);
    TEST_ASSERT_EQUAL_INT((int)Err::OK, (int)P("POLICY stop", p)); TEST_ASSERT_EQUAL_UINT8(0, p.sel);
    TEST_ASSERT_EQUAL_INT((int)Err::OK, (int)P("MODE random_bytes", p)); TEST_ASSERT_EQUAL_UINT8(2, p.sel);
    TEST_ASSERT_EQUAL_INT((int)Err::OK, (int)P("PROFILE Uno_UART", p)); TEST_ASSERT_EQUAL_STRING("uno_uart", p.text);
    TEST_ASSERT_EQUAL_INT((int)Err::OK, (int)P("REPLAY 3 cold 5", p)); TEST_ASSERT_EQUAL_UINT32(3, p.num[0]); TEST_ASSERT_EQUAL_UINT8(0, p.sel); TEST_ASSERT_EQUAL_UINT32(5, p.num[1]);
    TEST_ASSERT_EQUAL_INT((int)Err::OK, (int)P("REPLAY 0 WARM 1", p)); TEST_ASSERT_EQUAL_UINT8(1, p.sel);
    TEST_ASSERT_EQUAL_INT((int)Err::OK, (int)P("MINIMISE 7", p)); TEST_ASSERT_EQUAL_UINT32(7, p.num[0]);
    TEST_ASSERT_EQUAL_INT((int)Err::OK, (int)P("ADAPTIVE 1", p)); TEST_ASSERT_EQUAL_INT((int)Err::OK, (int)P("DIAGPOLL 0", p));
    TEST_ASSERT_EQUAL_INT((int)Err::OK, (int)P("START\r", p));
}
static void test_cli_structured_errors(void) {
    Parsed p;
    TEST_ASSERT_EQUAL_INT((int)Err::EMPTY, (int)P("", p)); TEST_ASSERT_EQUAL_INT((int)Err::EMPTY, (int)P("   \t ", p));
    TEST_ASSERT_EQUAL_INT((int)Err::UNKNOWN_CMD, (int)P("FROB", p)); TEST_ASSERT_EQUAL_STRING("FROB", p.name);
    TEST_ASSERT_EQUAL_INT((int)Err::MISSING_ARG, (int)P("SEED", p)); TEST_ASSERT_EQUAL_INT((int)Err::MISSING_ARG, (int)P("REPLAY 1 cold", p));
    TEST_ASSERT_EQUAL_INT((int)Err::BAD_ARG, (int)P("SEED 0", p));                 // seed 0 rejected, never remapped (19.2)
    TEST_ASSERT_EQUAL_INT((int)Err::BAD_ARG, (int)P("SEED 4294967296", p));
    TEST_ASSERT_EQUAL_INT((int)Err::BAD_ARG, (int)P("SEED -5", p)); TEST_ASSERT_EQUAL_INT((int)Err::BAD_ARG, (int)P("SEED +5", p));
    TEST_ASSERT_EQUAL_INT((int)Err::BAD_ARG, (int)P("SEED 12x", p)); TEST_ASSERT_EQUAL_INT((int)Err::BAD_ARG, (int)P("SEED 0x10", p));
    TEST_ASSERT_EQUAL_INT((int)Err::BAD_ARG, (int)P("BOARD arduino", p)); TEST_ASSERT_EQUAL_INT((int)Err::BAD_ARG, (int)P("PROTO usb", p));
    TEST_ASSERT_EQUAL_INT((int)Err::BAD_ARG, (int)P("DURATION 86401", p)); TEST_ASSERT_EQUAL_INT((int)Err::BAD_ARG, (int)P("ADAPTIVE 2", p));
    TEST_ASSERT_EQUAL_INT((int)Err::BAD_ARG, (int)P("REPLAY 1 cold 0", p)); TEST_ASSERT_EQUAL_INT((int)Err::BAD_ARG, (int)P("REPLAY 1 hot 3", p));
    TEST_ASSERT_EQUAL_INT((int)Err::BAD_ARG, (int)P("PROFILE a-b", p));
    TEST_ASSERT_EQUAL_INT((int)Err::EXTRA_ARG, (int)P("START now", p)); TEST_ASSERT_EQUAL_INT((int)Err::EXTRA_ARG, (int)P("SEED 5 6", p));
    TEST_ASSERT_EQUAL_INT((int)Err::BAD_ARG, (int)P("SE\x01" "ED 5", p));            // control byte
    TEST_ASSERT_EQUAL_INT((int)Err::BAD_ARG, (int)P("S\xC3\xA9", p));              // non-ASCII
    TEST_ASSERT_EQUAL_INT((int)Err::BAD_ARG, (int)P("PROFILE aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa", p));   // too long for the field
}
static void test_cli_test_only_commands(void) {
    Parsed p;
    TEST_ASSERT_EQUAL_INT((int)Err::TEST_ONLY, (int)P("SIMFAIL 1", p, false)); TEST_ASSERT_EQUAL_INT((int)Err::TEST_ONLY, (int)P("FAKEHB 1", p, false));
    TEST_ASSERT_EQUAL_INT((int)Err::OK, (int)P("SIMFAIL 1", p, true)); TEST_ASSERT_EQUAL_INT((int)Err::OK, (int)P("FAKEHB 0", p, true));
    TEST_ASSERT_EQUAL_INT((int)Err::BAD_ARG, (int)P("FAKEHB 9", p, true));
}
static void test_cli_line_length_limit(void) {
    Parsed p; std::string ok = "SEED " + std::string(120, ' ') + "5"; TEST_ASSERT_TRUE(ok.size() <= 128);
    TEST_ASSERT_EQUAL_INT((int)Err::OK, (int)parse_line(ok.data(), ok.size(), false, p));
    std::string longl(129, 'A'); TEST_ASSERT_EQUAL_INT((int)Err::TOO_LONG, (int)parse_line(longl.data(), longl.size(), false, p));
    TEST_ASSERT_EQUAL_INT((int)Err::TOO_LONG, (int)parse_line("A", 100000, false, p));        // length checked before any read
}
static void test_cli_line_assembler(void) {
    LineAssembler a; a.init(); const char* s = "SEED 5\r\nSTOP\n"; int lines = 0; std::string got[2];
    for (const char* c = s; *c; ++c) if (a.feed(*c) == LineAssembler::LINE) { got[lines++] = a.buf; a.init(); }
    TEST_ASSERT_EQUAL_INT(2, lines); TEST_ASSERT_EQUAL_STRING("SEED 5", got[0].c_str()); TEST_ASSERT_EQUAL_STRING("STOP", got[1].c_str());
    // over-long line: reported once at its newline, then the assembler resynchronises on the next line
    a.init(); int too = 0, ok = 0; std::string bad(500, 'x'); bad += "\nSTOP\n";
    for (char c : bad) { LineAssembler::Result r = a.feed(c); if (r == LineAssembler::TOO_LONG) ++too; else if (r == LineAssembler::LINE) { ++ok; TEST_ASSERT_EQUAL_STRING("STOP", a.buf); a.init(); } }
    TEST_ASSERT_EQUAL_INT(1, too); TEST_ASSERT_EQUAL_INT(1, ok);
    // exactly 128 chars + CRLF is accepted
    a.init(); std::string l128(128, 'A'); l128 += "\r\n"; LineAssembler::Result r = LineAssembler::NONE; for (char c : l128) r = a.feed(c);
    TEST_ASSERT_TRUE(r == LineAssembler::LINE); TEST_ASSERT_EQUAL_UINT32(128, (uint32_t)a.n);
}

// App-level: command responses are structured and idle responses are '#'-prefixed.
static void test_cli_app_responses_structured(void) {
    Rig r; app::App a; app::Hooks h; memset(&h, 0, sizeof(h));
    transport::I2cTransport* none = nullptr; (void)none;
    h.uart = &r.uart; h.reset = &r.reset; h.hb = &r.hb; h.store = &r.store; h.fw = "0.1.0"; h.git = "native"; h.flags = "TEST"; a.init(h);
    const char* cmds[] = {"BOGUS", "SEED 0", "SEED 12345", "START", "BOARD uno", "PROTO uart", "STATUS", "VERSION", "DUTRST", "REPLAY 9 cold 3", "STOP", "HELP"};
    for (const char* c : cmds) { a.exec_line(c, strlen(c), now_us()); }
    evlog::flush(100);
    std::vector<std::string> v = lines_of(r.sink.out, true);
    TEST_ASSERT_EQUAL_UINT32(12, (uint32_t)v.size());
    for (auto& l : v) { TEST_ASSERT_EQUAL_CHAR('#', l[0]); TEST_ASSERT_TRUE(l.find("\"ev\":\"cli_") != std::string::npos); }
    TEST_ASSERT_TRUE(v[0].find("cli_error") != std::string::npos && v[0].find("unknown command") != std::string::npos);
    TEST_ASSERT_TRUE(v[1].find("cli_error") != std::string::npos);                 // SEED 0
    TEST_ASSERT_TRUE(v[2].find("\"cmd\":\"SEED\"") != std::string::npos && v[2].find("cli_resp") != std::string::npos);
    TEST_ASSERT_TRUE(v[3].find("cli_error") != std::string::npos);                 // START before profile set (BOARD/PROTO not yet given)
    TEST_ASSERT_TRUE(v[8].find("reset_path_not_validated") != std::string::npos);  // DUTRST refused: reset path default OFF
    TEST_ASSERT_FALSE(r.pin.asserted); TEST_ASSERT_EQUAL_UINT32(0, r.pin.asserts); // nothing was driven
    TEST_ASSERT_TRUE(v[9].find("no such record") != std::string::npos);
}

void run_cli_tests() {
    RUN_TEST(test_cli_valid_commands);
    RUN_TEST(test_cli_structured_errors);
    RUN_TEST(test_cli_test_only_commands);
    RUN_TEST(test_cli_line_length_limit);
    RUN_TEST(test_cli_line_assembler);
    RUN_TEST(test_cli_app_responses_structured);
}
