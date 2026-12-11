// ui/cli_parser.h -- serial command parser (spec 9.8). Pure, bounded, no heap, host-tested.
#ifndef AF_UI_CLI_PARSER_H
#define AF_UI_CLI_PARSER_H
#include <stdint.h>
#include <stddef.h>

namespace cli {
enum class Cmd : uint8_t { NONE, START, STOP, PAUSE, STATUS, EXPORT, REPLAY, MINIMISE, RESET, RESULT, HBRAW, HELP, VERSION,
                           BOARD, PROTO, PROFILE, DURATION, SEED, POLICY, MODE, ADAPTIVE, DIAGPOLL, DIAG, DUTRST, SIMFAIL, FAKEHB,
                           TX, EXPECT, INTERVAL, CLASS, PREFLIGHT, COUNT };
enum class Err : uint8_t { OK, EMPTY, TOO_LONG, UNKNOWN_CMD, MISSING_ARG, BAD_ARG, EXTRA_ARG, TEST_ONLY };
static const size_t MAX_LINE = 128;
static const size_t TX_MAX_LINE = 136;   // only TX lines may exceed MAX_LINE ("TX " + 128 hex digits + " 100"), so a 64-byte frame fits

struct Parsed {
    Cmd      cmd;
    uint32_t num[2];       // REPLAY: num[0]=rec, num[1]=R ; MINIMISE: num[0]=rec ; SEED/DURATION/ADAPTIVE/DIAGPOLL/SIMFAIL/FAKEHB: num[0]
    uint8_t  sel;          // enum argument index (see names in cli_parser.cpp), REPLAY: 0 cold / 1 warm
    char     text[24];     // PROFILE id
    char     name[12];     // upper-cased command token (for error reports)
    uint8_t  bytes[64];    // TX: decoded frame bytes (1..64); num[0] = repeat count (1..100, default 1)
    uint8_t  nbytes;
    // TX sel unused. EXPECT: sel 0 ACK,1 NAK_LEN,2 NAK_CRC,3 NONE,4 UNKNOWN. CLASS: sel 0..9 = MutClass index, 10 = ALL.
    // INTERVAL: num[0] ms 0..60000. PREFLIGHT: sel 0 uart,1 i2c,2 spi. HBRAW: num[0] window ms (100..10000) or 0 = instantaneous snapshot.
};
// `line` need not be NUL-terminated. Never reads beyond len. test_build enables SIMFAIL/FAKEHB.
Err         parse_line(const char* line, size_t len, bool test_build, Parsed& out);
const char* err_msg(Err e);
const char* cmd_name(Cmd c);

// Byte-at-a-time line assembler: lines end in '\n' (a preceding '\r' is dropped). Over-long lines are discarded in full and
// reported once as TOO_LONG at their terminating newline; the assembler then resynchronises.
struct LineAssembler {
    char   buf[TX_MAX_LINE + 2]; size_t n; bool overflow;
    enum Result : uint8_t { NONE, LINE, TOO_LONG };
    void   init() { n = 0; overflow = false; }
    Result feed(char c);                     // on LINE: buf[0..n) holds the line (NUL-terminated); call init() or feed next byte
};
}  // namespace cli
#endif
