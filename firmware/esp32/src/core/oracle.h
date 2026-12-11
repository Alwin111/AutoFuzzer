// core/oracle.h -- response oracle (NC-11/NC-12), reply correlation (D-10), heartbeat evaluator, DIAG ground truth.
// Spec 9.6.2, 19.5, 19.6. Arduino-free; all times are passed in (no hidden clock).
#ifndef AF_CORE_ORACLE_H
#define AF_CORE_ORACLE_H
#include "types.h"

// ---- Application-conformance channel (spec 9.6.2 + 19.5; mirrors tools/af_model/oracle.py) ----------------------
// 19.5 labels, same order/ids as the golden OUTCOME_NAMES.
enum class OutcomeDetail : uint8_t {
    CONFORMS, EXPECTED_SILENCE, UNEXPECTED_REPLY, WRONG_STATUS, WRONG_SEQUENCE, SILENT_GAP, TRANSPORT_ERROR,
    HEARTBEAT_LOSS, RESET_DETECTED, LOGGER_INVALID,
    AMBIGUOUS            // DL-C02.1: neither a DUT failure nor conformance; always carries an AmbiguityReason
};
// DL-C02.1: reason code recorded with an AMBIGUOUS outcome (log field "reason").
enum class AmbiguityReason : uint8_t { NONE, SEQ_CONTAINS_SYNC };
// SEQ_CONTAINS_SYNC: BAD_HEADER frame whose SEQ_L or SEQ_H is 0xA5 (a hunting DUT parser may start a spurious frame on it;
// SEQ is a counter and cannot be redrawn). NONE otherwise.
AmbiguityReason oracle_ambiguity_reason(const TestCase& tc);
const char*     oracle_ambiguity_name(AmbiguityReason r);   // "SEQ_CONTAINS_SYNC" / ""
// NC-12: BAD_LEN expectation is a per-DUT parser contract. NAK = NAK_LEN (default table), SILENT = NONE (measured).
enum class BadLenContract : uint8_t { NAK, SILENT };
Expect oracle_effective_expect(const TestCase& tc, BadLenContract c);

// Order: transport fault -> TRANSPORT_ERROR (NC-11: never a DUT outcome); ambiguous case -> AMBIGUOUS (DL-C02.1); Expect NONE: any reply -> UNEXPECTED_REPLY
// else EXPECTED_SILENCE; required reply: none -> SILENT_GAP; match==MALFORMED -> UNEXPECTED_REPLY; match is not
// MATCHED (NONE is treated as MATCHED = "not yet correlated") or seq != tc.wire_seq -> WRONG_SEQUENCE;
// status mismatch -> WRONG_STATUS; else CONFORMS.  A reply with valid=false && match==MALFORMED (parser rejected
// bytes) is counted as a reply (UNEXPECTED_REPLY), never as silence (DL-C02.3; Python model aligned and golden-vector covered).
OutcomeDetail oracle_classify_detail(const TestCase& tc, const Reply& r, bool timeout, bool transport_ok, BadLenContract c);

// Spec 9.2 5-value form (transport_ok assumed true, default NAK contract). Lossy: EXPECTED_SILENCE -> CONFORMS,
// WRONG_STATUS/WRONG_SEQUENCE -> UNEXPECTED_REPLY. Precondition: reply received OR timeout elapsed.
Outcome oracle_classify(const TestCase& tc, const Reply& r, bool timeout);
Outcome oracle_detail_to_outcome(OutcomeDetail d);   // TRANSPORT_ERROR / LOGGER_INVALID / AMBIGUOUS -> CONFORMS (NOT a DUT event)
bool    oracle_detail_is_dut_event(OutcomeDetail d);
const char* oracle_detail_name(OutcomeDetail d);

uint8_t oracle_expect_status(Expect e);              // 0x00/0x02/0x03; 0xFF for NONE

// ---- Reply correlation (D-10) -------------------------------------------------------------------------------
// Bounded history (16 entries each). Matches tools/af_model Correlator: MATCHED if seq==outstanding and not yet done;
// DUPLICATE if already matched; LATE if previously sent; else UNSOLICITED; unparsable -> MALFORMED.
static const uint8_t AF_CORR_HISTORY = 16;
struct CorrelationState {
    bool     awaiting;  uint16_t outstanding_seq;
    uint16_t sent[AF_CORR_HISTORY];  uint8_t sent_n, sent_head;
    uint16_t done[AF_CORR_HISTORY];  uint8_t done_n, done_head;
};
void      oracle_corr_init(CorrelationState& s);
void      oracle_corr_sent(CorrelationState& s, uint16_t wire_seq);
void      oracle_corr_timeout(CorrelationState& s);        // outstanding frame gave up; a later reply becomes LATE
MatchKind oracle_correlate(CorrelationState& s, const Reply& r);

// ---- Heartbeat evaluator (NC-09, D-07, 19.6) ----------------------------------------------------------------
static const uint32_t AF_HB_FILTER_US   = 10000;   // edges closer than 10 ms to the previous accepted edge are ignored
static const uint32_t AF_T_GRACE_MS     = 2000;
static const uint32_t AF_T_REC_MS       = 3000;
void     heartbeat_run_start();                         // clears edge_seen, ever_seen, overflow, grace
bool     heartbeat_edge(uint64_t t_us);                 // returns true if accepted (passes 10 ms filter)
void     heartbeat_note_overflow(uint32_t dropped);     // ring overflow: liveness evidence invalid for this run (NC-09)
uint32_t heartbeat_overflow_count();
bool     heartbeat_overflowed();
void     heartbeat_grace_start(uint64_t now_us);        // after dut_reset_pulse: clears edge_seen, ignores liveness 2 s
bool     heartbeat_in_grace(uint64_t now_us);
uint64_t heartbeat_last_edge_us();
uint64_t heartbeat_age_us(uint64_t now_us);     // 0 if the last edge is newer than now_us (ISR timestamp raced the caller)
// spec: alive = edge_seen_in_run AND (now - last_edge) <= T_hb. Pure liveness test: it does NOT consult grace or
// overflow. Use heartbeat_loss() for decisions.
bool     heartbeat_alive(uint64_t now_us, uint32_t t_hb_ms);
// HEARTBEAT_LOSS requires: heartbeat observed earlier in this run, not in grace, no ISR overflow, and !alive.
// After grace ends with no new edge, loss is reported (DUT did not come back); the Python model is aligned (DL-C02.2).
bool     heartbeat_loss(uint64_t now_us, uint32_t t_hb_ms);

// ---- DIAG ground truth channel -------------------------------------------------------------------------------
struct DiagTracker {
    bool     have_baseline;
    uint16_t boot;           uint8_t fault_count;  uint16_t fault_seq;
    uint8_t  invalid_streak;                       // 3 consecutive invalid => diag_unavailable
    bool     diag_unavailable;
    uint8_t  last_fault_delta;                     // fault_count increase since previous valid DIAG (mod 256)
    bool     reset_seen;                           // boot changed in the last update
};
void    oracle_diag_init(DiagTracker& t);
// Returns RESET_DETECTED when the boot counter changed relative to the previous valid DIAG, else CONFORMS.
// An invalid DIAG never changes baseline. fault_count delta is recorded (ground truth), not an Outcome.
Outcome oracle_diag_update(DiagTracker& t, const Diag& d);
#endif
