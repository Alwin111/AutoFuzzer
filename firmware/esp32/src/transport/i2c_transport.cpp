#include "i2c_transport.h"
#include "core/frame.h"

namespace transport {
Status I2cTransport::begin(const Profile& p) {
    if (p.rate == 0) return err_ = Status::BAD_ARG;
    if (!bus_.open(p.rate)) return err_ = Status::BUS_ERROR;
    begun_ = true; pending_ = false; return err_ = Status::OK;
}
Status I2cTransport::write_(const uint8_t* b, size_t n, uint64_t now_us, bool diag) {
    if (!begun_) return err_ = Status::NOT_BEGUN;
    if (b == nullptr || n == 0 || n > AF_FRAME_BUF) return err_ = Status::BAD_ARG;
    pending_ = false;
    const Status s = i2c_status_from_wire(bus_.write(kAddr, b, n));
    err_ = s; tx_end_us_ = now_us;
    if (s == Status::OK) { pending_ = true; pending_diag_ = diag; next_read_us_ = now_us; }
    return s;
}
Status I2cTransport::send(const uint8_t* b, size_t n, uint64_t now_us) { return write_(b, n, now_us, false); }
Status I2cTransport::send_diag(uint16_t seq, uint64_t now_us) {
    uint8_t f[8]; const size_t n = frame_build_diag_request(f, seq); return write_(f, n, now_us, true);
}
PollKind I2cTransport::poll(uint64_t now_us, Reply& r, Diag& d) {
    if (!pending_ || now_us < next_read_us_) return PollKind::NONE;
    next_read_us_ = now_us + kReadGapUs;
    uint8_t buf[AF_DIAG_REPLY_LEN]; const size_t want = pending_diag_ ? AF_DIAG_REPLY_LEN : AF_REPLY_LEN;
    const size_t got = bus_.read(kAddr, buf, want);
    if (got != want) { pending_ = false; err_ = Status::BUS_ERROR; return PollKind::ERROR; }   // requestFrom short => bus error
    bool allff = true; for (size_t i = 0; i < want; ++i) if (buf[i] != 0xFF) allff = false;
    if (allff) return PollKind::NONE;                  // 0xFF bytes are not an application reply (19.4); keep polling until the deadline
    if (pending_diag_) {
        d.valid = false; pending_ = false;
        return frame_parse_diag(buf, want, d) ? PollKind::DIAG : PollKind::MALFORMED;
    }
    r.valid = false;
    const ReadKind k = i2c_interpret_reply(buf, want, r);
    pending_ = false;
    if (k == ReadKind::REPLY) { r.t_rx_us = now_us; return PollKind::REPLY; }
    return PollKind::MALFORMED;
}
}  // namespace transport
