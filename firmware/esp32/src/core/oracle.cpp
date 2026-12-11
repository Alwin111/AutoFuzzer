#include "oracle.h"

uint8_t oracle_expect_status(Expect e) {
    switch (e) {
        case Expect::ACK:     return AF_STATUS_ACK;
        case Expect::NAK_LEN: return AF_STATUS_NAK_LEN;
        case Expect::NAK_CHECKSUM: return AF_STATUS_NAK_CRC;
        default:              return 0xFF;
    }
}
Expect oracle_expected_for_status(uint8_t status, bool* known) {
    if (known) *known = true;
    if (status == AF_STATUS_ACK) return Expect::ACK;
    if (status == AF_STATUS_NAK_LEN) return Expect::NAK_LEN;
    if (status == AF_STATUS_NAK_CRC) return Expect::NAK_CHECKSUM;
    if (known) *known = false;
    return Expect::NONE;
}

Expect oracle_effective_expect(const TestCase& tc, BadLenContract c) {
    if (tc.cls == MutClass::BAD_LEN && c == BadLenContract::SILENT) return Expect::NONE;
    return tc.expect;
}

AmbiguityReason oracle_ambiguity_reason(const TestCase& tc) {
    if (tc.cls == MutClass::BAD_HEADER && ((tc.wire_seq & 0xFFu) == AF_SYNC || ((tc.wire_seq >> 8) & 0xFFu) == AF_SYNC))
        return AmbiguityReason::SEQ_CONTAINS_SYNC;
    return AmbiguityReason::NONE;
}
const char* oracle_ambiguity_name(AmbiguityReason r) { return r == AmbiguityReason::SEQ_CONTAINS_SYNC ? "SEQ_CONTAINS_SYNC" : ""; }

OutcomeDetail oracle_classify_detail(const TestCase& tc, const Reply& r, bool timeout, bool transport_ok, BadLenContract c) {
    (void)timeout;
    if (!transport_ok) return OutcomeDetail::TRANSPORT_ERROR;
    if (oracle_ambiguity_reason(tc) != AmbiguityReason::NONE) return OutcomeDetail::AMBIGUOUS;   // DL-C02.1
    const Expect exp = oracle_effective_expect(tc, c);
    const bool got = r.valid || r.match == MatchKind::MALFORMED;
    if (exp == Expect::NONE) return got ? OutcomeDetail::UNEXPECTED_REPLY : OutcomeDetail::EXPECTED_SILENCE;
    if (!got) return OutcomeDetail::SILENT_GAP;
    if (r.match == MatchKind::MALFORMED) return OutcomeDetail::UNEXPECTED_REPLY;
    if ((r.match != MatchKind::MATCHED && r.match != MatchKind::NONE) || r.seq != tc.wire_seq) return OutcomeDetail::WRONG_SEQUENCE;
    if (r.status != oracle_expect_status(exp)) return OutcomeDetail::WRONG_STATUS;
    return OutcomeDetail::CONFORMS;
}
Outcome oracle_detail_to_outcome(OutcomeDetail d) {
    switch (d) {
        case OutcomeDetail::SILENT_GAP:      return Outcome::SILENT_GAP;
        case OutcomeDetail::UNEXPECTED_REPLY:
        case OutcomeDetail::WRONG_STATUS:
        case OutcomeDetail::WRONG_SEQUENCE:  return Outcome::UNEXPECTED_REPLY;
        case OutcomeDetail::HEARTBEAT_LOSS:  return Outcome::LIVENESS_LOSS;
        case OutcomeDetail::RESET_DETECTED:  return Outcome::RESET_DETECTED;
        default:                             return Outcome::CONFORMS;
    }
}
Outcome oracle_classify(const TestCase& tc, const Reply& r, bool timeout) {
    return oracle_detail_to_outcome(oracle_classify_detail(tc, r, timeout, true, BadLenContract::NAK));
}
bool oracle_detail_is_dut_event(OutcomeDetail d) {
    return !(d == OutcomeDetail::CONFORMS || d == OutcomeDetail::EXPECTED_SILENCE ||
             d == OutcomeDetail::TRANSPORT_ERROR || d == OutcomeDetail::LOGGER_INVALID ||
             d == OutcomeDetail::AMBIGUOUS);
}
const char* oracle_detail_name(OutcomeDetail d) {
    static const char* const n[] = {"CONFORMS","EXPECTED_SILENCE","UNEXPECTED_REPLY","WRONG_STATUS","WRONG_SEQUENCE",
        "SILENT_GAP","TRANSPORT_ERROR","HEARTBEAT_LOSS","RESET_DETECTED","LOGGER_INVALID","AMBIGUOUS"};
    return (uint8_t)d < 11 ? n[(uint8_t)d] : "INVALID";
}

