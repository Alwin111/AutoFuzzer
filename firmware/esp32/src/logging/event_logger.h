// logging/event_logger.h -- JSONL event output (spec 9.7, 19.10, 21 `logging/event_logger`). Arduino-free, host-tested.
// Contract: every line is one JSON object; `n` is assigned when the event is FORMATTED and is strictly increasing
// (1,2,3..) within a run, even if the line is later dropped, so a drop is visible to the host as an `n` gap.
// Overflow / stalled sink => run_invalid() (never silently dropped). Lines emitted while no run is active are prefixed
// with '#' (tools/logger.py skips non-'{' preamble lines) and use a separate counter.
#ifndef AF_LOGGING_EVENT_LOGGER_H
#define AF_LOGGING_EVENT_LOGGER_H
#include <stdint.h>
#include <stddef.h>
#include "core/types.h"
#include "core/oracle.h"

namespace evlog {
// Output sink: write() must not block (returns bytes accepted); writable() = bytes currently acceptable without blocking.
struct Sink { void* ctx; size_t (*write)(void* ctx, const uint8_t* p, size_t n); size_t (*writable)(void* ctx); };

static const size_t   RING_BYTES = 8192;      // spec 9.3: buffer >= 2 KB
static const size_t   LINE_CAP   = 2048;
static const uint32_t BLOCK_US   = 2000;      // spec 9.3: block <= 2 ms, then overflow
static const uint16_t BLOCK_SPINS = 64;       // also bounded by iterations (a frozen clock must not hang)
static const uint32_t STALL_US   = 1000000;   // sink accepts nothing for 1 s with data pending => treated as disconnect
static const uint8_t  AF_NUM_OUTCOMES = 11;   // OutcomeDetail::CONFORMS..AMBIGUOUS

enum InvalidBit : uint8_t { INV_LOG_OVERFLOW = 1, INV_FORMAT = 2, INV_HB_OVERFLOW = 4, INV_DISCONNECT = 8 };

void     init(const Sink& s);
void     begin_run();                 // n = 0, overflow/invalid cleared, in_run = true. The ring is NOT flushed.
void     end_run();                   // in_run = false
bool     in_run();
uint32_t last_n();
uint32_t overflow_count();            // lines lost to ring overflow or formatting failure
uint8_t  invalid_mask();
bool     run_invalid();
void     mark_invalid(uint8_t bit);
size_t   pending();                   // bytes buffered
size_t   pump();                      // drain to sink without blocking; returns bytes written. Also detects a stalled sink.
bool     flush(uint32_t max_spins);   // test/shutdown helper: pump until empty or spins exhausted

struct RunStartInfo {
    const char *fw, *git, *flags, *profile, *board, *iface;
    uint32_t rate; uint16_t interval_ms, reply_timeout_ms, t_hb_ms; uint32_t seed; const char* prng;
    const char *policy, *mode; uint8_t adaptive; uint32_t duration_s; const char* fault_build;
    // additive, emitted only when set (default logs stay byte-identical): zero-initialise the struct
    const char* force_class; uint32_t manual_id; const char* manual_expect; uint16_t manual_len, manual_count;
};
struct RunEndInfo {
    uint32_t packets; uint32_t counts[AF_NUM_OUTCOMES]; uint32_t per_class[AF_NUM_CLASSES][AF_NUM_OUTCOMES];
    uint32_t per_class_n[AF_NUM_CLASSES]; const char* verdict; uint32_t hb_overflow;
    uint32_t unconfirmed;      // additive: manual TX frames with expect=UNKNOWN (no oracle verdict by design); emitted only when > 0
};

// All emitters return true if the line was queued. A false return has already marked the run invalid.
bool run_start(const RunStartInfo& i);               // calls begin_run() first, so n == 1
bool tx(const TestCase& tc);
bool tx_manual(const TestCase& tc, const char* expect_label);   // cls/phase "MANUAL", "manual":true; expect_label may be "UNKNOWN"
bool rx(uint16_t seq, uint8_t status, uint64_t lat_us, MatchKind m);
bool outcome(uint16_t seq, OutcomeDetail d, AmbiguityReason why = AmbiguityReason::NONE);   // AMBIGUOUS always carries reason
bool diag(const Diag& d);
bool liveness_loss(uint32_t age_ms, const uint16_t* last_seqs, uint8_t n);
bool recovery(uint32_t ms, uint16_t boot);
bool replay(const char* mode, uint32_t R, uint32_t k, const char* klass, uint32_t rec);
bool minimise(uint32_t rec, uint32_t orig, uint32_t min, uint32_t probes, const uint8_t* bytes, size_t nbytes);
bool transport_error(int32_t seq /* <0: none */, const char* code, uint32_t consecutive);
bool cli_error(const char* msg, const char* cmd);
// Generic command response: members is a pre-formatted JSON member list WITHOUT braces (e.g. "\"ok\":true"). Event name cli_resp.
bool cli_resp(const char* cmd, const char* members);
bool run_end(const RunEndInfo& i);                   // sets log_overflow from overflow_count(); then end_run()

const char* class_name(MutClass c);
const char* phase_name(Phase p);
const char* expect_name(Expect e);
const char* match_name(MatchKind m);
}  // namespace evlog
#endif
