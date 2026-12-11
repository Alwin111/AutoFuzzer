// failure/ddmin.h -- delta-debugging minimiser stepper (spec 9.6.5, 19.8). Pure: the caller supplies probe outcomes.
// Mirrors tools/af_model/replay.py ddmin (parity-tested against golden DDMIN_*). Never modifies the original record.
#ifndef AF_FAILURE_DDMIN_H
#define AF_FAILURE_DDMIN_H
#include <stdint.h>
#include <stddef.h>
#include "core/types.h"

static const uint8_t AF_DDMIN_BUDGET = 64;

// Rebuild a frame from `orig` (SYNC CMD LEN SEQ_L SEQ_H payload XOR) with a reduced payload, preserving the class property:
// BAD_LEN keeps declared LEN=0xFF; BAD_CHECKSUM keeps an inverted XOR; BAD_HEADER keeps orig[0] (corrupt sync); others get
// LEN=payload length and a valid XOR. Returns frame length (0 on bad args). out must hold 64 bytes.
size_t ddmin_rebuild(const uint8_t* orig, uint8_t orig_len, MutClass cls, const uint8_t* payload, uint8_t plen, uint8_t* out);

class Ddmin {
 public:
    bool init(const uint8_t* orig, uint8_t orig_len, MutClass cls, uint8_t budget = AF_DDMIN_BUDGET);   // false if orig unusable
    // Produces the next candidate FRAME to probe. Returns false when finished (then see result()).
    bool next(uint8_t* frame_out, uint8_t& frame_len);
    // Report whether the LAST candidate reproduced the SAME failure signature.
    void report(bool reproduced);
    bool finished() const { return fin_; }
    uint8_t probes() const { return probes_; }
    uint8_t orig_payload_len() const { return olen_ >= 6 ? (uint8_t)(olen_ - 6) : 0; }
    uint8_t min_payload_len() const { return plen_; }
    bool budget_exhausted() const { return exhausted_; }
    // Final minimal frame (valid after finished()).
    size_t result_frame(uint8_t* out) const { return ddmin_rebuild(orig_, olen_, cls_, p_, plen_, out); }
 private:
    uint8_t orig_[64], olen_, p_[64], plen_, cand_[64], clen_, budget_, probes_, n_, nn_, i_;
    MutClass cls_; bool in_round_, fin_, exhausted_, awaiting_;
    void chunk_bounds(uint8_t idx, uint8_t& start, uint8_t& len) const;
};
#endif