// ---- correlation ----
static void ring_push(uint16_t* a, uint8_t& n, uint8_t& head, uint16_t v) {
    a[head] = v; head = (uint8_t)((head + 1) % AF_CORR_HISTORY); if (n < AF_CORR_HISTORY) ++n;
}
static bool ring_has(const uint16_t* a, uint8_t n, uint16_t v) { for (uint8_t i = 0; i < n; ++i) if (a[i] == v) return true; return false; }

void oracle_corr_init(CorrelationState& s) {
    s.awaiting = false; s.outstanding_seq = 0; s.sent_n = s.sent_head = s.done_n = s.done_head = 0;
}
void oracle_corr_sent(CorrelationState& s, uint16_t seq) {
    s.awaiting = true; s.outstanding_seq = seq; ring_push(s.sent, s.sent_n, s.sent_head, seq);
}
void oracle_corr_timeout(CorrelationState& s) { s.awaiting = false; }
MatchKind oracle_correlate(CorrelationState& s, const Reply& r) {
    if (!r.valid) return MatchKind::MALFORMED;
    if (s.awaiting && r.seq == s.outstanding_seq && !ring_has(s.done, s.done_n, r.seq)) {
        s.awaiting = false; ring_push(s.done, s.done_n, s.done_head, r.seq);
        return MatchKind::MATCHED;
    }
    if (ring_has(s.done, s.done_n, r.seq)) return MatchKind::DUPLICATE;
    if (ring_has(s.sent, s.sent_n, r.seq)) return MatchKind::LATE;
    return MatchKind::UNSOLICITED;
}

// ---- heartbeat ----
static bool     hb_edge_seen = false, hb_ever_seen = false, hb_have_last = false, hb_overflow = false, hb_grace = false;
static uint64_t hb_last_us = 0, hb_grace_start_us = 0;
static uint32_t hb_overflow_count = 0;

void heartbeat_run_start() {
    hb_edge_seen = hb_ever_seen = hb_have_last = hb_overflow = hb_grace = false;
    hb_last_us = hb_grace_start_us = 0; hb_overflow_count = 0;
}
bool heartbeat_edge(uint64_t t_us) {
    if (hb_have_last && (t_us - hb_last_us) < AF_HB_FILTER_US) return false;   // t-last < 10 ms -> ignore
    hb_last_us = t_us; hb_have_last = true; hb_edge_seen = true; hb_ever_seen = true;
    return true;
}
void heartbeat_note_overflow(uint32_t dropped) { hb_overflow = true; hb_overflow_count += dropped; }
uint32_t heartbeat_overflow_count() { return hb_overflow_count; }
bool heartbeat_overflowed() { return hb_overflow; }
void heartbeat_grace_start(uint64_t now_us) {
    hb_grace = true; hb_grace_start_us = now_us; hb_edge_seen = false; hb_have_last = false;
}
bool heartbeat_in_grace(uint64_t now_us) {
    if (hb_grace && (now_us - hb_grace_start_us) >= (uint64_t)AF_T_GRACE_MS * 1000u) hb_grace = false;
    return hb_grace;
}
uint64_t heartbeat_last_edge_us() { return hb_last_us; }
uint64_t heartbeat_age_us(uint64_t now_us) {
    // An edge can be timestamped by the ISR AFTER the caller sampled now_us; unsigned now-last would then wrap to ~2^64 and
    // report a false loss (found on hardware, DBG-002). A future-dated edge means age 0.
    return (now_us >= hb_last_us) ? (now_us - hb_last_us) : 0u;
}
bool heartbeat_alive(uint64_t now_us, uint32_t t_hb_ms) {
    if (!hb_edge_seen) return false;
    return heartbeat_age_us(now_us) <= (uint64_t)t_hb_ms * 1000u;
}
bool heartbeat_loss(uint64_t now_us, uint32_t t_hb_ms) {
    if (hb_overflow || !hb_ever_seen) return false;
    if (heartbeat_in_grace(now_us)) return false;
    return !heartbeat_alive(now_us, t_hb_ms);
}

// ---- DIAG ----
void oracle_diag_init(DiagTracker& t) {
    t.have_baseline = false; t.boot = 0; t.fault_count = 0; t.fault_seq = 0;
    t.invalid_streak = 0; t.diag_unavailable = false; t.last_fault_delta = 0; t.reset_seen = false;
}
Outcome oracle_diag_update(DiagTracker& t, const Diag& d) {
    t.reset_seen = false; t.last_fault_delta = 0;
    if (!d.valid) {
        if (t.invalid_streak < 255) ++t.invalid_streak;
        if (t.invalid_streak >= 3) t.diag_unavailable = true;
        return Outcome::CONFORMS;
    }
    t.invalid_streak = 0; t.diag_unavailable = false;
    Outcome o = Outcome::CONFORMS;
    if (t.have_baseline) {
        if (d.boot != t.boot) { t.reset_seen = true; o = Outcome::RESET_DETECTED; }
        t.last_fault_delta = (uint8_t)(d.fault_count - t.fault_count);
    }
    t.have_baseline = true; t.boot = d.boot; t.fault_count = d.fault_count; t.fault_seq = d.fault_seq;
    return o;
}
