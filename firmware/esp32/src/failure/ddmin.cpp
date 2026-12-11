#include "ddmin.h"
#include "core/ddmin.h"
#include <string.h>

size_t ddmin_rebuild(const uint8_t* o, uint8_t olen, MutClass cls, const uint8_t* pl, uint8_t plen, uint8_t* out) {
    return afmin::rebuild_candidate(o, olen, cls, pl, plen, out);       // single implementation, in core (parity-tested vs Python)
}

bool Ddmin::init(const uint8_t* orig, uint8_t olen, MutClass cls, uint8_t budget) {
    if (!orig || olen < 6 || olen > AF_FRAME_BUF) return false;
    memcpy(orig_, orig, olen); olen_ = olen; cls_ = cls; budget_ = budget;
    plen_ = (uint8_t)(olen - 6); memcpy(p_, orig + 5, plen_);
    probes_ = 0; n_ = 2; nn_ = 0; i_ = 0; in_round_ = fin_ = exhausted_ = awaiting_ = false; clen_ = 0;
    return true;
}
void Ddmin::chunk_bounds(uint8_t idx, uint8_t& start, uint8_t& len) const {
    const uint8_t q = (uint8_t)(plen_ / nn_), r = (uint8_t)(plen_ % nn_);
    start = (uint8_t)(idx * q + (idx < r ? idx : r)); len = (uint8_t)(q + (idx < r ? 1 : 0));
}
bool Ddmin::next(uint8_t* frame_out, uint8_t& frame_len) {
    if (fin_ || awaiting_) return false;
    for (;;) {
        if (!in_round_) {
            if (plen_ < 2) { fin_ = true; return false; }
            nn_ = n_ < plen_ ? n_ : plen_; i_ = 0; in_round_ = true;
        }
        if (i_ < nn_) {
            if (probes_ >= budget_) { exhausted_ = true; fin_ = true; return false; }
            uint8_t s, l; chunk_bounds(i_, s, l);
            uint8_t cand[64]; uint8_t cl = 0;
            memcpy(cand, p_, s); cl = s; memcpy(cand + cl, p_ + s + l, (size_t)(plen_ - s - l)); cl = (uint8_t)(cl + plen_ - s - l);
            memcpy(cand_, cand, cl); clen_ = cl;
            ++probes_; awaiting_ = true;
            frame_len = (uint8_t)ddmin_rebuild(orig_, olen_, cls_, cand_, clen_, frame_out);
            return true;
        }
        in_round_ = false;                      // round finished with no reproducing chunk removal
        if (n_ >= plen_) { fin_ = true; return false; }
        n_ = (uint8_t)((2 * n_ < plen_) ? 2 * n_ : plen_);
    }
}
void Ddmin::report(bool reproduced) {
    if (!awaiting_) return;
    awaiting_ = false;
    if (reproduced) { memcpy(p_, cand_, clen_); plen_ = clen_; n_ = (uint8_t)(n_ > 2 ? n_ - 1 : 2); in_round_ = false; }
    else ++i_;
}
