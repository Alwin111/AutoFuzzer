#include "uart_transport.h"
#include "config/profiles.h"

namespace transport {
Status UartTransport::begin(const Profile& p) {
    if (p.rate == 0) return err_ = Status::BAD_ARG;
    baud_ = p.rate; io_.open(baud_); begun_ = true; reply_asm_init(asm_); rx_total_ = 0; tx_end_us_ = 0;
    while (io_.rx_available() > 0) io_.rx_read();                 // drop boot noise
    return err_ = Status::OK;
}
Status UartTransport::send(const uint8_t* b, size_t n, uint64_t now_us) {
    if (!begun_) return err_ = Status::NOT_BEGUN;
    if (b == nullptr || n == 0 || n > AF_FRAME_BUF) return err_ = Status::BAD_ARG;
    if (io_.tx_free() < n) return err_ = Status::BUSY;
    if (io_.tx_write(b, n) != n) return err_ = Status::TX_FAIL;
    tx_end_us_ = now_us + uart_frame_time_us((uint32_t)n, baud_);   // timeout starts after the final stop bit (19.4)
    return err_ = Status::OK;
}
Status UartTransport::send_diag(uint16_t seq, uint64_t now_us) {
    uint8_t f[8]; const size_t n = frame_build_diag_request(f, seq);
    return send(f, n, now_us);
}
PollKind UartTransport::poll(uint64_t now_us, Reply& r, Diag& d) {
    for (int guard = 0; guard < 128 && io_.rx_available() > 0; ++guard) {   // bounded work per call
        const int c = io_.rx_read(); if (c < 0) break;
        ++rx_total_;
        r.valid = false; d.valid = false;
        switch (reply_asm_feed(asm_, (uint8_t)c, now_us, r, d)) {
            case ReplyAssembler::REPLY: r.t_rx_us = now_us; return PollKind::REPLY;
            case ReplyAssembler::DIAG: return PollKind::DIAG;
            case ReplyAssembler::MALFORMED_DIAG: return PollKind::MALFORMED;
            default: break;
        }
    }
    reply_asm_idle(asm_, now_us);
    return PollKind::NONE;
}
}  // namespace transport
