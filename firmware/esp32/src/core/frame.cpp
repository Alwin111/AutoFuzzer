#include "frame.h"

uint8_t xor_bytes(const uint8_t* p, size_t n) {
    uint8_t x = 0;
    for (size_t i = 0; i < n; ++i) x ^= p[i];
    return x;
}

uint8_t frame_xor(const uint8_t* f, uint8_t n) {
    if (f == nullptr || n < 1 || n > AF_FRAME_BUF - 1) return 0;
    return xor_bytes(f + 1, (size_t)n - 1);   // CMD LEN SEQ_L SEQ_H payload
}

size_t frame_build_valid_n(uint8_t* out, size_t out_cap, uint8_t cmd, uint16_t seq, const uint8_t* payload, uint8_t len) {
    if (out == nullptr || len > AF_PAYLOAD_LIMIT) return 0;                 // reject oversize before any access
    if (len > 0 && payload == nullptr) return 0;
    const size_t total = (size_t)AF_FRAME_OVERHEAD + len;
    if (out_cap < total) return 0;
    out[0] = AF_SYNC; out[1] = cmd; out[2] = len;
    out[3] = (uint8_t)(seq & 0xFF); out[4] = (uint8_t)(seq >> 8);
    for (uint8_t i = 0; i < len; ++i) out[5 + i] = payload[i];
    out[5 + len] = frame_xor(out, (uint8_t)(5 + len));
    return total;
}
size_t frame_build_valid(uint8_t* out, uint8_t cmd, uint16_t seq, const uint8_t* payload, uint8_t len) {
    return frame_build_valid_n(out, AF_FRAME_BUF, cmd, seq, payload, len);
}

bool frame_expected_valid(MutClass c) { return static_cast<uint8_t>(c) < AF_NUM_CLASSES; }

Expect frame_expected(MutClass c) {
    switch (c) {
        case MutClass::VALID:      return Expect::ACK;
        case MutClass::EMPTY:      return Expect::ACK;
        case MutClass::MAX_LEN:    return Expect::ACK;
        case MutClass::OVERLENGTH: return Expect::NAK_LEN;
        case MutClass::BAD_CHECKSUM: return Expect::NAK_CHECKSUM;
        case MutClass::TRUNCATED:  return Expect::NONE;
        case MutClass::RANDOM:     return Expect::ACK;
        case MutClass::BAD_HEADER: return Expect::NONE;
        case MutClass::BAD_LEN:    return Expect::NAK_LEN;
        case MutClass::SEQ_JUMP:   return Expect::ACK;
        default:                   return Expect::NONE;
    }
}

bool frame_parse_reply(const uint8_t* b, size_t n, Reply& r) {
    r.valid = false; r.status = 0; r.seq = 0; r.match = MatchKind::MALFORMED;
    if (b == nullptr || n != AF_REPLY_LEN || b[0] != AF_REPLY_SYNC) return false;
    r.valid = true;
    r.seq = (uint16_t)(b[1] | ((uint16_t)b[2] << 8));
    r.status = b[3];
    r.match = MatchKind::NONE;
    return true;
}

bool frame_parse_diag(const uint8_t* b, size_t n, Diag& d) {
    d.valid = false; d.boot = 0; d.flags = 0; d.fault_count = 0; d.fault_seq = 0;
    if (b == nullptr || n != AF_DIAG_REPLY_LEN || b[0] != AF_DIAG_SYNC) return false;
    if (xor_bytes(b + 1, 9) != b[10]) return false;
    d.boot = (uint16_t)(b[4] | ((uint16_t)b[5] << 8));
    d.flags = b[6];
    d.fault_count = b[7];
    d.fault_seq = (uint16_t)(b[8] | ((uint16_t)b[9] << 8));
    d.valid = true;
    return true;
}

size_t frame_build_reply(uint8_t* out, uint16_t seq, uint8_t status) {
    out[0] = AF_REPLY_SYNC; out[1] = (uint8_t)(seq & 0xFF); out[2] = (uint8_t)(seq >> 8); out[3] = status;
    return AF_REPLY_LEN;
}
size_t frame_build_diag_request(uint8_t* out, uint16_t seq) {
    return frame_build_valid_n(out, AF_FRAME_BUF, AF_CMD_DIAG, seq, nullptr, 0);
}

static const uint64_t ASM_IDLE_US = 20000;   // spec 9.3: 20 ms idle clears partial reply

void reply_asm_init(ReplyAssembler& a) {
    a.n = 0; a.last_byte_us = 0; a.discarded_bytes = 0; a.idle_resets = 0;
    for (uint8_t i = 0; i < AF_DIAG_REPLY_LEN; ++i) a.buf[i] = 0;
}
void reply_asm_idle(ReplyAssembler& a, uint64_t now_us) {
    if (a.n > 0 && now_us - a.last_byte_us > ASM_IDLE_US) { a.n = 0; ++a.idle_resets; }
}
ReplyAssembler::Kind reply_asm_feed(ReplyAssembler& a, uint8_t byte, uint64_t now_us, Reply& r, Diag& d) {
    reply_asm_idle(a, now_us);
    a.last_byte_us = now_us;
    if (a.n == 0) {
        if (byte != AF_REPLY_SYNC && byte != AF_DIAG_SYNC) { ++a.discarded_bytes; return ReplyAssembler::NONE; }
        a.buf[0] = byte; a.n = 1;
        return ReplyAssembler::NONE;
    }
    a.buf[a.n++] = byte;                                   // n <= 11 by construction (see completion checks)
    const uint8_t need = (a.buf[0] == AF_REPLY_SYNC) ? AF_REPLY_LEN : AF_DIAG_REPLY_LEN;
    if (a.n < need) return ReplyAssembler::NONE;
    a.n = 0;
    if (need == AF_REPLY_LEN) {
        frame_parse_reply(a.buf, AF_REPLY_LEN, r);
        r.t_rx_us = now_us;
        return ReplyAssembler::REPLY;
    }
    if (frame_parse_diag(a.buf, AF_DIAG_REPLY_LEN, d)) return ReplyAssembler::DIAG;
    return ReplyAssembler::MALFORMED_DIAG;
}
