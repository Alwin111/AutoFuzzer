// failure/probe.h -- one non-blocking replay/minimise probe and the replay engine (spec 9.6.5, 19.8). Arduino-free.
// Probe: [cold: reset pulse -> wait heartbeat (<= T_rec)] -> baseline DIAG -> transmit stored bytes VERBATIM -> observe
// 2*T_hb -> final DIAG. failed = liveness loss OR boot changed OR fault_count increased (signature bits).
#ifndef AF_FAILURE_PROBE_H
#define AF_FAILURE_PROBE_H
#include "failure_record.h"
#include "ddmin.h"
#include "transport/transport.h"
#include "faults/dut_reset.h"
#include "faults/diag_poller.h"
#include "monitoring/heartbeat_ring.h"

struct ProbeEnv { transport::Transport* tr; DutReset* reset; HbRing* hb; uint32_t t_hb_ms, reply_timeout_ms; bool diag_enabled; };

class ProbeMachine {
 public:
    enum class State : uint8_t { IDLE, RESET_PULSE, WAIT_ALIVE, BASE_DIAG, OBSERVE, FINAL_DIAG, DONE };
    enum class Status : uint8_t { RUNNING, OK, REFUSED_RESET, DUT_NOT_RECOVERED, TRANSPORT_ERROR };
    ProbeMachine() : st_(State::IDLE), status_(Status::OK), sig_(0), len_(0), cold_(false), hb_invalid_(false), have_base_(false), diag_seq_(0) {}
    // bytes are copied; they are transmitted exactly as given.
    bool start(const ProbeEnv& env, const uint8_t* bytes, uint8_t n, bool cold, uint64_t now_us);
    Status tick(uint64_t now_us);                 // RUNNING until finished
    bool   running() const { return st_ != State::DONE && st_ != State::IDLE; }
    Status status() const { return status_; }
    uint8_t signature() const { return sig_; }    // valid when status()==OK
    bool   failed() const { return sig_ != 0; }
    bool   hb_invalid() const { return hb_invalid_; }
    uint8_t sent_len() const { return len_; }
    const uint8_t* sent_bytes() const { return buf_; }   // exactly what was transmitted
 private:
    void begin_observe_(uint64_t now_us);
    ProbeEnv env_; State st_; Status status_; uint8_t sig_; uint8_t buf_[64]; uint8_t len_; bool cold_, hb_invalid_, have_base_;
    uint64_t deadline_us_; Diag base_; DiagExchange dx_; uint16_t diag_seq_;
};

class ReplayEngine {
 public:
    enum class State : uint8_t { IDLE, RUNNING, DONE, REJECTED };
    ReplayEngine() : st_(State::IDLE), R_(0), done_(0), k_(0), cold_(false), sig_(0), why_("") {}
    // Rejects (REJECTED) when the record has no stored TX bytes ("missing bytes = reject replay") or R == 0.
    bool start(const ProbeEnv& env, const FailureRecord& rec, bool cold, uint32_t R, uint64_t now_us);
    State tick(uint64_t now_us);
    State state() const { return st_; }
    uint32_t k() const { return k_; }
    uint32_t R() const { return R_; }
    bool cold() const { return cold_; }
    const char* classify() const;                 // DETERMINISTIC / INTERMITTENT / NOT_REPRODUCED
    uint8_t signature() const { return sig_; }    // signature of the first failing iteration
    const char* reason() const { return why_; }   // why REJECTED / aborted
    const uint8_t* bytes() const { return b_; }  uint8_t len() const { return len_; }
    ProbeMachine& probe() { return pm_; }
 private:
    ProbeEnv env_; State st_; uint32_t R_, done_, k_; bool cold_; uint8_t sig_; const char* why_; uint8_t b_[64]; uint8_t len_; ProbeMachine pm_;
};

// Minimiser driver: runs ddmin with cold probes (reset before every candidate), 64-probe budget. A candidate counts only if
// its signature equals `target_signature` (same failure, not merely any failure).
class MinimiseEngine {
 public:
    enum class State : uint8_t { IDLE, RUNNING, DONE, REJECTED };
    MinimiseEngine() : st_(State::IDLE), sig_(0), why_(""), started_(false) {}
    // Precondition (19.8): caller has a DETERMINISTIC cold replay for rec; signature must be non-zero.
    bool start(const ProbeEnv& env, const FailureRecord& rec, uint8_t target_signature, uint64_t now_us);
    State tick(uint64_t now_us);
    State state() const { return st_; }
    const char* reason() const { return why_; }
    const Ddmin& ddmin() const { return dd_; }
    uint8_t orig_len() const { return olen_; }
 private:
    ProbeEnv env_; State st_; uint8_t sig_; const char* why_; bool started_; Ddmin dd_; ProbeMachine pm_; uint8_t olen_; uint8_t cand_[64], clen_;
};
#endif
