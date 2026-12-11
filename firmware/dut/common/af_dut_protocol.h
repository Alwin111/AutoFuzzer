// af_dut_protocol.h -- Arduino-free, bounded DUT-side frame parser (spec 9.4.1, 9.4.2, 19.1, NC-08, NC-12).
// C++11 only (AVR-GCC compatible): no heap, no exceptions, no <string>/<cstring>. Host-testable (UT-18).
//
// Usage from a board main loop (time source is injected, never read here):
//     AfState st; af_state_boot(st, preserved_magic_ok);
//     AfDutParser<AF_MAX_PAYLOAD> parser(&st, AF_FAULT, idle_gap_us);
//     ... on each received byte:   AfResult r = parser.feed(byte, micros());   handle r
//     ... each loop():            AfResult r = parser.tick(micros());          handle r (inter-byte timeout, F3)
// The parser never hangs, resets or stalls itself: seeded-fault *effects* are returned in AfResult::effect and are
// performed by the board glue. The fault is recorded in AfState BEFORE the effect is reported (D-19).
#ifndef AF_DUT_PROTOCOL_H
#define AF_DUT_PROTOCOL_H
#include <stdint.h>
#include <stddef.h>

#ifndef AF_MAX_PAYLOAD
#define AF_MAX_PAYLOAD 32          // 32 for UART/SPI profiles, 16 for I2C profiles (D-18)
#endif
#ifndef AF_FAULT
#define AF_FAULT 0
#endif

namespace af_dut {
static const uint8_t  SYNC = 0xA5, REPLY_SYNC = 0x5A, DIAG_SYNC = 0x5B;
static const uint8_t  CMD_DATA = 0x01, CMD_DIAG = 0x02;
static const uint8_t  ST_ACK = 0x00, ST_NAK_LEN = 0x02, ST_NAK_CRC = 0x03;
// Elapsed time that tolerates a clock that steps BACK by a few ms. On STM32duino micros() called with interrupts masked can return
// a value ~1 ms stale when SysTick rolls over; the plain unsigned difference then wraps to ~4e9 and falsely trips the inter-byte
// timeout mid-frame (hardware finding DBG-003: 6 of 10 UART frames dropped). A backwards step counts as 0 elapsed.
static inline uint32_t elapsed_us(uint32_t now, uint32_t last) { const int32_t d = (int32_t)(now - last); return d < 0 ? 0u : (uint32_t)d; }
static const uint32_t INTERBYTE_TIMEOUT_US = 30000;      // 9.4.1: silently back to WAIT_SYNC
static const uint32_t MIN_DISCARD_GAP_US   = 3000;       // max(3 ms, 5 character times)
static const uint32_t STALL_MS_F2          = 2000;
static const uint32_t STATE_MAGIC          = 0xAF5EED01u;
static const uint8_t  MAX_REPLY_BYTES      = 11;
static const uint8_t  F3_MIN_BYTES         = 8;
static const uint32_t HEARTBEAT_HALF_PERIOD_MS = 100;

// Idle gap after an over-length NAK: max(3 ms, 5 character times at `baud`, 10 bit/char). baud==0 -> 3 ms.
inline uint32_t discard_gap_us(uint32_t baud) {
    uint32_t five = baud ? (uint32_t)(((uint64_t)5u * 10u * 1000000u) / baud) : 0;
    return five > MIN_DISCARD_GAP_US ? five : MIN_DISCARD_GAP_US;
}
}  // namespace af_dut

// `.noinit` image (spec 9.4.1). Board glue places an instance in .noinit; on host it is an ordinary struct.
struct AfState {
    uint32_t magic;
    uint16_t boot;
    uint8_t  fault_count;
    uint16_t fault_seq;
};
// If magic != STATE_MAGIC: initialise (boot=1, fault_count=0, fault_seq=0) else boot++.
inline void af_state_boot(AfState& s) {
    if (s.magic != af_dut::STATE_MAGIC) { s.magic = af_dut::STATE_MAGIC; s.boot = 1; s.fault_count = 0; s.fault_seq = 0; }
    else { s.boot = (uint16_t)(s.boot + 1); }
}

enum AfEffect : uint8_t { AF_FX_NONE = 0, AF_FX_HANG, AF_FX_STALL_2000MS, AF_FX_RESET };

struct AfResult {
    uint8_t  reply_len;                       // 0 = no reply
    uint8_t  reply[af_dut::MAX_REPLY_BYTES];
    uint8_t  effect;                          // AfEffect; reply (if any) is to be sent AFTER the effect completes
    uint8_t  fault_id;                        // fault that fired (0 = none)
    bool     frame_accepted;                  // a complete, valid CMD_DATA frame was ACKed
};

