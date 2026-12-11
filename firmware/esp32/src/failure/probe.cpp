#include "probe.h"
#include "core/oracle.h"
#include "core/replay.h"
#include <string.h>

bool ProbeMachine::start(const ProbeEnv& env, const uint8_t* bytes, uint8_t n, bool cold, uint64_t now_us) {
    if (!bytes || n == 0 || n > AF_FRAME_BUF || !env.tr) return false;
    env_ = env; memcpy(buf_, bytes, n); len_ = n; cold_ = cold; sig_ = 0; hb_invalid_ = false; have_base_ = false; status_ = Status::RUNNING;
    if (cold) {
        const DutReset::Result r = env.reset->request_pulse(now_us);
        if (r != DutReset::Result::OK) { status_ = Status::REFUSED_RESET; st_ = State::DONE; return true; }
        heartbeat_grace_start(now_us);                          // liveness ignored for 2 s, edge_seen cleared (9.6.2)
        deadline_us_ = now_us + (uint64_t)AF_T_REC_MS * 1000u + (uint64_t)DutReset::kDefaultPulseMs * 1000u;
        st_ = State::RESET_PULSE;
    } else {
        if (env.diag_enabled) { if (dx_.start(*env.tr, diag_seq_++, now_us, (uint32_t)env.reply_timeout_ms * 1000u)) st_ = State::BASE_DIAG; else { status_ = Status::TRANSPORT_ERROR; st_ = State::DONE; } }
        else begin_observe_(now_us);
    }
    return true;
}
void ProbeMachine::begin_observe_(uint64_t now_us) {
    const transport::Status s = env_.tr->send(buf_, len_, now_us);       // stored bytes, verbatim (no rebuild, no new seq)
    if (s != transport::Status::OK) { status_ = Status::TRANSPORT_ERROR; st_ = State::DONE; return; }
    const uint64_t base = env_.tr->tx_end_us() > now_us ? env_.tr->tx_end_us() : now_us;
    deadline_us_ = base + 2u * (uint64_t)env_.t_hb_ms * 1000u;           // observe 2 x T_hb
    st_ = State::OBSERVE;
}
ProbeMachine::Status ProbeMachine::tick(uint64_t now_us) {
    if (st_ == State::IDLE || st_ == State::DONE) return status_;
    if (env_.hb) hb_drain(*env_.hb);
    env_.reset->tick(now_us);
    switch (st_) {
        case State::RESET_PULSE:
            if (!env_.reset->active()) st_ = State::WAIT_ALIVE;
            else break;
            /* fallthrough */
        case State::WAIT_ALIVE:
            if (heartbeat_alive(now_us, env_.t_hb_ms) && !heartbeat_in_grace(now_us)) {   // liveness is ignored during the 2 s grace (9.6.2): observe only after it
                if (env_.diag_enabled) { if (dx_.start(*env_.tr, diag_seq_++, now_us, (uint32_t)env_.reply_timeout_ms * 1000u)) st_ = State::BASE_DIAG; else { status_ = Status::TRANSPORT_ERROR; st_ = State::DONE; } }
                else begin_observe_(now_us);
            } else if (!heartbeat_alive(now_us, env_.t_hb_ms) && now_us >= deadline_us_) { status_ = Status::DUT_NOT_RECOVERED; st_ = State::DONE; }
            break;
        case State::BASE_DIAG: {
            const DiagExchange::State s = dx_.tick(now_us);
            if (s == DiagExchange::State::PENDING) break;
            if (s == DiagExchange::State::GOT) { base_ = dx_.diag(); have_base_ = true; }
            dx_.reset(); begin_observe_(now_us); break; }
        case State::OBSERVE: {
            Reply r; Diag d; r.valid = false; d.valid = false;
            for (int g = 0; g < 8; ++g) if (env_.tr->poll(now_us, r, d) == transport::PollKind::NONE) break;   // discard replies
            if (now_us < deadline_us_) break;
            if (heartbeat_overflowed()) hb_invalid_ = true;
            else if (heartbeat_loss(now_us, env_.t_hb_ms)) sig_ |= SIG_LIVENESS;
            if (have_base_ && env_.diag_enabled && dx_.start(*env_.tr, diag_seq_++, now_us, (uint32_t)env_.reply_timeout_ms * 1000u)) st_ = State::FINAL_DIAG;
            else { status_ = Status::OK; st_ = State::DONE; }
            break; }
        case State::FINAL_DIAG: {
            const DiagExchange::State s = dx_.tick(now_us);
            if (s == DiagExchange::State::PENDING) break;
            if (s == DiagExchange::State::GOT) {
                const Diag& d = dx_.diag();
                if (d.boot != base_.boot) sig_ |= SIG_BOOT_CHANGED;
                if (d.fault_count != base_.fault_count) sig_ |= SIG_FAULT_COUNT;   // counter is u8: any change = triggered since baseline
            }
            dx_.reset(); status_ = Status::OK; st_ = State::DONE; break; }
        default: break;
    }
    return status_;
}

