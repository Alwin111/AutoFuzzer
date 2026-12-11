#include "ddmin.h"
#include "frame.h"
#include <string.h>

namespace afmin {

size_t rebuild_candidate(const uint8_t* o, uint8_t olen, MutClass cls, const uint8_t* pl, uint8_t plen, uint8_t* out) {
    if (!o || !out || olen < 6 || (plen && !pl) || plen > MAX_PAYLOAD_BYTES) return 0;
    out[0] = o[0]; out[1] = o[1];
    out[2] = (cls == MutClass::BAD_LEN) ? 0xFF : plen;
    out[3] = o[3]; out[4] = o[4];
    if (plen) memcpy(out + 5, pl, plen);
    uint8_t x = xor_bytes(out + 1, (size_t)4 + plen);
    if (cls == MutClass::BAD_CHECKSUM) x = (uint8_t)~x;
    out[5 + plen] = x;
    return (size_t)6 + plen;
}

static void finish(Result& r, const uint8_t* orig, uint8_t olen, MutClass cls, const uint8_t* p, uint8_t plen, const uint8_t* idx) {
    r.min_payload_len_bytes = plen;
    r.orig_frame_len_bytes = olen;
    r.min_frame_len_bytes = (uint8_t)rebuild_candidate(orig, olen, cls, p, plen, r.min_frame);
    memcpy(r.kept_orig_index, idx, plen);
    // removed ranges = gaps in the kept index list
    r.n_removed_ranges = 0;
    uint8_t pos = 0;
    for (uint8_t i = 0; i <= plen; ++i) {
        const uint8_t next = (i < plen) ? idx[i] : r.orig_payload_len_bytes;
        if (next > pos && r.n_removed_ranges < MAX_REMOVED_RANGES) {
            r.removed[r.n_removed_ranges].start_byte = pos;
            r.removed[r.n_removed_ranges].len_bytes = (uint8_t)(next - pos);
            ++r.n_removed_ranges;
        }
        pos = (uint8_t)(next + 1);
    }
}

Result minimise(const uint8_t* orig, uint8_t olen, MutClass cls, ProbeFn probe, void* ctx, uint8_t target, uint8_t budget) {
    Result r; memset(&r, 0, sizeof r);
    if (!orig || !probe || olen < 6 || olen > MAX_FRAME_BYTES || target == 0 || budget == 0) { r.status = Status::REJECTED_BAD_INPUT; return r; }
    uint8_t P[MAX_PAYLOAD_BYTES], I[MAX_PAYLOAD_BYTES];          // current payload and original indices
    uint8_t plen = (uint8_t)(olen - 6);
    memcpy(P, orig + 5, plen);
    for (uint8_t i = 0; i < plen; ++i) I[i] = i;
    r.orig_payload_len_bytes = plen;
    r.status = Status::OK;
    uint8_t n = 2;                                               // same unclamped n as the Python reference
    while (plen >= 2) {
        const uint8_t nn = n < plen ? n : plen;                  // _split clamps n to len(P)
        const uint8_t q = (uint8_t)(plen / nn), rem = (uint8_t)(plen % nn);
        bool found = false;
        for (uint8_t i = 0; i < nn; ++i) {
            const uint8_t s = (uint8_t)(i * q + (i < rem ? i : rem)), l = (uint8_t)(q + (i < rem ? 1 : 0));
            if (r.probes_used >= budget) { r.status = Status::BUDGET_EXHAUSTED; finish(r, orig, olen, cls, P, plen, I); return r; }
            uint8_t C[MAX_PAYLOAD_BYTES], CI[MAX_PAYLOAD_BYTES];
            const uint8_t cl = (uint8_t)(plen - l);
            memcpy(C, P, s); memcpy(C + s, P + s + l, (size_t)(plen - s - l));
            memcpy(CI, I, s); memcpy(CI + s, I + s + l, (size_t)(plen - s - l));
            uint8_t frame[MAX_FRAME_BYTES];
            const uint8_t flen = (uint8_t)rebuild_candidate(orig, olen, cls, C, cl, frame);
            ++r.probes_used;
            if (probe(ctx, frame, flen) == target) {
                ++r.reproductions;
                memcpy(P, C, cl); memcpy(I, CI, cl); plen = cl;
                n = (uint8_t)(n > 2 ? n - 1 : 2);
                found = true;
                break;
            }
        }
        if (!found) {
            if (n >= plen) break;
            n = (uint8_t)((2u * n < plen) ? 2u * n : plen);
        }
    }
    finish(r, orig, olen, cls, P, plen, I);
    return r;
}

}  // namespace afmin
