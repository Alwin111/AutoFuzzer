// failure/failure_record.h -- fixed-size failure record + last-16 case ring (spec 9.3, 19.8). No heap. Host-tested.
#ifndef AF_FAILURE_FAILURE_RECORD_H
#define AF_FAILURE_FAILURE_RECORD_H
#include <stdint.h>
#include <stddef.h>
#include "core/types.h"

static const uint8_t AF_REC_CASES = 16;

enum class FailEvent : uint8_t { LIVENESS_LOSS, RESET_DETECTED, MANUAL };
// Failure signature bits (what a replay/probe observes): all must match for a ddmin candidate to count as the same failure.
enum SigBit : uint8_t { SIG_LIVENESS = 1, SIG_BOOT_CHANGED = 2, SIG_FAULT_COUNT = 4 };

struct FailureRecord {
    uint32_t  id;                        // monotonic, assigned by the store
    FailEvent event;
    uint64_t  t_us;
    uint32_t  seed, prng_state;          // prng_state = state at freeze (PRNG version is run-wide, in run_start)
    char      profile[24];
    uint32_t  hb_age_ms;
    Diag      diag; bool diag_valid;     // snapshot (last DIAG known at freeze)
    uint8_t   rx_len; uint8_t rx_bytes[AF_DIAG_REPLY_LEN];   // last observed RX bytes (reply, if any)
    uint8_t   n_cases;                   // oldest..newest; the LAST one is the case in flight/just completed at the event
    TestCase  cases[AF_REC_CASES];
    uint8_t   signature;                 // SigBit mask measured by replay; 0 = not measured
    uint16_t  crc;                       // over everything above except crc and signature; set/checked by the store
};

uint16_t failure_record_crc(const FailureRecord& r);
// The stored TX bytes of the triggering case (len_tx bytes, verbatim). nullptr if the record has no case.
const TestCase* failure_trigger_case(const FailureRecord& r);

class CaseRing {
 public:
    CaseRing() : head_(0), n_(0) {}
    void clear() { head_ = 0; n_ = 0; }
    void push(const TestCase& tc) { c_[head_] = tc; head_ = (uint8_t)((head_ + 1) % AF_REC_CASES); if (n_ < AF_REC_CASES) ++n_; }
    uint8_t size() const { return n_; }
    // Copies up to 16 cases oldest..newest into r.cases and sets r.n_cases.
    void snapshot(FailureRecord& r) const;
    // Last up-to-16 wire SEQs (oldest..newest) for liveness_loss.last_seqs.
    uint8_t last_seqs(uint16_t* out) const;
 private:
    TestCase c_[AF_REC_CASES]; uint8_t head_, n_;
};
#endif
