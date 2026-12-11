// core/replay.h -- bounded exact-replay engine behind callbacks (spec 9.6.5, 19.8, O2). Arduino-free, no heap.
// Transmits the stored bytes VERBATIM (a scratch copy is handed to the callback; the record is const and never altered).
// Missing bytes (null / zero length) or R == 0 or an over-long record rejects the replay. Mirrors af_model.replay.replay.
// Note: failure/probe.h ReplayEngine is the non-blocking hardware state machine; this is the callback form (namespace afreplay).
#ifndef AF_CORE_REPLAY_H
#define AF_CORE_REPLAY_H
#include <stdint.h>
#include <stddef.h>

namespace afreplay {

enum class Mode : uint8_t { COLD, WARM };
enum class Class : uint8_t { DETERMINISTIC, INTERMITTENT, NOT_REPRODUCED };
enum class Status : uint8_t { OK, REJECTED_MISSING_BYTES, REJECTED_BAD_R, REJECTED_NO_CALLBACK, REJECTED_TOO_LONG };

struct Callbacks {                                   // all operate on `ctx`
    void*  ctx;
    void (*reset)(void* ctx);                        // cold mode only: validated DUT reset + wait alive + baseline (required for COLD)
    void (*transmit)(void* ctx, const uint8_t* bytes, uint8_t len_bytes);   // required
    bool (*failed)(void* ctx);                       // required: evaluated after the observation window
};

struct Result { Status status; Mode mode; uint32_t R_iterations, k_failures; Class cls; };

Class classify(uint32_t k_failures, uint32_t R_iterations);   // precondition 0<=k<=R, R>0 (else NOT_REPRODUCED)
const char* class_name(Class c);                               // "DETERMINISTIC" / "INTERMITTENT" / "NOT_REPRODUCED"
Result replay(const uint8_t* stored, uint8_t stored_len_bytes, Mode mode, uint32_t R_iterations, const Callbacks& cb);

}  // namespace afreplay
#endif