// ---- replay ----------------------------------------------------------------------------------------------------
bool ReplayEngine::start(const ProbeEnv& env, const FailureRecord& rec, bool cold, uint32_t R, uint64_t now_us) {
    env_ = env; cold_ = cold; R_ = R; done_ = k_ = 0; sig_ = 0;
    const TestCase* tc = failure_trigger_case(rec);
    if (!tc) { st_ = State::REJECTED; why_ = "record has no stored bytes"; return false; }
    if (R == 0 || R > 100) { st_ = State::REJECTED; why_ = "bad R"; return false; }
    memcpy(b_, tc->bytes, tc->len_tx); len_ = tc->len_tx;
    if (!pm_.start(env_, b_, len_, cold_, now_us)) { st_ = State::REJECTED; why_ = "cannot start probe"; return false; }
    st_ = State::RUNNING; return true;
}
ReplayEngine::State ReplayEngine::tick(uint64_t now_us) {
    if (st_ != State::RUNNING) return st_;
    const ProbeMachine::Status s = pm_.tick(now_us);
    if (s == ProbeMachine::Status::RUNNING) return st_;
    if (s != ProbeMachine::Status::OK) {
        st_ = State::REJECTED;
        why_ = s == ProbeMachine::Status::REFUSED_RESET ? "reset path not validated (cold replay refused)"
             : s == ProbeMachine::Status::DUT_NOT_RECOVERED ? "DUT did not recover within T_rec" : "transport error";
        return st_;
    }
    if (pm_.failed()) { ++k_; if (!sig_) sig_ = pm_.signature(); }
    if (++done_ >= R_) { st_ = State::DONE; return st_; }
    if (!pm_.start(env_, b_, len_, cold_, now_us)) { st_ = State::REJECTED; why_ = "cannot start probe"; }
    return st_;
}
const char* ReplayEngine::classify() const { return afreplay::class_name(afreplay::classify(k_, R_)); }

// ---- minimise --------------------------------------------------------------------------------------------------
bool MinimiseEngine::start(const ProbeEnv& env, const FailureRecord& rec, uint8_t target_signature, uint64_t now_us) {
    env_ = env; sig_ = target_signature;
    const TestCase* tc = failure_trigger_case(rec);
    if (!tc) { st_ = State::REJECTED; why_ = "record has no stored bytes"; return false; }
    if (!target_signature) { st_ = State::REJECTED; why_ = "no deterministic cold replay signature (run REPLAY first)"; return false; }
    if (!dd_.init(tc->bytes, tc->len_tx, tc->cls)) { st_ = State::REJECTED; why_ = "cannot minimise this record"; return false; }
    olen_ = tc->len_tx; st_ = State::RUNNING; started_ = false; (void)now_us; return true;
}
MinimiseEngine::State MinimiseEngine::tick(uint64_t now_us) {
    if (st_ != State::RUNNING) return st_;
    if (!started_) {                                    // fetch next candidate and start its cold probe
        if (!dd_.next(cand_, clen_)) { st_ = State::DONE; return st_; }
        if (!pm_.start(env_, cand_, clen_, true, now_us)) { st_ = State::REJECTED; why_ = "cannot start probe"; return st_; }
        started_ = true;
    }
    const ProbeMachine::Status s = pm_.tick(now_us);
    if (s == ProbeMachine::Status::RUNNING) return st_;
    if (s != ProbeMachine::Status::OK) { st_ = State::REJECTED; why_ = "probe aborted (reset refused / DUT not recovered / transport)"; return st_; }
    dd_.report(pm_.signature() == sig_);
    started_ = false;
    return st_;
}
