// faults/diag_poller.h -- DIAG scheduling and a non-blocking DIAG exchange (spec 9.3 diag_poller, 9.6.2, 19.5, 19.6).
#ifndef AF_FAULTS_DIAG_POLLER_H
#define AF_FAULTS_DIAG_POLLER_H
#include <stdint.h>
#include "core/types.h"
#include "core/oracle.h"
#include "transport/transport.h"

// When is a DIAG poll due: every K=50 frames, after every recovery, at run end. Disabled (DIAGPOLL 0) => never due
// (EV-05 heartbeat-only mode); the final poll is then also skipped.
struct DiagSchedule {
    static const uint16_t K = 50;
    bool enabled; uint16_t frames_since; bool after_recovery, at_end;
    void init(bool en) { enabled = en; frames_since = 0; after_recovery = at_end = false; }
    void on_frame() { if (frames_since < 0xFFFF) ++frames_since; }
    void on_recovery() { after_recovery = true; }
    void request_end() { at_end = true; }
    bool due() const { return enabled && (frames_since >= K || after_recovery || at_end); }
    void done() { frames_since = 0; after_recovery = false; at_end = false; }
};

// One DIAG request/reply. start() sends; tick() polls until a DIAG with the matching SEQ arrives or timeout.
class DiagExchange {
 public:
    enum class State : uint8_t { IDLE, PENDING, GOT, TIMEOUT, SEND_ERROR };
    DiagExchange() : st_(State::IDLE), tr_(nullptr), deadline_us_(0), seq_(0), err_(transport::Status::OK) { diag_.valid = false; }
    bool start(transport::Transport& t, uint16_t seq, uint64_t now_us, uint32_t timeout_us);
    State tick(uint64_t now_us);
    State state() const { return st_; }
    const Diag& diag() const { return diag_; }
    transport::Status error() const { return err_; }
    void reset() { st_ = State::IDLE; }
 private:
    State st_; transport::Transport* tr_; uint64_t deadline_us_; uint16_t seq_; transport::Status err_; Diag diag_;
};
#endif
