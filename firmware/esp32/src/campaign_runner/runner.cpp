#include "runner.h"
#include "core/campaign.h"
#include "core/mutation.h"
#include "core/frame.h"
#include "core/prng.h"
#include "core/platform.h"
#include "transport/spi_transport.h"
#include <string.h>

uint32_t clock_elapsed_ms(const CampaignClock& c, uint32_t now_ms);   // defined in core/campaign.cpp (not declared in the header)

namespace runner {
// DL-C04 fix: run_start `rate` is the clock the transport really uses. SPI reports SpiTransport::clock_hz() (build-flag clock,
// not Profile::rate); UART baud and I2C Hz are what the transports take from the profile (p.rate), so those are reported as is.
// The name check guards the static_cast against any other Transport that is merely labelled Iface::SPI.
static uint32_t actual_rate_(const Profile* p, const transport::Transport* t) {
    if (t != nullptr && strcmp(t->name(), "spi") == 0) {
        const uint32_t hz = static_cast<const transport::SpiTransport*>(t)->clock_hz();
        if (hz != 0) return hz;
    }
    return p->rate;
}
enum : uint8_t { DX_PERIODIC = 0, DX_RECOVERY = 1, DX_FINAL = 2 };

const char* verdict_name(Verdict v) {
    switch (v) { case Verdict::COMPLETED: return "COMPLETED"; case Verdict::EVENTS_FOUND: return "EVENTS_FOUND";
                 case Verdict::ABORTED_NO_DUT: return "ABORTED_NO_DUT"; default: return "ABORTED_DUT_DEAD"; }
}
const char* policy_name(Policy p) { return p == Policy::STOP ? "stop" : "continue"; }
const char* mode_name(Mode m) {
    switch (m) { case Mode::FUZZ: return "fuzz"; case Mode::VALID_ONLY: return "valid_only"; case Mode::RANDOM_BYTES: return "random_bytes"; case Mode::MANUAL: return "manual"; default: return "wiring"; }
}
const char* Runner::state_name() const {
    switch (st_) { case State::IDLE: return "IDLE"; case State::SEND_WAIT: return "RUN"; case State::AWAIT_REPLY: return "RUN_AWAIT_REPLY";
                   case State::AWAIT_DIAG: return "RUN_AWAIT_DIAG"; case State::RECOVERY: return "RECOVERY"; default: return "PAUSED"; }
}
static uint32_t ms32(uint64_t us) { return (uint32_t)(us / 1000u); }

uint32_t Runner::elapsed_ms(uint64_t now_us) const { return st_ == State::IDLE ? 0 : clock_elapsed_ms(clock_, ms32(now_us)); }

bool Runner::start(const RunConfig& c, const Deps& d, uint64_t now, const char** err) {
    const char* e = "";
    if (st_ != State::IDLE) e = "run_active";
    else if (!c.profile || !profile_valid(*c.profile)) e = "profile_invalid";
    else if (!d.tr || !d.reset || !d.store) e = "internal_deps";
    else if (c.seed == 0 && c.mode != Mode::MANUAL) e = "seed_zero_rejected";
    else if (c.mode == Mode::MANUAL && (c.manual_len == 0 || c.manual_len > AF_FRAME_BUF || c.manual_count == 0 || c.manual_count > 100)) e = "manual_args";
    else if (c.force_class != 0 && (c.mode != Mode::FUZZ || c.force_class > AF_NUM_CLASSES)) e = "class_force_needs_fuzz";
    if (*e) { if (err) *err = e; return false; }
    cfg_ = c; dp_ = d; p_ = c.profile;
    const transport::Status ts = d.tr->begin(*p_);
    if (ts != transport::Status::OK) { if (err) *err = transport::status_name(ts); return false; }
    if (d.hb) { HbEdge x; while (d.hb->pop(x)) {} d.hb->take_new_overflow(); }       // discard pre-run edges
    prng_set_version(PrngVersion::V2_REJECT);
    if (c.mode != Mode::MANUAL && !campaign_start(c.seed, c.duration_s * 1000u)) { if (err) *err = "campaign_start_rejected"; d.tr->end(); return false; }
    adaptive_ = c.adaptive && c.mode != Mode::MANUAL; campaign_set_adaptive(adaptive_);
    interval_ms_ = c.interval_set ? c.interval_ms : p_->interval_ms; unconfirmed_ = 0;
    heartbeat_run_start(); oracle_corr_init(corr_); oracle_diag_init(dt_); sched_.init(c.diagpoll && c.mode != Mode::WIRING);
    sched_.frames_since = DiagSchedule::K;                     // baseline DIAG before the first frame (ground-truth reference for boot/fault deltas)
    ring_.clear(); errs_.init(); clock_start(clock_, ms32(now)); dx_.reset();
    memset(&sum_, 0, sizeof(sum_)); memset(counts_, 0, sizeof(counts_)); memset(&cur_, 0, sizeof(cur_));
    packets_ = idx_ = seq_next_ = consec_silent_ = hb_edges_seen_ = diag_seq_ = rec_ms_ = 0; rx_len_ = 0; rx_base_ = 0;
    stop_req_ = pause_req_ = finishing_ = events_found_ = have_cur_ = hb_ov_flagged_ = got_reply_ever_ = false; have_sum_ = false;
    verdict_ = Verdict::COMPLETED;
    evlog::RunStartInfo i; memset(&i, 0, sizeof(i));
    i.fw = c.fw; i.git = c.git; i.flags = c.flags; i.profile = p_->id; i.board = c.board; i.iface = c.iface_name;
    i.rate = actual_rate_(p_, d.tr); i.interval_ms = (uint16_t)interval_ms_; i.reply_timeout_ms = p_->reply_timeout_ms; i.t_hb_ms = p_->t_hb_ms;
    i.seed = c.seed; i.prng = prng_version_name(); i.policy = policy_name(c.policy); i.mode = mode_name(c.mode);
    i.adaptive = adaptive_ ? 1 : 0; i.duration_s = c.duration_s; i.fault_build = c.fault_build;
    if (c.force_class) i.force_class = evlog::class_name((MutClass)(c.force_class - 1));
    if (c.mode == Mode::MANUAL) { i.manual_id = c.manual_id ? c.manual_id : 1; i.manual_expect = c.manual_expect ? evlog::expect_name((Expect)(c.manual_expect - 1)) : "UNKNOWN";
                                  i.manual_len = c.manual_len; i.manual_count = c.manual_count; i.seed = 0; }
    evlog::run_start(i);
    next_tx_us_ = now; st_ = State::SEND_WAIT;
    return true;
}

bool Runner::toggle_pause(uint64_t now) {
    if (st_ == State::PAUSED) { clock_resume(clock_, ms32(now)); st_ = State::SEND_WAIT; next_tx_us_ = now; pause_req_ = false; return false; }
    if (st_ == State::IDLE) return false;
    pause_req_ = !pause_req_; return pause_req_;
}

void Runner::count_(OutcomeDetail d, MutClass c, bool class_frame) {
    if ((uint8_t)d >= evlog::AF_NUM_OUTCOMES) return;
    ++counts_[(uint8_t)d];
    if (!manual_() && (uint8_t)c < AF_NUM_CLASSES) { ++sum_.per_class[(uint8_t)c][(uint8_t)d]; if (class_frame) ++sum_.per_class_n[(uint8_t)c]; }
}

void Runner::finalize_(OutcomeDetail d, uint64_t now) {
    if (manual_() && !cfg_.manual_expect && d != OutcomeDetail::TRANSPORT_ERROR) {   // expect=UNKNOWN: unconfirmed by design, no oracle verdict
        ++unconfirmed_; st_ = State::SEND_WAIT; return;
    }
    count_(d, cur_.cls, true);
    const AmbiguityReason why = d == OutcomeDetail::AMBIGUOUS ? oracle_ambiguity_reason(cur_) : AmbiguityReason::NONE;
    evlog::outcome(cur_.seq, d, why);
    if (adaptive_ && !manual_()) campaign_reward(cur_.cls, oracle_detail_to_outcome(d));
    if (d == OutcomeDetail::UNEXPECTED_REPLY || d == OutcomeDetail::WRONG_STATUS || d == OutcomeDetail::WRONG_SEQUENCE) events_found_ = true;
    if (d == OutcomeDetail::SILENT_GAP) ++consec_silent_; else if (d != OutcomeDetail::TRANSPORT_ERROR) consec_silent_ = 0;
    if (d == OutcomeDetail::SILENT_GAP && cfg_.mode != Mode::WIRING && !got_reply_ever_ && hb_edges_seen_ == 0 && consec_silent_ >= kNoDutSilentFrames) {
        end_run_(Verdict::ABORTED_NO_DUT, now); return;
    }
    st_ = State::SEND_WAIT;
}

void Runner::transport_fault_(transport::Status s, bool for_case, uint64_t now) {
    errs_.error();
    evlog::transport_error(for_case ? (int32_t)cur_.seq : -1, transport::status_name(s), errs_.consecutive);
    if (for_case) { count_(OutcomeDetail::TRANSPORT_ERROR, cur_.cls, true); evlog::outcome(cur_.seq, OutcomeDetail::TRANSPORT_ERROR); }
    if (errs_.abort_now()) { end_run_(Verdict::ABORTED_NO_DUT, now); return; }
    st_ = State::SEND_WAIT;
}

void Runner::freeze_(FailEvent ev, uint64_t now) {
    memset(&scratch_, 0, sizeof(scratch_));
    scratch_.event = ev; scratch_.t_us = now; scratch_.seed = cfg_.seed; scratch_.prng_state = prng_state();
    strncpy(scratch_.profile, p_->id, sizeof(scratch_.profile) - 1);
    scratch_.hb_age_ms = ms32(heartbeat_age_us(now));
    scratch_.diag_valid = dt_.have_baseline; scratch_.diag.valid = dt_.have_baseline;
    scratch_.diag.boot = dt_.boot; scratch_.diag.fault_count = dt_.fault_count; scratch_.diag.fault_seq = dt_.fault_seq;
    scratch_.rx_len = rx_len_; memcpy(scratch_.rx_bytes, rx_bytes_, sizeof(rx_bytes_));
    ring_.snapshot(scratch_);
    dp_.store->save(scratch_);
}

void Runner::on_liveness_loss_(uint64_t now) {
    uint16_t seqs[AF_REC_CASES]; const uint8_t n = ring_.last_seqs(seqs);
    evlog::liveness_loss(ms32(heartbeat_age_us(now)), seqs, n);
    if (st_ == State::AWAIT_REPLY) oracle_corr_timeout(corr_);
    count_(OutcomeDetail::HEARTBEAT_LOSS, cur_.cls, false);
    evlog::outcome(cur_.seq, OutcomeDetail::HEARTBEAT_LOSS);
    events_found_ = true;
    freeze_(FailEvent::LIVENESS_LOSS, now);
    dx_.reset();
    if (cfg_.policy == Policy::STOP) { begin_finish_(now); return; }
    rec_start_us_ = now;
    if (dp_.reset->request_pulse(now) == DutReset::Result::OK) heartbeat_grace_start(now);
    rec_deadline_us_ = now + (uint64_t)AF_T_REC_MS * 1000u + (uint64_t)DutReset::kDefaultPulseMs * 1000u;
    st_ = State::RECOVERY;
}

void Runner::recovery_(uint64_t now) {
    if (heartbeat_alive(now, p_->t_hb_ms)) {
        rec_ms_ = ms32(now - rec_start_us_);
        sched_.on_recovery();
        if (sched_.enabled && start_diag_(now, DX_RECOVERY)) return;
        evlog::recovery(rec_ms_, dt_.have_baseline ? dt_.boot : 0);
        st_ = State::SEND_WAIT; next_tx_us_ = now + (uint64_t)interval_ms_ * 1000u;
    } else if (now >= rec_deadline_us_) {
        end_run_(Verdict::ABORTED_DUT_DEAD, now);
    }
}

bool Runner::start_diag_(uint64_t now, uint8_t purpose) {
    if (!dx_.start(*dp_.tr, (uint16_t)diag_seq_++, now, (uint32_t)p_->reply_timeout_ms * 1000u)) {
        transport_fault_(dx_.error(), false, now);
        return st_ == State::IDLE ? true : (purpose == DX_FINAL ? (end_run_(Verdict::COMPLETED, now), true) : false);
    }
    sched_.done(); dx_purpose_ = purpose; st_ = State::AWAIT_DIAG; return true;
}

void Runner::await_diag_(uint64_t now) {
    const DiagExchange::State s = dx_.tick(now);
    if (s == DiagExchange::State::PENDING) return;
    if (s == DiagExchange::State::SEND_ERROR) { transport_fault_(dx_.error(), false, now); if (st_ == State::IDLE) return; }
    else {
        errs_.ok();
        Diag d; d.valid = false;
        if (s == DiagExchange::State::GOT) d = dx_.diag();
        const bool was_unavail = dt_.diag_unavailable;
        const Outcome o = oracle_diag_update(dt_, d);
        if (d.valid) evlog::diag(d);
        if (!was_unavail && dt_.diag_unavailable) evlog::transport_error(-1, "diag_unavailable", dt_.invalid_streak);
        if (o == Outcome::RESET_DETECTED) {
            count_(OutcomeDetail::RESET_DETECTED, cur_.cls, false);
            evlog::outcome(cur_.seq, OutcomeDetail::RESET_DETECTED);
            events_found_ = true; freeze_(FailEvent::RESET_DETECTED, now);
        }
    }
    dx_.reset();
    if (dx_purpose_ == DX_RECOVERY) { evlog::recovery(rec_ms_, dt_.have_baseline ? dt_.boot : 0); }
    if (dx_purpose_ == DX_FINAL) { end_run_(Verdict::COMPLETED, now); return; }
    st_ = State::SEND_WAIT; if (next_tx_us_ < now) next_tx_us_ = now;
}

void Runner::begin_finish_(uint64_t now) {
    finishing_ = true;
    sched_.request_end();
    if (sched_.enabled && start_diag_(now, DX_FINAL)) return;
    if (st_ != State::IDLE) end_run_(Verdict::COMPLETED, now);
}

void Runner::end_run_(Verdict v, uint64_t now) {
    (void)now;
    if (v == Verdict::COMPLETED && events_found_) v = Verdict::EVENTS_FOUND;
    verdict_ = v;
    sum_.packets = packets_; memcpy(sum_.counts, counts_, sizeof(counts_));
    sum_.unconfirmed = unconfirmed_; sum_.verdict = verdict_name(v); sum_.hb_overflow = heartbeat_overflow_count();
    evlog::run_end(sum_);
    dp_.tr->end(); have_sum_ = true; st_ = State::IDLE;
}

void Runner::send_next_(uint64_t now) {
    if (pause_req_) { clock_pause(clock_, ms32(now)); st_ = State::PAUSED; return; }
    if (stop_req_) { begin_finish_(now); return; }
    if (now < next_tx_us_) return;
    const uint32_t el = clock_elapsed_ms(clock_, ms32(now));
    const Phase ph = manual_() ? Phase::BASELINE : campaign_phase(el);
    if (ph == Phase::DONE || (manual_() && idx_ >= cfg_.manual_count)) { begin_finish_(now); return; }
    if (sched_.due()) { start_diag_(now, DX_PERIODIC); return; }
    TestCase tc; memset(&tc, 0, sizeof(tc));
    const uint16_t seq = (uint16_t)seq_next_;
    bool ok;
    if (manual_()) {
        tc.idx = idx_; tc.phase = Phase::BASELINE; tc.cls = MutClass::VALID; tc.seq = seq; tc.wire_seq = seq;
        if (cfg_.manual_len >= 5 && cfg_.manual_bytes[0] == AF_SYNC) tc.wire_seq = (uint16_t)(cfg_.manual_bytes[3] | (cfg_.manual_bytes[4] << 8));   // reply correlation uses the SEQ in the frame
        tc.expect = cfg_.manual_expect ? (Expect)(cfg_.manual_expect - 1) : Expect::NONE;
        tc.len_tx = tc.len_full = cfg_.manual_len; memcpy(tc.bytes, cfg_.manual_bytes, cfg_.manual_len);
        tc.prng_before = tc.prng_after = prng_state(); ok = true;
    } else if (cfg_.mode == Mode::FUZZ && cfg_.force_class) {
        // Forced class: the class-selection draw still happens (and is discarded) so the PRNG consumption pattern matches an unforced run.
        const uint32_t before = prng_state(); tc.idx = idx_; tc.phase = ph; tc.t_tx_us = 0;
        (void)campaign_select(ph);
        ok = mutation_build(tc, (MutClass)(cfg_.force_class - 1), seq, *p_);
        tc.prng_before = before;
    }
    else if (cfg_.mode == Mode::FUZZ) ok = campaign_next_case(tc, idx_, el, seq, *p_);
    else {
        const uint32_t before = prng_state(); tc.idx = idx_; tc.phase = ph;
        ok = mutation_build(tc, cfg_.mode == Mode::RANDOM_BYTES ? MutClass::RANDOM : MutClass::VALID, seq, *p_);
        tc.prng_before = before;
    }
    ++seq_next_; ++idx_;                                  // stream position advances even if the frame is not sent (determinism)
    cur_ = tc; have_cur_ = true; tc.t_tx_us = now; cur_.t_tx_us = now;
    next_tx_us_ = now + (uint64_t)interval_ms_ * 1000u;
    if (!ok) { transport_fault_(transport::Status::BAD_ARG, true, now); return; }
    rx_base_ = dp_.tr->rx_bytes_total();
    const transport::Status s = dp_.tr->send(tc.bytes, tc.len_tx, now);
    if (s != transport::Status::OK) { transport_fault_(s, true, now); return; }
    errs_.ok(); ++packets_; sched_.on_frame(); ring_.push(cur_);
    if (manual_()) evlog::tx_manual(cur_, cfg_.manual_expect ? evlog::expect_name(cur_.expect) : "UNKNOWN"); else evlog::tx(cur_);
    if (manual_()) oracle_corr_init(corr_);              // repeated identical manual frames reuse one SEQ: each repeat is a fresh exchange (no cross-repeat DUPLICATE/LATE history)
    oracle_corr_sent(corr_, cur_.wire_seq);
    txend_us_ = dp_.tr->tx_end_us() > now ? dp_.tr->tx_end_us() : now;
    deadline_us_ = txend_us_ + (uint64_t)p_->reply_timeout_ms * 1000u;
    st_ = State::AWAIT_REPLY;
}

void Runner::await_reply_(uint64_t now) {
    Reply r; Diag d; memset(&r, 0, sizeof(r)); d.valid = false;
    const transport::PollKind k = dp_.tr->poll(now, r, d);
    if (cfg_.mode == Mode::WIRING) {
        if (dp_.tr->rx_bytes_total() - rx_base_ >= cur_.len_tx) { finalize_(OutcomeDetail::CONFORMS, now); return; }
        if (now >= deadline_us_) { transport_fault_(transport::Status::TX_FAIL, true, now); }   // echo missing: wiring problem, not a DUT result
        return;
    }
    if (k == transport::PollKind::REPLY) {
        if (r.t_rx_us == 0) r.t_rx_us = now;
        r.match = oracle_correlate(corr_, r);
        evlog::rx(r.seq, r.status, r.t_rx_us > txend_us_ ? r.t_rx_us - txend_us_ : 0, r.match);
        rx_len_ = (uint8_t)frame_build_reply(rx_bytes_, r.seq, r.status);
        got_reply_ever_ = true; errs_.ok();
        if (r.match == MatchKind::MATCHED) { finalize_(oracle_classify_detail(cur_, r, false, true, cfg_.badlen), now); return; }
    } else if (k == transport::PollKind::MALFORMED) {
        r.valid = false; r.match = MatchKind::MALFORMED;
        evlog::rx(0, 0, now > txend_us_ ? now - txend_us_ : 0, MatchKind::MALFORMED);
        got_reply_ever_ = true;
        finalize_(oracle_classify_detail(cur_, r, false, true, cfg_.badlen), now); return;
    } else if (k == transport::PollKind::ERROR) {
        oracle_corr_timeout(corr_); transport_fault_(dp_.tr->last_error(), true, now); return;
    }
    if (now >= deadline_us_) {
        oracle_corr_timeout(corr_);
        Reply none; memset(&none, 0, sizeof(none)); none.match = MatchKind::NONE;
        finalize_(oracle_classify_detail(cur_, none, true, true, cfg_.badlen), now);
    }
}

void Runner::tick(uint64_t now) {
    if (st_ == State::IDLE) return;
    dp_.reset->tick(now);
    if (dp_.hb) {
        hb_edges_seen_ += (uint32_t)hb_drain(*dp_.hb);
        if (heartbeat_overflowed() && !hb_ov_flagged_) { hb_ov_flagged_ = true; evlog::mark_invalid(evlog::INV_HB_OVERFLOW); }   // instrumentation invalid, NOT a DUT failure
    }
    if (st_ == State::PAUSED) return;
    if (st_ != State::RECOVERY && cfg_.mode != Mode::WIRING && !finishing_ && heartbeat_loss(now, p_->t_hb_ms)) { on_liveness_loss_(now); return; }
    switch (st_) {
        case State::SEND_WAIT: send_next_(now); break;
        case State::AWAIT_REPLY: await_reply_(now); break;
        case State::AWAIT_DIAG: await_diag_(now); break;
        case State::RECOVERY: recovery_(now); break;
        default: break;
    }
}
}  // namespace runner
