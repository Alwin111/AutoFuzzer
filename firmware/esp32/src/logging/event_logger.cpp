#pragma GCC diagnostic ignored "-Wmisleading-indentation"   // dense one-line statements, intentional
#include "event_logger.h"
#include "core/platform.h"
#include <string.h>

namespace evlog {
namespace {
Sink     g_sink = {nullptr, nullptr, nullptr};
uint8_t  g_ring[RING_BYTES];
size_t   g_head = 0, g_tail = 0, g_used = 0;
uint32_t g_n = 0, g_idle_n = 0, g_overflow = 0;
uint8_t  g_invalid = 0;
bool     g_in_run = false;
uint64_t g_last_progress_us = 0;

struct Line {
    char   b[LINE_CAP]; size_t n; bool bad;
    void init() { n = 0; bad = false; }
    void ch(char c) { if (n + 2 < LINE_CAP) b[n++] = c; else bad = true; }
    void raw(const char* s) { while (*s) ch(*s++); }
    void u(uint64_t v) { char t[21]; int k = 0; do { t[k++] = (char)('0' + (v % 10)); v /= 10; } while (v); while (k) ch(t[--k]); }
    void i(int64_t v) { if (v < 0) { ch('-'); u((uint64_t)(-v)); } else u((uint64_t)v); }
    void str(const char* s) {   // JSON string; control/non-ASCII bytes are replaced so the line stays valid UTF-8
        ch('"');
        for (; s && *s; ++s) {
            unsigned char c = (unsigned char)*s;
            if (c == '"' || c == '\\') { ch('\\'); ch((char)c); }
            else if (c < 0x20 || c > 0x7E) ch('?');
            else ch((char)c);
        }
        ch('"');
    }
    void key(const char* k) { ch(','); str(k); ch(':'); }
    void ku(const char* k, uint64_t v) { key(k); u(v); }
    void ks(const char* k, const char* v) { key(k); str(v ? v : ""); }
    void hex(const uint8_t* p, size_t len) {
        static const char* H = "0123456789ABCDEF";
        ch('"'); for (size_t j = 0; j < len; ++j) { ch(H[p[j] >> 4]); ch(H[p[j] & 15]); } ch('"');
    }
    void kh(const char* k, const uint8_t* p, size_t len) { key(k); hex(p, len); }
};

size_t free_bytes() { return RING_BYTES - g_used; }

void drain_ring_to(size_t k) {   // advance tail by k (bytes already written)
    g_tail = (g_tail + k) % RING_BYTES; g_used -= k;
}

bool queue(Line& L) {
    if (L.bad) { ++g_overflow; g_invalid |= INV_FORMAT; return false; }
    L.b[L.n++] = '\n';
    if (free_bytes() < L.n) {
        const uint64_t t0 = now_us();
        for (uint16_t s = 0; s < BLOCK_SPINS && free_bytes() < L.n && (now_us() - t0) < BLOCK_US; ++s) pump();
        if (free_bytes() < L.n) { ++g_overflow; g_invalid |= INV_LOG_OVERFLOW; return false; }
    }
    for (size_t j = 0; j < L.n; ++j) { g_ring[g_head] = (uint8_t)L.b[j]; g_head = (g_head + 1) % RING_BYTES; }
    g_used += L.n;
    return true;
}

// Begin an event: {"n":N,"t_us":T,"ev":"name"   (caller appends members and calls fin()). Out-of-run lines get '#'.
void start(Line& L, const char* ev) {
    L.init();
    uint32_t nn;
    if (g_in_run) nn = ++g_n; else { L.ch('#'); nn = ++g_idle_n; }
    L.raw("{\"n\":"); L.u(nn); L.ku("t_us", now_us()); L.ks("ev", ev);
}
bool fin(Line& L) { L.ch('}'); return queue(L); }
}  // namespace

void init(const Sink& s) { g_sink = s; g_head = g_tail = g_used = 0; g_n = g_idle_n = g_overflow = 0; g_invalid = 0; g_in_run = false; g_last_progress_us = now_us(); }
void begin_run() { g_n = 0; g_overflow = 0; g_invalid = 0; g_in_run = true; }
void end_run() { g_in_run = false; }
bool in_run() { return g_in_run; }
uint32_t last_n() { return g_n; }
uint32_t overflow_count() { return g_overflow; }
uint8_t invalid_mask() { return g_invalid; }
bool run_invalid() { return g_invalid != 0; }
void mark_invalid(uint8_t bit) { g_invalid |= bit; }
size_t pending() { return g_used; }

size_t pump() {
    if (!g_sink.write || g_used == 0) { g_last_progress_us = now_us(); return 0; }
    size_t room = g_sink.writable ? g_sink.writable(g_sink.ctx) : g_used;
    size_t total = 0;
    while (room > 0 && g_used > 0) {
        size_t chunk = g_used; if (chunk > room) chunk = room;
        if (g_tail + chunk > RING_BYTES) chunk = RING_BYTES - g_tail;
        size_t w = g_sink.write(g_sink.ctx, &g_ring[g_tail], chunk);
        if (w == 0) break;
        drain_ring_to(w); total += w; room -= (w < room ? w : room);
        if (w < chunk) break;
    }
    const uint64_t t = now_us();
    if (total > 0) g_last_progress_us = t;
    else if (t - g_last_progress_us >= STALL_US) { g_invalid |= INV_DISCONNECT; g_last_progress_us = t; }
    return total;
}
bool flush(uint32_t max_spins) { for (uint32_t s = 0; s < max_spins && g_used; ++s) pump(); return g_used == 0; }

const char* class_name(MutClass c) {
    static const char* const n[] = {"VALID","EMPTY","MAX_LEN","OVERLENGTH","BAD_CHECKSUM","TRUNCATED","RANDOM","BAD_HEADER","BAD_LEN","SEQ_JUMP"};
    return (uint8_t)c < AF_NUM_CLASSES ? n[(uint8_t)c] : "INVALID";
}
const char* phase_name(Phase p) {
    static const char* const n[] = {"BASELINE","BOUNDARY","OVERLENGTH","CHECKSUM","MALFORMED","RANDOM","FREEFORM","DONE"};
    return (uint8_t)p < 8 ? n[(uint8_t)p] : "INVALID";
}
const char* expect_name(Expect e) {
    switch (e) { case Expect::ACK: return "ACK"; case Expect::NAK_LEN: return "NAK_LENGTH"; case Expect::NAK_CHECKSUM: return "NAK_CHECKSUM"; default: return "NONE"; }
}
const char* match_name(MatchKind m) {
    switch (m) { case MatchKind::MATCHED: return "MATCHED"; case MatchKind::LATE: return "LATE"; case MatchKind::DUPLICATE: return "DUPLICATE";
                 case MatchKind::UNSOLICITED: return "UNSOLICITED"; case MatchKind::MALFORMED: return "MALFORMED"; default: return "NO_REPLY"; }
}

bool run_start(const RunStartInfo& i) {
    begin_run();
    Line L; start(L, "run_start");
    L.ks("fw", i.fw); L.ks("git", i.git); L.ks("flags", i.flags); L.ks("profile", i.profile); L.ks("board", i.board); L.ks("if", i.iface);
    L.ku("rate", i.rate); L.ku("interval_ms", i.interval_ms); L.ku("reply_timeout_ms", i.reply_timeout_ms); L.ku("t_hb_ms", i.t_hb_ms);
    L.ku("seed", i.seed); L.ks("prng", i.prng); L.ks("policy", i.policy); L.ks("mode", i.mode); L.ku("adaptive", i.adaptive);
    L.ku("duration_s", i.duration_s); L.ks("fault_build", i.fault_build);
    if (i.force_class) L.ks("force_class", i.force_class);
    if (i.manual_id) { L.ku("manual_id", i.manual_id); L.ks("manual_expect", i.manual_expect ? i.manual_expect : "UNKNOWN"); L.ku("manual_len", i.manual_len); L.ku("manual_count", i.manual_count); }
    return fin(L);
}
bool tx(const TestCase& tc) {
    Line L; start(L, "tx");
    L.ku("seq", tc.seq); L.ku("wire_seq", tc.wire_seq); L.ku("idx", tc.idx); L.ks("cls", class_name(tc.cls)); L.ks("phase", phase_name(tc.phase));
    L.ks("expect", expect_name(tc.expect)); L.ku("len_tx", tc.len_tx); L.ku("len_full", tc.len_full);
    L.kh("bytes", tc.bytes, tc.len_tx > AF_FRAME_BUF ? AF_FRAME_BUF : tc.len_tx);
    L.ku("prng_before", tc.prng_before); L.ku("prng_after", tc.prng_after);
    return fin(L);
}
bool tx_manual(const TestCase& tc, const char* expect_label) {
    Line L; start(L, "tx");
    L.ku("seq", tc.seq); L.ku("wire_seq", tc.wire_seq); L.ku("idx", tc.idx); L.ks("cls", "MANUAL"); L.ks("phase", "MANUAL");
    L.ks("expect", expect_label); L.ku("len_tx", tc.len_tx); L.ku("len_full", tc.len_full);
    L.kh("bytes", tc.bytes, tc.len_tx > AF_FRAME_BUF ? AF_FRAME_BUF : tc.len_tx);
    L.ku("prng_before", tc.prng_before); L.ku("prng_after", tc.prng_after); L.key("manual"); L.raw("true");
    return fin(L);
}
bool rx(uint16_t seq, uint8_t status, uint64_t lat_us, MatchKind m) {
    Line L; start(L, "rx"); L.ku("seq", seq); L.ku("status", status); L.ku("lat_us", lat_us); L.ks("match", match_name(m)); return fin(L);
}
bool outcome(uint16_t seq, OutcomeDetail d, AmbiguityReason why) {
    Line L; start(L, "outcome"); L.ku("seq", seq); L.ks("outcome", oracle_detail_name(d));
    if (d == OutcomeDetail::AMBIGUOUS) L.ks("reason", oracle_ambiguity_name(why == AmbiguityReason::NONE ? AmbiguityReason::SEQ_CONTAINS_SYNC : why));
    return fin(L);
}
bool diag(const Diag& d) {
    Line L; start(L, "diag"); L.ku("boot", d.boot); L.ku("flags", d.flags); L.ku("fcount", d.fault_count); L.ku("fseq", d.fault_seq); return fin(L);
}
bool liveness_loss(uint32_t age_ms, const uint16_t* s, uint8_t n) {
    Line L; start(L, "liveness_loss"); L.ku("age_ms", age_ms); L.key("last_seqs"); L.ch('[');
    if (n > 16) n = 16;
    for (uint8_t j = 0; j < n; ++j) { if (j) L.ch(','); L.u(s[j]); }
    L.ch(']'); return fin(L);
}
bool recovery(uint32_t ms, uint16_t boot) { Line L; start(L, "recovery"); L.ku("ms", ms); L.ku("boot", boot); return fin(L); }
bool replay(const char* mode, uint32_t R, uint32_t k, const char* klass, uint32_t rec) {
    Line L; start(L, "replay"); L.ks("mode", mode); L.ku("R", R); L.ku("k", k); L.ks("class", klass); L.ku("rec", rec); return fin(L);
}
bool minimise(uint32_t rec, uint32_t orig, uint32_t mn, uint32_t probes, const uint8_t* bytes, size_t nb) {
    Line L; start(L, "minimise"); L.ku("rec", rec); L.ku("orig", orig); L.ku("min", mn); L.ku("probes", probes); L.kh("bytes", bytes, nb); return fin(L);
}
bool transport_error(int32_t seq, const char* code, uint32_t consecutive) {
    Line L; start(L, "transport_error"); if (seq >= 0) L.ku("seq", (uint32_t)seq); L.ks("code", code); L.ku("consecutive", consecutive); return fin(L);
}
bool cli_error(const char* msg, const char* cmd) {
    Line L; start(L, "cli_error"); L.ks("msg", msg); if (cmd && *cmd) L.ks("cmd", cmd); return fin(L);
}
bool cli_resp(const char* cmd, const char* members) {
    Line L; start(L, "cli_resp"); L.ks("cmd", cmd); if (members && *members) { L.ch(','); L.raw(members); } return fin(L);
}
bool run_end(const RunEndInfo& e) {
    Line L; start(L, "run_end"); L.ku("packets", e.packets);
    L.key("counts"); L.ch('{'); bool first = true;
    for (uint8_t o = 0; o < AF_NUM_OUTCOMES; ++o) if (e.counts[o]) {
        if (!first) L.ch(','); first = false; L.str(oracle_detail_name((OutcomeDetail)o)); L.ch(':'); L.u(e.counts[o]); }
    L.ch('}');
    L.key("per_class"); L.ch('{'); first = true;
    for (uint8_t c = 0; c < AF_NUM_CLASSES; ++c) if (e.per_class_n[c]) {
        if (!first) L.ch(','); first = false; L.str(class_name((MutClass)c)); L.raw(":{\"n\":"); L.u(e.per_class_n[c]);
        for (uint8_t o = 0; o < AF_NUM_OUTCOMES; ++o) if (e.per_class[c][o]) { L.ch(','); L.str(oracle_detail_name((OutcomeDetail)o)); L.ch(':'); L.u(e.per_class[c][o]); }
        L.ch('}'); }
    L.ch('}');
    L.ks("verdict", e.verdict); if (e.unconfirmed) L.ku("unconfirmed", e.unconfirmed); L.ku("log_overflow", g_overflow); L.ku("hb_overflow", e.hb_overflow);
    const bool ok = fin(L);
    end_run();
    return ok;
}
}  // namespace evlog
