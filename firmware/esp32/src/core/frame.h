// core/frame.h -- bounded frame build/parse, XOR_CHECKSUM (not a CRC). Spec 9.3, 9.6.1, 19.1, NC-08.
#ifndef AF_CORE_FRAME_H
#define AF_CORE_FRAME_H
#include "types.h"

// `f` points at the SYNC byte; `n` = number of leading bytes covered (SYNC + CMD + LEN + SEQ_L + SEQ_H + payload,
// checksum byte EXCLUDED), i.e. n = 5 + payload bytes. Result = XOR of f[1..n-1] (SYNC excluded). Matches the Python
// model/golden xor_cases (DL-C01 item 6). Returns 0 and reads nothing if f==nullptr or n > AF_FRAME_BUF-1.
uint8_t frame_xor(const uint8_t* f, uint8_t n);
// XOR over an arbitrary byte run (used for BAD_LEN where declared LEN != transmitted body).
uint8_t xor_bytes(const uint8_t* p, size_t n);

// Builds SYNC CMD LEN SEQ_L SEQ_H payload XOR. Returns total size, or 0 if len > AF_PAYLOAD_LIMIT / out_cap too small /
// payload==nullptr with len>0. Oversize is rejected BEFORE any write to `out`.
size_t frame_build_valid_n(uint8_t* out, size_t out_cap, uint8_t cmd, uint16_t seq, const uint8_t* payload, uint8_t len);
size_t frame_build_valid(uint8_t* out, uint8_t cmd, uint16_t seq, const uint8_t* payload, uint8_t len);  // out_cap = AF_FRAME_BUF

Expect  frame_expected(MutClass c);      // table 9.6.1; invalid class (>=COUNT) returns Expect::NONE -- callers must check frame_expected_valid()
bool    frame_expected_valid(MutClass c);

// Reply: 5A SEQ_L SEQ_H STATUS (4 bytes, no XOR). On success r.valid=true, match=NONE (set by oracle correlation).
// On bad length/sync r.valid=false, r.match=MALFORMED. Returns r.valid. t_rx_us is left untouched.
bool frame_parse_reply(const uint8_t* b, size_t n, Reply& r);
// DIAG: 5B SEQ_L SEQ_H 00 BOOT_L BOOT_H FLAGS FCOUNT FSEQ_L FSEQ_H XOR ; XOR over bytes 1..9. 11 bytes exactly.
bool frame_parse_diag(const uint8_t* b, size_t n, Diag& d);
// Encoders (used by DUT mock, tests, loopback self-test).
size_t frame_build_reply(uint8_t* out, uint16_t seq, uint8_t status);        // 4 bytes
size_t frame_build_diag_request(uint8_t* out, uint16_t seq);                  // 6 bytes

// Incremental byte-stream assembler for UART (sync-hunt on 0x5A / 0x5B, 20 ms idle clears a partial frame).
// Bounded: fixed 11-byte buffer. Emits at most one item per feed() call.
struct ReplyAssembler {
    enum Kind : uint8_t { NONE, REPLY, DIAG, MALFORMED_DIAG };
    uint8_t  buf[AF_DIAG_REPLY_LEN];
    uint8_t  n;                // bytes collected, 0 => hunting
    uint64_t last_byte_us;
    uint32_t discarded_bytes;  // noise bytes skipped while hunting
    uint32_t idle_resets;
};
void                 reply_asm_init(ReplyAssembler& a);
ReplyAssembler::Kind reply_asm_feed(ReplyAssembler& a, uint8_t byte, uint64_t now_us, Reply& r, Diag& d);
void                 reply_asm_idle(ReplyAssembler& a, uint64_t now_us);   // call periodically; drops partial after 20 ms
#endif