enum AfParserState : uint8_t { AF_WAIT_SYNC, AF_CMD, AF_LEN, AF_SEQ_L, AF_SEQ_H, AF_PAYLOAD, AF_XOR, AF_DISCARD };

template <uint8_t MaxPayload>
class AfDutParser {
public:
    static_assert(MaxPayload >= 1 && MaxPayload <= 58, "MaxPayload must fit the 64 B frame limit");
    static const uint8_t kMaxPayload = MaxPayload;
    static const uint8_t kMaxFrameBytes = (uint8_t)(1 + 1 + 1 + 2 + MaxPayload + 1);   // spec 19.1

    AfDutParser(AfState* st, uint8_t fault_id, uint32_t gap_us)
        : st_(st), fault_(fault_id), gap_us_(gap_us ? gap_us : af_dut::MIN_DISCARD_GAP_US) { reset_(); }

    AfParserState state() const { return state_; }
    uint8_t  fault_id() const { return fault_; }
    uint8_t  bytes_in_frame() const { return rx_count_; }
    uint32_t frames_accepted() const { return accepted_; }
    uint32_t timeouts() const { return timeouts_; }
    uint32_t discards() const { return discards_; }

    // Inter-byte timeout / discard-gap handling without a new byte. Call from loop().
    AfResult tick(uint32_t now_us) {
        AfResult r = empty_();
        if (state_ == AF_WAIT_SYNC) return r;
        const uint32_t idle = af_dut::elapsed_us(now_us, last_us_);
        if (state_ == AF_DISCARD) { if (idle >= gap_us_) state_ = AF_WAIT_SYNC; return r; }
        if (idle > af_dut::INTERBYTE_TIMEOUT_US) timeout_(r);
        return r;
    }

    AfResult feed(uint8_t b, uint32_t now_us) {
        AfResult r = empty_();
        if (state_ == AF_DISCARD) {
            if (af_dut::elapsed_us(now_us, last_us_) >= gap_us_) state_ = AF_WAIT_SYNC;     // idle gap seen: this byte starts afresh
            else { last_us_ = now_us; return r; }                          // still inside the garbage burst
        } else if (state_ != AF_WAIT_SYNC && af_dut::elapsed_us(now_us, last_us_) > af_dut::INTERBYTE_TIMEOUT_US) {
            timeout_(r);                                                   // F3 may fire here; then b is re-examined
            if (r.effect != AF_FX_NONE) { last_us_ = now_us; return r; }
        }
        last_us_ = now_us;
        switch (state_) {
            case AF_WAIT_SYNC:
                if (b == af_dut::SYNC) { rx_count_ = 1; xor_ = 0; state_ = AF_CMD; }
                break;
            case AF_CMD:   cmd_ = b; xor_ ^= b; ++rx_count_; state_ = AF_LEN; break;
            case AF_LEN:   len_ = b; xor_ ^= b; ++rx_count_; state_ = AF_SEQ_L; break;
            case AF_SEQ_L: seq_ = b; xor_ ^= b; ++rx_count_; state_ = AF_SEQ_H; break;
            case AF_SEQ_H:
                seq_ = (uint16_t)(seq_ | ((uint16_t)b << 8)); xor_ ^= b; ++rx_count_;
                // VALIDATE_LENGTH happens before any payload byte is stored or waited for (NC-08).
                if (len_ > MaxPayload) { on_overlength_(r); }
                else { pay_idx_ = 0; state_ = (len_ == 0) ? AF_XOR : AF_PAYLOAD; }
                break;
            case AF_PAYLOAD:
                payload_[pay_idx_++] = b; xor_ ^= b; ++rx_count_;     // pay_idx_ < len_ <= MaxPayload
                if (pay_idx_ >= len_) state_ = AF_XOR;
                break;
            case AF_XOR:
                ++rx_count_;
                on_complete_(r, b);
                break;
            default: reset_(); break;
        }
        return r;
    }

private:
    AfState* st_;
    uint8_t  fault_;
    uint32_t gap_us_;
    AfParserState state_;
    uint8_t  cmd_, len_, xor_, pay_idx_, rx_count_;
    uint16_t seq_;
    uint32_t last_us_;
    uint8_t  payload_[MaxPayload];
    uint32_t accepted_, timeouts_, discards_;

