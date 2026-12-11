#include "failure_record.h"
#include <string.h>

static uint16_t crc16(uint16_t c, const uint8_t* p, size_t n) {          // CRC-16/CCITT-FALSE
    for (size_t i = 0; i < n; ++i) { c ^= (uint16_t)(p[i] << 8); for (int b = 0; b < 8; ++b) c = (c & 0x8000) ? (uint16_t)((c << 1) ^ 0x1021) : (uint16_t)(c << 1); }
    return c;
}
static uint16_t u32c(uint16_t c, uint32_t v) { uint8_t b[4] = {(uint8_t)v, (uint8_t)(v >> 8), (uint8_t)(v >> 16), (uint8_t)(v >> 24)}; return crc16(c, b, 4); }

uint16_t failure_record_crc(const FailureRecord& r) {
    uint16_t c = 0xFFFF;
    c = u32c(c, r.id); c = u32c(c, (uint32_t)r.event); c = u32c(c, (uint32_t)r.t_us); c = u32c(c, (uint32_t)(r.t_us >> 32));
    c = u32c(c, r.seed); c = u32c(c, r.prng_state); c = crc16(c, (const uint8_t*)r.profile, sizeof(r.profile));
    c = u32c(c, r.hb_age_ms); c = u32c(c, r.diag_valid); c = u32c(c, r.diag.boot); c = u32c(c, r.diag.flags);
    c = u32c(c, r.diag.fault_count); c = u32c(c, r.diag.fault_seq);
    c = crc16(c, &r.rx_len, 1); c = crc16(c, r.rx_bytes, sizeof(r.rx_bytes)); c = crc16(c, &r.n_cases, 1);
    for (uint8_t i = 0; i < r.n_cases && i < AF_REC_CASES; ++i) {
        const TestCase& t = r.cases[i];
        c = u32c(c, t.idx); c = u32c(c, t.seq); c = u32c(c, t.wire_seq); c = u32c(c, (uint32_t)t.cls); c = u32c(c, (uint32_t)t.phase);
        c = u32c(c, (uint32_t)t.expect); c = u32c(c, t.prng_before); c = u32c(c, t.prng_after);
        c = u32c(c, t.len_tx); c = u32c(c, t.len_full); c = crc16(c, t.bytes, t.len_tx > AF_FRAME_BUF ? AF_FRAME_BUF : t.len_tx);
    }
    return c;
}
const TestCase* failure_trigger_case(const FailureRecord& r) {
    if (r.n_cases == 0 || r.n_cases > AF_REC_CASES) return nullptr;
    const TestCase& t = r.cases[r.n_cases - 1];
    return (t.len_tx == 0 || t.len_tx > AF_FRAME_BUF) ? nullptr : &t;
}
void CaseRing::snapshot(FailureRecord& r) const {
    r.n_cases = n_;
    const uint8_t start = (uint8_t)((head_ + AF_REC_CASES - n_) % AF_REC_CASES);
    for (uint8_t i = 0; i < n_; ++i) r.cases[i] = c_[(start + i) % AF_REC_CASES];
}
uint8_t CaseRing::last_seqs(uint16_t* out) const {
    const uint8_t start = (uint8_t)((head_ + AF_REC_CASES - n_) % AF_REC_CASES);
    for (uint8_t i = 0; i < n_; ++i) out[i] = c_[(start + i) % AF_REC_CASES].wire_seq;
    return n_;
}
