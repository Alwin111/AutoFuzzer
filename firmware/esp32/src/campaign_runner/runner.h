// campaign_runner/runner.h -- non-blocking campaign state machine (spec 9.9, 19.5, 19.6, NC-09/10/11). Arduino-free.
// tick(now_us) never blocks and never calls delay(). All time is passed in (no hidden clock) except via evlog.
#ifndef AF_CAMPAIGN_RUNNER_RUNNER_H
#define AF_CAMPAIGN_RUNNER_RUNNER_H
#include <stdint.h>
#include "core/types.h"
#include "core/oracle.h"
#include "config/profiles.h"
#include "config/board_profile.h"
#include "core/campaign.h"
#include "logging/event_logger.h"
#include "transport/transport.h"
#include "faults/dut_reset.h"
#include "faults/diag_poller.h"
#include "failure/failure_record.h"
#include "failure/store.h"
#include "monitoring/heartbeat_ring.h"

namespace runner {
enum class Policy : uint8_t { STOP, CONTINUE };
enum class Mode   : uint8_t { FUZZ, VALID_ONLY, RANDOM_BYTES, WIRING, MANUAL };   // MANUAL: operator TX frames, no PRNG/campaign
enum class Verdict: uint8_t { COMPLETED, EVENTS_FOUND, ABORTED_NO_DUT, ABORTED_DUT_DEAD };
const char* verdict_name(Verdict v);
const char* policy_name(Policy p);
const char* mode_name(Mode m);

struct RunConfig {
    const Profile* profile; Iface iface; const char* board; const char* iface_name;   // iface_name: uart|spi|i2c|loopback
    uint32_t seed; uint32_t duration_s; Policy policy; Mode mode; bool adaptive, diagpoll; BadLenContract badlen;
    const char *fw, *git, *flags, *fault_build;
    // Additive; all zero = old behaviour (callers memset the struct).
    bool     interval_set; uint16_t interval_ms;           // INTERVAL override of Profile::interval_ms (0 = back-to-back)
    uint8_t  force_class;                                  // 0 = none, else (uint8_t)MutClass + 1 (FUZZ mode only)
    uint8_t  manual_len, manual_count; uint8_t manual_bytes[64]; uint8_t manual_expect;   // Mode::MANUAL; manual_expect: 0 UNKNOWN, else (uint8_t)Expect + 1
    uint32_t manual_id;
};
struct Deps { transport::Transport* tr; DutReset* reset; HbRing* hb; FailureStore* store; };

class Runner {
 public:
    enum class State : uint8_t { IDLE, SEND_WAIT, AWAIT_REPLY, AWAIT_DIAG, RECOVERY, PAUSED };
    static const uint32_t kNoDutSilentFrames = 10;     // consecutive silent required-reply frames with no reply/heartbeat ever seen
    Runner() : st_(State::IDLE) {}
    // Returns false (and sets *err to a stable code) if the run cannot start; nothing is logged in that case.
    bool start(const RunConfig& c, const Deps& d, uint64_t now_us, const char** err);
    void tick(uint64_t now_us);
    void request_stop() { if (st_ != State::IDLE) stop_req_ = true; }
    bool toggle_pause(uint64_t now_us);                // returns true if now paused/pausing
    bool active() const { return st_ != State::IDLE; }
    State state() const { return st_; }
    // snapshot for STATUS / RESULT
    uint32_t packets() const { return packets_; }
    uint32_t elapsed_ms(uint64_t now_us) const;
    Verdict  last_verdict() const { return verdict_; }
    const evlog::RunEndInfo& summary() const { return sum_; }
    bool     have_summary() const { return have_sum_; }
    bool     events_found() const { return events_found_; }
    const char* state_name() const;
 private:
    void send_next_(uint64_t now);
    void await_reply_(uint64_t now);
    void await_diag_(uint64_t now);
    void recovery_(uint64_t now);
    void finalize_(OutcomeDetail d, uint64_t now);
    void transport_fault_(transport::Status s, bool for_case, uint64_t now);
    void on_liveness_loss_(uint64_t now);
    void freeze_(FailEvent ev, uint64_t now);
    bool start_diag_(uint64_t now, uint8_t purpose);
    void begin_finish_(uint64_t now);
    void end_run_(Verdict v, uint64_t now);
    void count_(OutcomeDetail d, MutClass c, bool class_frame);
    bool manual_() const { return cfg_.mode == Mode::MANUAL; }

    State st_; RunConfig cfg_; Deps dp_; const Profile* p_; Verdict verdict_;
    bool stop_req_, pause_req_, finishing_, events_found_, have_cur_, have_sum_, hb_ov_flagged_, adaptive_;
    uint32_t packets_, idx_, seq_next_, consec_silent_, hb_edges_seen_, diag_seq_, rec_ms_;
    bool got_reply_ever_; uint32_t interval_ms_, unconfirmed_;
    uint64_t next_tx_us_, deadline_us_, txend_us_, rec_start_us_, rec_deadline_us_; uint32_t rx_base_;
    TestCase cur_; uint8_t rx_bytes_[AF_DIAG_REPLY_LEN]; uint8_t rx_len_;
    CorrelationState corr_; DiagTracker dt_; DiagSchedule sched_; DiagExchange dx_; uint8_t dx_purpose_;
    transport::ErrorTracker errs_; CaseRing ring_; CampaignClock clock_; FailureRecord scratch_;
    evlog::RunEndInfo sum_; uint32_t counts_[evlog::AF_NUM_OUTCOMES];
};
}  // namespace runner
#endif