    void reset_() {
        state_ = AF_WAIT_SYNC; cmd_ = len_ = xor_ = pay_idx_ = rx_count_ = 0; seq_ = 0; last_us_ = 0;
        accepted_ = timeouts_ = discards_ = 0;
        for (uint8_t i = 0; i < MaxPayload; ++i) payload_[i] = 0;
    }
    static AfResult empty_() {
        AfResult r; r.reply_len = 0; r.effect = AF_FX_NONE; r.fault_id = 0; r.frame_accepted = false;
        for (uint8_t i = 0; i < af_dut::MAX_REPLY_BYTES; ++i) r.reply[i] = 0;
        return r;
    }
    void record_fault_(AfResult& r, uint16_t seq, uint8_t effect) {      // records BEFORE acting (D-19)
        if (st_) { st_->fault_count = (uint8_t)(st_->fault_count + 1); st_->fault_seq = seq; }
        r.effect = effect; r.fault_id = fault_;
    }
    void reply_status_(AfResult& r, uint8_t status) {
        r.reply[0] = af_dut::REPLY_SYNC; r.reply[1] = (uint8_t)(seq_ & 0xFF); r.reply[2] = (uint8_t)(seq_ >> 8);
        r.reply[3] = status; r.reply_len = 4;
    }
    void back_to_sync_() { state_ = AF_WAIT_SYNC; rx_count_ = 0; }

    void timeout_(AfResult& r) {                                          // inter-byte timeout: silent resync
        ++timeouts_;
        const bool f3 = (fault_ == 3) && (rx_count_ >= af_dut::F3_MIN_BYTES);
        const uint16_t partial_seq = seq_;
        back_to_sync_();
        if (f3) record_fault_(r, partial_seq, AF_FX_HANG);
    }
    void on_overlength_(AfResult& r) {                                    // LEN > maxPayload: NAK-length immediately
        ++discards_;
        if (fault_ == 1) { record_fault_(r, seq_, AF_FX_HANG); state_ = AF_DISCARD; return; }   // F1: no NAK, hang
        reply_status_(r, af_dut::ST_NAK_LEN);
        state_ = AF_DISCARD;                                              // swallow remainder until an idle gap
    }
    void on_complete_(AfResult& r, uint8_t rx_xor) {
        back_to_sync_();
        if (rx_xor != xor_) {
            if (fault_ == 2) record_fault_(r, seq_, AF_FX_STALL_2000MS);  // F2: stall, then the NAK is sent
            reply_status_(r, af_dut::ST_NAK_CRC);
            return;
        }
        if (cmd_ == af_dut::CMD_DATA) {
            if (fault_ == 4 && len_ >= 16 && payload_[0] == 0x7E) { record_fault_(r, seq_, AF_FX_HANG); return; }
            if (fault_ == 5 && len_ == MaxPayload && payload_[0] == 0xFF) { record_fault_(r, seq_, AF_FX_RESET); return; }
            ++accepted_; r.frame_accepted = true;
            reply_status_(r, af_dut::ST_ACK);
        } else if (cmd_ == af_dut::CMD_DIAG) {
            build_diag_(r);
        } else {
            reply_status_(r, af_dut::ST_NAK_LEN);                         // unknown CMD with valid XOR -> NAK 0x02
        }
    }
    void build_diag_(AfResult& r) {
        const uint16_t boot = st_ ? st_->boot : 0;
        const uint8_t  fc = st_ ? st_->fault_count : 0;
        const uint16_t fs = st_ ? st_->fault_seq : 0;
        const uint8_t flags = (uint8_t)((fault_ != 0 ? 1 : 0));           // bit1 (WDT) set by glue if DUT_WDT=1
        uint8_t* o = r.reply;
        o[0] = af_dut::DIAG_SYNC; o[1] = (uint8_t)(seq_ & 0xFF); o[2] = (uint8_t)(seq_ >> 8); o[3] = 0;
        o[4] = (uint8_t)(boot & 0xFF); o[5] = (uint8_t)(boot >> 8); o[6] = flags; o[7] = fc;
        o[8] = (uint8_t)(fs & 0xFF); o[9] = (uint8_t)(fs >> 8);
        uint8_t x = 0; for (uint8_t i = 1; i <= 9; ++i) x ^= o[i];
        o[10] = x; r.reply_len = 11;
    }
};

// Heartbeat: toggled from the MAIN LOOP (no timer ISR), initial LOW. Returns true when the level changed.
struct AfHeartbeat {
    uint32_t last_ms; bool level; bool started;
    AfHeartbeat() : last_ms(0), level(false), started(false) {}
    bool update(uint32_t now_ms) {
        if (!started) { started = true; last_ms = now_ms; return false; }
        if ((uint32_t)(now_ms - last_ms) >= af_dut::HEARTBEAT_HALF_PERIOD_MS) { last_ms = now_ms; level = !level; return true; }
        return false;
    }
};
#endif
