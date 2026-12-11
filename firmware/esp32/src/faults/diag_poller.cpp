#include "diag_poller.h"

bool DiagExchange::start(transport::Transport& t, uint16_t seq, uint64_t now_us, uint32_t timeout_us) {
    tr_ = &t; seq_ = seq; diag_.valid = false;
    err_ = t.send_diag(seq, now_us);
    if (err_ != transport::Status::OK) { st_ = State::SEND_ERROR; return false; }
    deadline_us_ = (t.tx_end_us() > now_us ? t.tx_end_us() : now_us) + timeout_us;
    st_ = State::PENDING; return true;
}
DiagExchange::State DiagExchange::tick(uint64_t now_us) {
    if (st_ != State::PENDING) return st_;
    Reply r; Diag d; r.valid = false; d.valid = false;
    const transport::PollKind k = tr_->poll(now_us, r, d);
    if (k == transport::PollKind::DIAG && d.valid) { diag_ = d; st_ = State::GOT; return st_; }
    if (k == transport::PollKind::ERROR) { err_ = tr_->last_error(); st_ = State::SEND_ERROR; return st_; }
    if (now_us >= deadline_us_) st_ = State::TIMEOUT;     // MALFORMED / stray replies are ignored until the deadline
    return st_;
}
