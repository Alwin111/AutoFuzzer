#include "mutation.h"
#include "prng.h"
#include "frame.h"

// Draw order (spec 19.3; identical to tools/af_model/mutation.py), after any campaign_select draws by the caller:
//   (1) header draws: BAD_HEADER sync = ONE draw v=range(254)+1, sync = v>=0xA5 ? v+1 : v ; SEQ_JUMP offset 0x100+range(0xFF00)
//   (2) RANDOM length 1+range(max)
//   (3) payload bytes in index order (low 8 bits of next); BAD_HEADER/TRUNCATED: a 0xA5 byte is replaced in place by
//       further byte draws
//   (4) BAD_HEADER only: while the XOR byte == 0xA5 the LAST payload byte is redrawn (non-0xA5)
//   (5) checksum / deliberate corruption (no draws)
// SEQ bytes are a counter and are never redrawn (DL-C01 item 7).

static void finish_fail(TestCase& tc) { tc.len_tx = 0; tc.len_full = 0; tc.expect = Expect::NONE; }

bool mutation_build(TestCase& tc, MutClass c, uint16_t seq, const Profile& p) {
    tc.cls = c;
    tc.seq = seq;
    tc.wire_seq = seq;
    tc.prng_before = prng_state();
    tc.prng_after = tc.prng_before;
    for (uint8_t i = 0; i < AF_FRAME_BUF; ++i) tc.bytes[i] = 0;
    if (!frame_expected_valid(c) || p.max_payload == 0 || p.max_payload > AF_PAYLOAD_LIMIT ||
        p.overlength_len > AF_PAYLOAD_LIMIT || p.overlength_len <= p.max_payload) {
        finish_fail(tc);
        return false;
    }
    tc.expect = frame_expected(c);

    uint8_t payload[AF_PAYLOAD_LIMIT];
    uint8_t len = AF_VALID_LEN;
    uint8_t sync = AF_SYNC;
    uint16_t wire_seq = seq;

    switch (c) {
        case MutClass::EMPTY:      len = 0; break;
        case MutClass::MAX_LEN:    len = p.max_payload; break;
        case MutClass::OVERLENGTH: len = p.overlength_len; break;
        case MutClass::TRUNCATED:  len = AF_TRUNC_LEN; break;
        case MutClass::RANDOM:     len = (uint8_t)(1u + prng_range(p.max_payload)); break;
        case MutClass::BAD_HEADER: {
            const uint8_t v = (uint8_t)(prng_range(254) + 1u);
            sync = (v >= AF_SYNC) ? (uint8_t)(v + 1u) : v;
            break;
        }
        case MutClass::SEQ_JUMP:
            wire_seq = (uint16_t)(seq + 0x0100u + prng_range(0xFF00u));
            break;
        default: break;
    }
    const bool avoid = (c == MutClass::BAD_HEADER || c == MutClass::TRUNCATED);
    const uint8_t declared = (c == MutClass::BAD_LEN) ? (uint8_t)0xFF : len;   // BAD_LEN: body is 8 payload bytes
    for (uint8_t i = 0; i < len; ++i) {
        uint8_t v = prng_byte();
        if (avoid) while (v == AF_SYNC) v = prng_byte();
        payload[i] = v;
    }
    uint8_t xr = 0;
    {
        uint8_t hdr[5] = { AF_SYNC, AF_CMD_DATA, declared, (uint8_t)(wire_seq & 0xFF), (uint8_t)(wire_seq >> 8) };
        xr = (uint8_t)(xor_bytes(hdr + 1, 4) ^ xor_bytes(payload, len));
        if (c == MutClass::BAD_HEADER) {
            while (xr == AF_SYNC) {
                uint8_t v = prng_byte();
                while (v == AF_SYNC) v = prng_byte();
                xr = (uint8_t)(xr ^ payload[len - 1] ^ v);   // replace last payload byte, keep XOR consistent
                payload[len - 1] = v;
            }
        }
        if (c == MutClass::BAD_CHECKSUM) xr = (uint8_t)~xr;
        tc.bytes[0] = sync; tc.bytes[1] = AF_CMD_DATA; tc.bytes[2] = declared;
        tc.bytes[3] = hdr[3]; tc.bytes[4] = hdr[4];
        for (uint8_t i = 0; i < len; ++i) tc.bytes[5 + i] = payload[i];
        tc.bytes[5 + len] = xr;
    }
    tc.wire_seq = wire_seq;
    tc.len_full = (uint8_t)(AF_FRAME_OVERHEAD + len);
    tc.len_tx = (c == MutClass::TRUNCATED) ? AF_TRUNC_TX : tc.len_full;
    tc.prng_after = prng_state();
    return true;
}
