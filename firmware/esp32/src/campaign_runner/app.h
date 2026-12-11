// campaign_runner/app.h -- application controller: CLI execution, run configuration, replay/minimise sequencing (spec 9.8, 9.9).
// Arduino-free (all hardware via Hooks), host-testable with mock transports.
#ifndef AF_CAMPAIGN_RUNNER_APP_H
#define AF_CAMPAIGN_RUNNER_APP_H
#include "runner.h"
#include "ui/cli_parser.h"
#include "failure/probe.h"

namespace app {
struct Hooks {
    transport::Transport *uart, *i2c, *spi;
    DutReset* reset; HbRing* hb; FailureStore* store;
    bool test_build;                                         // SIMFAIL / FAKEHB exist only here
    void (*on_run)(void* ctx, bool active, int verdict);     // indicators; verdict = runner::Verdict or -1
    void (*fakehb)(void* ctx, bool on, bool stalled);        // test build: synthetic heartbeat source control
    void* ctx;
    const char *fw, *git, *flags;
};

// Image identifier: FNV-1a 32 over "fw|git|flags" as 8 lowercase hex digits (build-time strings only; no flash is read, no timestamp).
// It identifies the version+flags string, NOT the binary: two different binaries with equal strings share an id.
void image_id(const char* fw, const char* git, const char* flags, char out[9]);

class App {
 public:
    void init(const Hooks& h);
    // Feed one received serial byte. Complete lines are executed immediately (never blocks).
    void on_byte(char c, uint64_t now_us);
    // Execute one already-assembled line (used by tests).
    void exec_line(const char* line, size_t len, uint64_t now_us);
    void tick(uint64_t now_us);
    runner::Runner& run() { return run_; }
    bool busy() const { return run_.active() || mode_ != Sub::IDLE; }
 private:
    enum class Sub : uint8_t { IDLE, REPLAY_SETTLE, REPLAY, MIN_SETTLE, MINIMISE, DIAG_ONE, PREFLIGHT_DIAG, HBWIN };
    transport::Transport* tr_for_(Iface i);
    bool resolve_profile_(const Profile*& p, Iface& i, const char*& board, const char*& err);
    void cmd_start_(uint64_t now); void cmd_status_(uint64_t now); void cmd_export_(); void cmd_replay_(const cli::Parsed&, uint64_t now);
    void cmd_tx_(const cli::Parsed&, uint64_t now); void cmd_preflight_(const cli::Parsed&, uint64_t now); void cmd_hbraw_(const cli::Parsed&, uint64_t now);
    void launch_(const char* cmd, uint64_t now, const cli::Parsed* tx);
    void cmd_minimise_(const cli::Parsed&, uint64_t now); void cmd_diag_(uint64_t now); void cmd_dutrst_(uint64_t now);
    void ok_(const char* cmd, const char* members = "") { evlog::cli_resp(cmd, members); }
    void err_(const char* msg, const char* cmd) { evlog::cli_error(msg, cmd); }
    void recompute_profile_();
    bool prepare_probe_(uint64_t now, const Profile*& p, const char* cmd);
    void finish_sub_(uint64_t now);

    Hooks h_; cli::LineAssembler la_; runner::Runner run_;
    int board_sel_, proto_sel_; char profile_[24]; uint32_t duration_s_, seed_; runner::Policy policy_; runner::Mode mode_cfg_;
    bool adaptive_, diagpoll_, simfail_, fakehb_, was_active_;
    Sub mode_; uint64_t settle_until_; uint32_t rec_id_, R_; bool cold_;
    bool interval_set_; uint16_t interval_ms_; uint8_t force_class_, manual_expect_; uint32_t manual_id_;   // INTERVAL / CLASS / EXPECT / TX id
    uint32_t pf_rx0_; uint8_t pf_if_; uint64_t hw_end_us_, hw_start_us_, hw_first_, hw_last_, hw_min_, hw_max_; uint32_t hw_n_, hw_edge0_, hw_ov0_, hw_window_ms_;
    const Profile* sub_prof_; transport::Transport* sub_tr_;
    ReplayEngine replay_; MinimiseEngine min_; DiagExchange one_dx_;
    uint8_t det_sig_[AF_STORE_CAP]; uint32_t det_id_[AF_STORE_CAP];   // signature of last DETERMINISTIC cold replay per record id
};
}  // namespace app
#endif
