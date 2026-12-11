// core/ddmin.h -- bounded callback-driven delta-debugging minimiser (spec 9.6.5, 19.8, D-09). Arduino-free, no heap.
// Mirrors tools/af_model/replay.py ddmin exactly (same candidate order, same results; parity: test_ddmin.cpp).
// The original frame is read-only. The probe is the hardware-in-the-loop replay of one candidate (reset, transmit, observe)
// and returns the observed failure SIGNATURE; a candidate is kept only if it equals the target (same failure, not any failure).
// Note: failure/ddmin.{h,cpp} is the stepper used by ProbeMachine; this is the callback form with distinct names (namespace afmin).
#ifndef AF_CORE_DDMIN_H
#define AF_CORE_DDMIN_H
#include <stdint.h>
#include <stddef.h>
#include "types.h"

namespace afmin {

static const uint8_t PROBE_BUDGET_PROBES = 64;   // spec 9.6.5
static const uint8_t MAX_FRAME_BYTES     = 64;   // = AF_FRAME_BUF
static const uint8_t MAX_PAYLOAD_BYTES   = 58;   // = AF_PAYLOAD_LIMIT
static const uint8_t MAX_REMOVED_RANGES  = 32;   // bound on removed-range report (29 is the worst case for 58 bytes)

// Observes one candidate frame (len_bytes long) and returns its failure signature (0 = no failure). `frame` is a scratch
// copy; the callee must not keep the pointer.
typedef uint8_t (*ProbeFn)(void* ctx, const uint8_t* frame, uint8_t len_bytes);

enum class Status : uint8_t { OK, BUDGET_EXHAUSTED, REJECTED_BAD_INPUT };

struct Range { uint8_t start_byte, len_bytes; };   // offsets are into the ORIGINAL payload

struct Result {
    Status  status;
    uint8_t orig_payload_len_bytes, min_payload_len_bytes;
    uint8_t probes_used, reproductions;            // probes whose signature matched the target
    uint8_t min_frame_len_bytes, orig_frame_len_bytes;
    uint8_t min_frame[MAX_FRAME_BYTES];            // derived candidate bytes
    uint8_t kept_orig_index[MAX_PAYLOAD_BYTES];    // original payload index of each retained byte (min_payload_len_bytes valid)
    uint8_t n_removed_ranges;
    Range   removed[MAX_REMOVED_RANGES];
    bool    budget_exhausted() const { return status == Status::BUDGET_EXHAUSTED; }
    // min_bytes / original_bytes in parts per 1000 (no float).
    uint16_t ratio_permille() const { return orig_frame_len_bytes ? (uint16_t)((1000u * min_frame_len_bytes) / orig_frame_len_bytes) : 0; }
};

// Rebuild a frame from `orig` with a reduced payload, preserving the class property (19.8): BAD_LEN keeps LEN=0xFF,
// BAD_CHECKSUM keeps an inverted XOR, BAD_HEADER keeps orig[0]; others get LEN=payload length and valid XOR.
// Returns frame length, 0 on bad args. `out` must hold 64 bytes.
size_t rebuild_candidate(const uint8_t* orig, uint8_t orig_len_bytes, MutClass cls, const uint8_t* payload, uint8_t payload_len_bytes, uint8_t* out);

// Runs ddmin. Preconditions (19.8): caller already has a DETERMINISTIC cold replay; target_signature != 0. `orig` is never
// written. On budget exhaustion returns the best (partial) result so far with status BUDGET_EXHAUSTED.
// Result is always fully populated except on REJECTED_BAD_INPUT (null args, orig_len_bytes<6 or >64, target 0, budget 0).
Result minimise(const uint8_t* orig, uint8_t orig_len_bytes, MutClass cls, ProbeFn probe, void* ctx,
                uint8_t target_signature, uint8_t budget_probes = PROBE_BUDGET_PROBES);

}  // namespace afmin
#endif
