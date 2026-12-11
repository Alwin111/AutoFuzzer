#pragma GCC diagnostic ignored "-Wmisleading-indentation"   // dense one-line statements, intentional
#include "cli_parser.h"
#include <string.h>

namespace cli {
namespace {
struct Row { const char* name; Cmd cmd; };
const Row kRows[] = {
    {"START", Cmd::START}, {"STOP", Cmd::STOP}, {"PAUSE", Cmd::PAUSE}, {"STATUS", Cmd::STATUS}, {"EXPORT", Cmd::EXPORT},
    {"REPLAY", Cmd::REPLAY}, {"MINIMISE", Cmd::MINIMISE}, {"RESET", Cmd::RESET}, {"RESULT", Cmd::RESULT}, {"HBRAW", Cmd::HBRAW},
    {"HELP", Cmd::HELP}, {"VERSION", Cmd::VERSION}, {"BOARD", Cmd::BOARD}, {"PROTO", Cmd::PROTO}, {"PROFILE", Cmd::PROFILE},
    {"DURATION", Cmd::DURATION}, {"SEED", Cmd::SEED}, {"POLICY", Cmd::POLICY}, {"MODE", Cmd::MODE}, {"ADAPTIVE", Cmd::ADAPTIVE},
    {"DIAGPOLL", Cmd::DIAGPOLL}, {"DIAG", Cmd::DIAG}, {"DUTRST", Cmd::DUTRST}, {"SIMFAIL", Cmd::SIMFAIL}, {"FAKEHB", Cmd::FAKEHB},
    {"TX", Cmd::TX}, {"EXPECT", Cmd::EXPECT}, {"INTERVAL", Cmd::INTERVAL}, {"CLASS", Cmd::CLASS}, {"PREFLIGHT", Cmd::PREFLIGHT},
};
const size_t kN = sizeof(kRows) / sizeof(kRows[0]);

char up(char c) { return (c >= 'a' && c <= 'z') ? (char)(c - 32) : c; }
char low(char c) { return (c >= 'A' && c <= 'Z') ? (char)(c + 32) : c; }
bool is_ws(char c) { return c == ' ' || c == '\t'; }

struct Tok { const char* p; size_t n; };
// Next whitespace-delimited token; returns false at end. Non-printable bytes make the token invalid (checked by callers via ok()).
bool next(const char* s, size_t len, size_t& pos, Tok& t) {
    while (pos < len && is_ws(s[pos])) ++pos;
    if (pos >= len) return false;
    t.p = s + pos;
    while (pos < len && !is_ws(s[pos])) ++pos;
    t.n = (size_t)(s + pos - t.p);
    return true;
}
bool tok_eq(const Tok& t, const char* lit) {     // case-insensitive
    size_t i = 0;
    for (; i < t.n; ++i) { if (!lit[i] || low(t.p[i]) != low(lit[i])) return false; }
    return lit[i] == '\0';
}
// Strict unsigned decimal: digits only, no sign, no leading '+', value <= max. Leading zeros allowed.
bool parse_u32(const Tok& t, uint32_t max, uint32_t& v) {
    if (t.n == 0 || t.n > 10) return false;
    uint64_t acc = 0;
    for (size_t i = 0; i < t.n; ++i) { if (t.p[i] < '0' || t.p[i] > '9') return false; acc = acc * 10 + (uint64_t)(t.p[i] - '0'); }
    if (acc > max) return false;
    v = (uint32_t)acc; return true;
}
int pick(const Tok& t, const char* const* names, int n) { for (int i = 0; i < n; ++i) if (tok_eq(t, names[i])) return i; return -1; }

int hexv(char c) { if (c >= '0' && c <= '9') return c - '0'; if (c >= 'a' && c <= 'f') return c - 'a' + 10; if (c >= 'A' && c <= 'F') return c - 'A' + 10; return -1; }
bool starts_tx(const char* s, size_t len) { return len >= 3 && low(s[0]) == 't' && low(s[1]) == 'x' && is_ws(s[2]); }

bool printable(const char* s, size_t len) { for (size_t i = 0; i < len; ++i) if ((unsigned char)s[i] < 0x20 && s[i] != '\t') return false; else if ((unsigned char)s[i] > 0x7E) return false; return true; }
}  // namespace

const char* cmd_name(Cmd c) { for (size_t i = 0; i < kN; ++i) if (kRows[i].cmd == c) return kRows[i].name; return "NONE"; }
const char* err_msg(Err e) {
    switch (e) {
        case Err::OK: return "ok"; case Err::EMPTY: return "empty line"; case Err::TOO_LONG: return "line too long (max 128)";
        case Err::UNKNOWN_CMD: return "unknown command"; case Err::MISSING_ARG: return "missing argument";
        case Err::BAD_ARG: return "bad argument"; case Err::EXTRA_ARG: return "unexpected extra argument";
        case Err::TEST_ONLY: return "command only exists in the test build";
    }
    return "error";
}

Err parse_line(const char* line, size_t len, bool test_build, Parsed& out) {
    memset(&out, 0, sizeof(out)); out.cmd = Cmd::NONE;
    if (line == nullptr) return Err::EMPTY;
    while (len > 0 && (line[len - 1] == '\r' || line[len - 1] == '\n')) --len;
    if (len > MAX_LINE && !(len <= TX_MAX_LINE && starts_tx(line, len))) return Err::TOO_LONG;
    if (!printable(line, len)) return Err::BAD_ARG;
    size_t pos = 0; Tok t;
    if (!next(line, len, pos, t)) return Err::EMPTY;
    for (size_t i = 0; i < t.n && i + 1 < sizeof(out.name); ++i) out.name[i] = up(t.p[i]);
    Cmd c = Cmd::NONE;
    for (size_t i = 0; i < kN; ++i) if (tok_eq(t, kRows[i].name)) { c = kRows[i].cmd; break; }
    if (c == Cmd::NONE) return Err::UNKNOWN_CMD;
    if ((c == Cmd::SIMFAIL || c == Cmd::FAKEHB) && !test_build) return Err::TEST_ONLY;
    out.cmd = c;
    Tok a, b, d;
    const bool h1 = next(line, len, pos, a);
    switch (c) {
        case Cmd::BOARD: {
            static const char* const n[] = {"uno", "nucleo", "nano", "esp32"};
            if (!h1) return Err::MISSING_ARG; int k = pick(a, n, 4); if (k < 0) return Err::BAD_ARG; out.sel = (uint8_t)k; break; }
        case Cmd::PROTO: {
            static const char* const n[] = {"uart", "spi", "i2c"};
            if (!h1) return Err::MISSING_ARG; int k = pick(a, n, 3); if (k < 0) return Err::BAD_ARG; out.sel = (uint8_t)k; break; }
        case Cmd::POLICY: {
            static const char* const n[] = {"stop", "continue"};
            if (!h1) return Err::MISSING_ARG; int k = pick(a, n, 2); if (k < 0) return Err::BAD_ARG; out.sel = (uint8_t)k; break; }
        case Cmd::MODE: {
            static const char* const n[] = {"fuzz", "valid_only", "random_bytes", "wiring"};
            if (!h1) return Err::MISSING_ARG; int k = pick(a, n, 4); if (k < 0) return Err::BAD_ARG; out.sel = (uint8_t)k; break; }
        case Cmd::PROFILE: {
            if (!h1) return Err::MISSING_ARG;
            if (a.n == 0 || a.n >= sizeof(out.text)) return Err::BAD_ARG;
            for (size_t i = 0; i < a.n; ++i) { char ch = low(a.p[i]); if (!((ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9') || ch == '_')) return Err::BAD_ARG; out.text[i] = ch; }
            break; }
        case Cmd::SEED:      if (!h1) return Err::MISSING_ARG; if (!parse_u32(a, 0xFFFFFFFFu, out.num[0]) || out.num[0] == 0) return Err::BAD_ARG; break;
        case Cmd::DURATION:  if (!h1) return Err::MISSING_ARG; if (!parse_u32(a, 86400u, out.num[0])) return Err::BAD_ARG; break;
        case Cmd::ADAPTIVE: case Cmd::DIAGPOLL: case Cmd::SIMFAIL: case Cmd::FAKEHB:
            if (!h1) return Err::MISSING_ARG; if (!parse_u32(a, 1, out.num[0])) return Err::BAD_ARG; break;
        case Cmd::TX: {
            if (!h1) return Err::MISSING_ARG;
            if (a.n == 0 || (a.n & 1u) || a.n > 2u * sizeof(out.bytes)) return Err::BAD_ARG;
            for (size_t i = 0; i < a.n; i += 2) { const int hi = hexv(a.p[i]), lo = hexv(a.p[i + 1]); if (hi < 0 || lo < 0) return Err::BAD_ARG; out.bytes[i / 2] = (uint8_t)(hi * 16 + lo); }
            out.nbytes = (uint8_t)(a.n / 2); out.num[0] = 1;
            if (next(line, len, pos, b)) { if (!parse_u32(b, 100, out.num[0]) || out.num[0] == 0) return Err::BAD_ARG; }
            break; }
        case Cmd::EXPECT: {
            static const char* const n[] = {"ack", "nak_len", "nak_crc", "none", "unknown", "nak_length", "nak_checksum"};
            if (!h1) return Err::MISSING_ARG; int k = pick(a, n, 7); if (k < 0) return Err::BAD_ARG; out.sel = (uint8_t)(k == 5 ? 1 : (k == 6 ? 2 : k)); break; }
        case Cmd::INTERVAL: if (!h1) return Err::MISSING_ARG; if (!parse_u32(a, 60000u, out.num[0])) return Err::BAD_ARG; break;
        case Cmd::CLASS: {
            static const char* const n[] = {"valid", "empty", "max_len", "overlength", "bad_checksum", "truncated", "random", "bad_header", "bad_len", "seq_jump", "all", "bad_crc"};
            if (!h1) return Err::MISSING_ARG; int k = pick(a, n, 12); if (k < 0) return Err::BAD_ARG; out.sel = (uint8_t)(k == 11 ? 4 : k); break; }
        case Cmd::PREFLIGHT: {
            static const char* const n[] = {"uart", "i2c", "spi"};
            if (!h1) return Err::MISSING_ARG; int k = pick(a, n, 3); if (k < 0) return Err::BAD_ARG; out.sel = (uint8_t)k; break; }
        case Cmd::HBRAW:
            if (!h1) return Err::OK;
            if (!parse_u32(a, 10000u, out.num[0]) || out.num[0] < 100u) return Err::BAD_ARG; break;
        case Cmd::MINIMISE:  if (!h1) return Err::MISSING_ARG; if (!parse_u32(a, 65535, out.num[0])) return Err::BAD_ARG; break;
        case Cmd::REPLAY: {
            static const char* const n[] = {"cold", "warm"};
            if (!h1) return Err::MISSING_ARG;
            if (!parse_u32(a, 65535, out.num[0])) return Err::BAD_ARG;
            if (!next(line, len, pos, b) || !next(line, len, pos, d)) return Err::MISSING_ARG;
            int k = pick(b, n, 2); if (k < 0) return Err::BAD_ARG; out.sel = (uint8_t)k;
            if (!parse_u32(d, 100, out.num[1]) || out.num[1] == 0) return Err::BAD_ARG;
            break; }
        default: if (h1) return Err::EXTRA_ARG; return Err::OK;
    }
    Tok extra; if (next(line, len, pos, extra)) return Err::EXTRA_ARG;
    return Err::OK;
}

LineAssembler::Result LineAssembler::feed(char c) {
    if (c == '\n') {
        if (overflow) { init(); return TOO_LONG; }
        if (n > 0 && buf[n - 1] == '\r') --n;
        buf[n] = '\0'; return LINE;
    }
    if (overflow) return NONE;
    if (n >= MAX_LINE + 1) {
        // Only a TX line (long hex frame) may exceed 128 bytes; any other command is discarded to its newline as before.
        const bool tx = n >= 3 && (buf[0] == 'T' || buf[0] == 't') && (buf[1] == 'X' || buf[1] == 'x') && (buf[2] == ' ' || buf[2] == '\t');
        if (!tx || n >= TX_MAX_LINE + 1) { overflow = true; return NONE; }
    }   // > 129 stored bytes (128 + optional CR): discard to newline
    buf[n++] = c;
    return NONE;
}
}  // namespace cli
