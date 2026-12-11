#include "replay.h"
#include <string.h>

namespace afreplay {

Class classify(uint32_t k, uint32_t R) {
    if (R == 0 || k > R) return Class::NOT_REPRODUCED;
    return k == R ? Class::DETERMINISTIC : (k > 0 ? Class::INTERMITTENT : Class::NOT_REPRODUCED);
}
const char* class_name(Class c) {
    return c == Class::DETERMINISTIC ? "DETERMINISTIC" : (c == Class::INTERMITTENT ? "INTERMITTENT" : "NOT_REPRODUCED");
}

Result replay(const uint8_t* stored, uint8_t len, Mode mode, uint32_t R, const Callbacks& cb) {
    Result r; r.status = Status::OK; r.mode = mode; r.R_iterations = R; r.k_failures = 0; r.cls = Class::NOT_REPRODUCED;
    if (!stored || len == 0) { r.status = Status::REJECTED_MISSING_BYTES; return r; }
    if (len > 64) { r.status = Status::REJECTED_TOO_LONG; return r; }
    if (R == 0) { r.status = Status::REJECTED_BAD_R; return r; }
    if (!cb.transmit || !cb.failed || (mode == Mode::COLD && !cb.reset)) { r.status = Status::REJECTED_NO_CALLBACK; return r; }
    for (uint32_t i = 0; i < R; ++i) {
        if (mode == Mode::COLD) cb.reset(cb.ctx);
        uint8_t scratch[64]; memcpy(scratch, stored, len);     // fresh verbatim copy each iteration; stored stays untouched
        cb.transmit(cb.ctx, scratch, len);
        if (cb.failed(cb.ctx)) ++r.k_failures;
    }
    r.cls = classify(r.k_failures, R);
    return r;
}

}  // namespace afreplay
