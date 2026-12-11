#pragma GCC diagnostic ignored "-Wmisleading-indentation"   // dense one-line statements, intentional
#include "app.h"
#include "core/platform.h"
#include "core/prng.h"
#include "config/board_profile.h"
#include <string.h>
#include <stdio.h>
#include "transport/spi_transport.h"
#include "core/frame.h"

namespace app {
using cli::Cmd;
static const char kBoards[4][8] = {"uno", "nucleo", "nano", "esp32"};
static const char kProtos[3][5] = {"uart", "spi", "i2c"};
static const runner::Mode kModes[4] = {runner::Mode::FUZZ, runner::Mode::VALID_ONLY, runner::Mode::RANDOM_BYTES, runner::Mode::WIRING};

void image_id(const char* fw, const char* git, const char* flags, char out[9]) {
    uint32_t h = 2166136261u;
    const char* parts[3] = {fw ? fw : "", git ? git : "", flags ? flags : ""};
    for (int k = 0; k < 3; ++k) { for (const char* s = parts[k]; *s; ++s) { h ^= (uint8_t)*s; h *= 16777619u; } h ^= (uint8_t)'|'; h *= 16777619u; }
    static const char* H = "0123456789abcdef"; for (int i = 0; i < 8; ++i) out[i] = H[(h >> (28 - 4 * i)) & 15u]; out[8] = 0;
}

void App::init(const Hooks& h) {
    h_ = h; la_.init(); board_sel_ = proto_sel_ = -1; profile_[0] = 0; duration_s_ = 60; seed_ = 0;
    policy_ = runner::Policy::CONTINUE; mode_cfg_ = runner::Mode::FUZZ; adaptive_ = false; diagpoll_ = true;
    simfail_ = fakehb_ = was_active_ = false; interval_set_ = false; interval_ms_ = 0; force_class_ = manual_expect_ = 0; manual_id_ = 0; mode_ = Sub::IDLE; sub_tr_ = nullptr; sub_prof_ = nullptr;
    for (uint8_t i = 0; i < AF_STORE_CAP; ++i) { det_sig_[i] = 0; det_id_[i] = 0xFFFFFFFFu; }
}
transport::Transport* App::tr_for_(Iface i) { return i == Iface::UART ? h_.uart : (i == Iface::I2C ? h_.i2c : h_.spi); }

void App::on_byte(char c, uint64_t now) {
    const cli::LineAssembler::Result r = la_.feed(c);
    if (r == cli::LineAssembler::TOO_LONG) { err_("line too long (max 128)", ""); }
    else if (r == cli::LineAssembler::LINE) { exec_line(la_.buf, la_.n, now); la_.init(); }
}

void App::recompute_profile_() {
    if (board_sel_ >= 0 && proto_sel_ >= 0) {
        char id[24]; snprintf(id, sizeof(id), "%s_%s", kBoards[board_sel_], kProtos[proto_sel_]);
        if (profile_get(id)) { strncpy(profile_, id, sizeof(profile_) - 1); profile_[sizeof(profile_) - 1] = 0; }
        else profile_[0] = 0;
    }
}
bool App::resolve_profile_(const Profile*& p, Iface& i, const char*& board, const char*& err) {
    if (mode_cfg_ == runner::Mode::WIRING && !profile_[0]) strcpy(profile_, "esp32_uart");   // controller-only self-test
    p = profile_get(profile_);
    if (!p) { err = profile_[0] ? "unknown profile" : "no profile set (BOARD+PROTO or PROFILE)"; return false; }
    i = profile_iface(p);
    const BoardId bid = board_from_profile_id(p->id);
    const BoardProfile* bp = nullptr;
    for (uint8_t k = 0; k < 4; ++k) { const BoardProfile* x = board_profile_get(kBoards[k]); if (x && x->id == bid) bp = x; }
    if (!bp) { err = "profile has no board"; return false; }
    board = bp->name; return true;
}

void App::cmd_start_(uint64_t now) { launch_("START", now, nullptr); }

// START (tx == nullptr) and TX (tx != nullptr, Mode::MANUAL) share profile resolution and run setup.
void App::launch_(const char* cmd, uint64_t now, const cli::Parsed* tx) {
    if (busy()) { err_("busy", cmd); return; }
    if (!tx && seed_ == 0) { err_("SEED required (non-zero)", cmd); return; }
    if (tx && mode_cfg_ == runner::Mode::WIRING) { err_("TX not valid in MODE wiring", cmd); return; }
    if (!tx && force_class_ && mode_cfg_ != runner::Mode::FUZZ) { err_("CLASS only applies to MODE fuzz", cmd); return; }
    const Profile* p; Iface i; const char* board; const char* e = "";
    if (!resolve_profile_(p, i, board, e)) { err_(e, cmd); return; }
    runner::RunConfig c; memset(&c, 0, sizeof(c));
    c.profile = p; c.iface = i; c.board = board; c.iface_name = kProtos[i == Iface::UART ? 0 : (i == Iface::SPI ? 1 : 2)];
    if (!tx && mode_cfg_ == runner::Mode::WIRING) { c.iface_name = "loopback"; c.board = "esp32"; }
    c.seed = tx ? 0 : seed_; c.duration_s = duration_s_; c.policy = policy_; c.mode = tx ? runner::Mode::MANUAL : mode_cfg_; c.adaptive = adaptive_; c.diagpoll = diagpoll_;
    c.badlen = BadLenContract::NAK; c.fw = h_.fw; c.git = h_.git; c.flags = h_.flags; c.fault_build = "unknown";
    c.interval_set = interval_set_; c.interval_ms = interval_ms_;
    if (!tx) c.force_class = force_class_;
    else { c.manual_len = tx->nbytes; c.manual_count = (uint8_t)tx->num[0]; memcpy(c.manual_bytes, tx->bytes, tx->nbytes); c.manual_expect = manual_expect_; c.manual_id = ++manual_id_; }
    runner::Deps d = {tr_for_(i), h_.reset, h_.hb, h_.store};
    heartbeat_run_start();
    if (!run_.start(c, d, now, &e)) { if (tx) --manual_id_; err_(e, cmd); return; }     // success: the run_start event IS the response
    was_active_ = true;
    if (h_.on_run) h_.on_run(h_.ctx, true, -1);
}
void App::cmd_tx_(const cli::Parsed& c, uint64_t now) { launch_("TX", now, &c); }

void App::cmd_status_(uint64_t now) {
    char m[200];
    snprintf(m, sizeof(m), "\"ok\":true,\"state\":\"%s\",\"packets\":%lu,\"elapsed_ms\":%lu,\"profile\":\"%s\",\"seed\":%lu,\"invalid\":%u,\"log_overflow\":%lu",
             run_.active() ? run_.state_name() : (mode_ == Sub::IDLE ? "IDLE" : "BUSY"), (unsigned long)run_.packets(),
             (unsigned long)run_.elapsed_ms(now), profile_, (unsigned long)seed_, (unsigned)evlog::invalid_mask(), (unsigned long)evlog::overflow_count());
    ok_("STATUS", m);
}

void App::cmd_export_() {
    if (!h_.store) { err_("no store", "EXPORT"); return; }
    char m[400]; static const char* const en[] = {"LIVENESS_LOSS", "RESET_DETECTED", "MANUAL"};
    uint32_t n = 0;
    for (uint32_t id = h_.store->oldest_id(); id < h_.store->next_id(); ++id) {
        const FailureRecord* r = h_.store->get(id); if (!r) continue;
        const TestCase* t = failure_trigger_case(*r);
        char hex[2 * AF_FRAME_BUF + 1]; hex[0] = 0;
        if (t) for (uint8_t j = 0; j < t->len_tx && j < AF_FRAME_BUF; ++j) snprintf(hex + 2 * j, 3, "%02X", t->bytes[j]);
        char sd[16]; if (r->seed == 0) snprintf(sd, sizeof(sd), "\"manual\""); else snprintf(sd, sizeof(sd), "%lu", (unsigned long)r->seed);   // seed 0 = manual TX run
        snprintf(m, sizeof(m), "\"ok\":true,\"rec\":%lu,\"event\":\"%s\",\"cases\":%u,\"profile\":\"%s\",\"seed\":%s,\"signature\":%u,\"bytes\":\"%s\"",
                 (unsigned long)r->id, en[(uint8_t)r->event % 3], r->n_cases, r->profile, sd, r->signature, hex);
        ok_("EXPORT", m); ++n;
    }
    snprintf(m, sizeof(m), "\"ok\":true,\"records\":%lu,\"persistent\":false", (unsigned long)n);
    ok_("EXPORT", m);
}

void App::cmd_dutrst_(uint64_t now) {
    if (run_.active() || mode_ != Sub::IDLE) { err_("busy", "DUTRST"); return; }
    const DutReset::Result r = h_.reset->request_pulse(now);
    if (r != DutReset::Result::OK) { char m[120]; snprintf(m, sizeof(m), "refused: %s", DutReset::result_name(r)); err_(m, "DUTRST"); return; }
    ok_("DUTRST", "\"ok\":true,\"pulse_ms\":20");
}

bool App::prepare_probe_(uint64_t now, const Profile*& p, const char* cmd) {
    if (busy()) { err_("busy", cmd); return false; }
    Iface i; const char* b; const char* e = "";
    if (!resolve_profile_(p, i, b, e)) { err_(e, cmd); return false; }
    transport::Transport* t = tr_for_(i);
    const transport::Status s = t->begin(*p);
    if (s != transport::Status::OK) { err_(transport::status_name(s), cmd); return false; }
    sub_tr_ = t; sub_prof_ = p;
    heartbeat_run_start(); if (h_.hb) { HbEdge x; while (h_.hb->pop(x)) {} h_.hb->take_new_overflow(); }
    settle_until_ = now + 500000u;                       // let >= 4 heartbeat edges arrive so liveness has a reference
    return true;
}

void App::cmd_replay_(const cli::Parsed& c, uint64_t now) {
    const FailureRecord* r = h_.store ? h_.store->get(c.num[0]) : nullptr;
    if (!r) { err_("no such record", "REPLAY"); return; }
    if (c.sel == 0 && !h_.reset->validated()) { err_("cold replay refused: reset path not validated", "REPLAY"); return; }
    const Profile* p; if (!prepare_probe_(now, p, "REPLAY")) return;
    rec_id_ = c.num[0]; R_ = c.num[1]; cold_ = c.sel == 0; mode_ = Sub::REPLAY_SETTLE;
    ok_("REPLAY", "\"ok\":true,\"started\":true");
}
void App::cmd_minimise_(const cli::Parsed& c, uint64_t now) {
    const FailureRecord* r = h_.store ? h_.store->get(c.num[0]) : nullptr;
    if (!r) { err_("no such record", "MINIMISE"); return; }
    uint8_t sig = 0; for (uint8_t i = 0; i < AF_STORE_CAP; ++i) if (det_id_[i] == c.num[0]) sig = det_sig_[i];
    if (!sig) { err_("needs a DETERMINISTIC cold REPLAY of this record first", "MINIMISE"); return; }
    if (!h_.reset->validated()) { err_("minimise refused: reset path not validated", "MINIMISE"); return; }
    const Profile* p; if (!prepare_probe_(now, p, "MINIMISE")) return;
    rec_id_ = c.num[0]; mode_ = Sub::MIN_SETTLE;
    ok_("MINIMISE", "\"ok\":true,\"started\":true");
}
void App::cmd_diag_(uint64_t now) {
    const Profile* p; if (!prepare_probe_(now, p, "DIAG")) return;
    mode_ = Sub::DIAG_ONE; settle_until_ = now;
    one_dx_.start(*sub_tr_, 0, now, (uint32_t)p->reply_timeout_ms * 1000u);
    if (one_dx_.state() != DiagExchange::State::PENDING) { sub_tr_->end(); mode_ = Sub::IDLE; err_(transport::status_name(one_dx_.error()), "DIAG"); }
}

void App::cmd_preflight_(const cli::Parsed& c, uint64_t now) {
    if (busy()) { err_("busy", "PREFLIGHT"); return; }
    static const Iface want[3] = {Iface::UART, Iface::I2C, Iface::SPI};
    static const char* const nm[3] = {"uart", "i2c", "spi"};
    const Profile* p; Iface i; const char* b; const char* e = "";
    if (!resolve_profile_(p, i, b, e)) { err_(e, "PREFLIGHT"); return; }
    if (i != want[c.sel]) { err_("selected profile uses a different interface (set BOARD/PROTO or PROFILE first)", "PREFLIGHT"); return; }
    transport::Transport* t = tr_for_(i);
    if (!t) { err_("no transport", "PREFLIGHT"); return; }
    char m[300];
    const transport::Status s = t->begin(*p);
    if (s != transport::Status::OK) {
        if (i == Iface::SPI) {
            const transport::SpiTransport* st = static_cast<const transport::SpiTransport*>(t);
            snprintf(m, sizeof(m), "\"ok\":false,\"if\":\"spi\",\"begin\":\"%s\",\"spi_status\":\"%s\",\"preflight_passed\":false,\"clock_hz\":%lu", transport::status_name(s), transport::spi_status_name(st->spi_status()), (unsigned long)st->clock_hz());
        } else snprintf(m, sizeof(m), "\"ok\":false,\"if\":\"%s\",\"begin\":\"%s\"", nm[c.sel], transport::status_name(s));
        t->end(); ok_("PREFLIGHT", m); return;
    }
    if (i == Iface::SPI) {   // SpiTransport::begin() already ran the 3-try preflight (idle read, DIAG W+R, stale check)
        const transport::SpiTransport* st = static_cast<const transport::SpiTransport*>(t);
        snprintf(m, sizeof(m), "\"ok\":true,\"if\":\"spi\",\"begin\":\"ok\",\"spi_status\":\"%s\",\"preflight_passed\":%s,\"clock_hz\":%lu,\"boot\":%u",
                 transport::spi_status_name(st->spi_status()), st->preflight_passed() ? "true" : "false", (unsigned long)st->clock_hz(), (unsigned)st->last_diag_boot());
        t->end(); ok_("PREFLIGHT", m); return;
    }
    // UART / I2C: begin() succeeded (it proves only that the port/bus opened). The only evidence this firmware can gather without a test frame is
    // one DIAG request (read-only, not a fuzz frame). UART has NO passive probe: silence does not prove the DUT absent.
    pf_if_ = c.sel; pf_rx0_ = t->rx_bytes_total(); sub_tr_ = t; sub_prof_ = p;
    one_dx_.start(*t, 0, now, (uint32_t)p->reply_timeout_ms * 1000u);
    if (one_dx_.state() != DiagExchange::State::PENDING) {
        snprintf(m, sizeof(m), "\"ok\":false,\"if\":\"%s\",\"begin\":\"ok\",\"send_diag\":\"%s\"", nm[c.sel], transport::status_name(one_dx_.error()));
        t->end(); sub_tr_ = nullptr; ok_("PREFLIGHT", m); return;
    }
    mode_ = Sub::PREFLIGHT_DIAG;
}

void App::cmd_hbraw_(const cli::Parsed& c, uint64_t now) {
    if (!h_.hb) { err_("no heartbeat ring", "HBRAW"); return; }
    if (c.num[0] == 0) {
        char m[200];
        snprintf(m, sizeof(m), "\"ok\":true,\"edges\":%lu,\"overflow\":%lu,\"depth\":%lu,\"level\":%u,\"last_edge_us\":%lu",
                 (unsigned long)h_.hb->edge_count(), (unsigned long)h_.hb->overflow_count(), (unsigned long)h_.hb->depth(), h_.hb->last_level(), (unsigned long)heartbeat_last_edge_us());
        ok_("HBRAW", m); return;
    }
    if (busy()) { err_("busy", "HBRAW"); return; }
    HbEdge x; while (h_.hb->pop(x)) {}
    hw_edge0_ = h_.hb->edge_count(); hw_ov0_ = h_.hb->overflow_count(); hw_n_ = 0; hw_first_ = hw_last_ = hw_min_ = hw_max_ = 0;
    hw_window_ms_ = c.num[0]; hw_start_us_ = now; hw_end_us_ = now + (uint64_t)c.num[0] * 1000u; mode_ = Sub::HBWIN;
}

void App::exec_line(const char* line, size_t len, uint64_t now) {
    cli::Parsed c; const cli::Err e = cli::parse_line(line, len, h_.test_build, c);
    if (e == cli::Err::EMPTY) return;
    if (e != cli::Err::OK) { err_(cli::err_msg(e), c.name); return; }
    char m[320];
    switch (c.cmd) {
        case Cmd::START: cmd_start_(now); break;
        case Cmd::STOP: if (!run_.active()) { err_("no run active", "STOP"); } else { run_.request_stop(); ok_("STOP", "\"ok\":true"); } break;
        case Cmd::PAUSE: if (!run_.active()) err_("no run active", "PAUSE"); else { const bool p = run_.toggle_pause(now); ok_("PAUSE", p ? "\"ok\":true,\"paused\":true" : "\"ok\":true,\"paused\":false"); } break;
        case Cmd::STATUS: cmd_status_(now); break;
        case Cmd::EXPORT: cmd_export_(); break;
        case Cmd::REPLAY: cmd_replay_(c, now); break;
        case Cmd::MINIMISE: cmd_minimise_(c, now); break;
        case Cmd::RESET:
            if (run_.active()) run_.request_stop();
            board_sel_ = proto_sel_ = -1; profile_[0] = 0; duration_s_ = 60; seed_ = 0; policy_ = runner::Policy::CONTINUE;
            mode_cfg_ = runner::Mode::FUZZ; adaptive_ = false; diagpoll_ = true;
            interval_set_ = false; interval_ms_ = 0; force_class_ = manual_expect_ = 0;
            ok_("RESET", "\"ok\":true,\"note\":\"configuration cleared; use DUTRST for the DUT\""); break;
        case Cmd::RESULT:
            if (!run_.have_summary()) { err_("no completed run", "RESULT"); break; }
            snprintf(m, sizeof(m), "\"ok\":true,\"verdict\":\"%s\",\"packets\":%lu,\"events_found\":%s,\"hb_overflow\":%lu",
                     run_.summary().verdict, (unsigned long)run_.summary().packets, run_.events_found() ? "true" : "false", (unsigned long)run_.summary().hb_overflow);
            ok_("RESULT", m); break;
        case Cmd::HBRAW: cmd_hbraw_(c, now); break;
        case Cmd::TX: cmd_tx_(c, now); break;
        case Cmd::PREFLIGHT: cmd_preflight_(c, now); break;
        case Cmd::EXPECT: manual_expect_ = c.sel == 4 ? 0 : (uint8_t)(c.sel + 1); ok_("EXPECT", "\"ok\":true"); break;
        case Cmd::INTERVAL: interval_set_ = true; interval_ms_ = (uint16_t)c.num[0]; ok_("INTERVAL", "\"ok\":true"); break;
        case Cmd::CLASS: force_class_ = c.sel == 10 ? 0 : (uint8_t)(c.sel + 1); ok_("CLASS", "\"ok\":true"); break;
        case Cmd::HELP: ok_("HELP", "\"ok\":true,\"commands\":\"START STOP PAUSE STATUS EXPORT REPLAY MINIMISE RESET RESULT HBRAW HELP VERSION BOARD PROTO PROFILE DURATION SEED POLICY MODE ADAPTIVE DIAGPOLL DIAG DUTRST\""); break;
        case Cmd::VERSION:
            { char img[9]; image_id(h_.fw, h_.git, h_.flags, img);
              snprintf(m, sizeof(m), "\"ok\":true,\"fw\":\"%s\",\"git\":\"%s\",\"flags\":\"%s\",\"prng\":\"%s\",\"image\":\"%s\",\"image_src\":\"fnv1a32(fw|git|flags)\"", h_.fw, h_.git, h_.flags, prng_version_name(), img); }
            ok_("VERSION", m); break;
        case Cmd::BOARD: if (run_.active()) { err_("busy", "BOARD"); break; } board_sel_ = c.sel; recompute_profile_(); ok_("BOARD", "\"ok\":true"); break;
        case Cmd::PROTO: if (run_.active()) { err_("busy", "PROTO"); break; } proto_sel_ = c.sel; recompute_profile_();
            if (board_sel_ >= 0 && !profile_[0]) { err_("no profile for this board/protocol", "PROTO"); break; }
            ok_("PROTO", "\"ok\":true"); break;
        case Cmd::PROFILE:
            if (run_.active()) { err_("busy", "PROFILE"); break; }
            if (!profile_get(c.text)) { err_("unknown profile", "PROFILE"); break; }
            strncpy(profile_, c.text, sizeof(profile_) - 1); profile_[sizeof(profile_) - 1] = 0; ok_("PROFILE", "\"ok\":true"); break;
        case Cmd::DURATION: duration_s_ = c.num[0]; ok_("DURATION", "\"ok\":true"); break;
        case Cmd::SEED: seed_ = c.num[0]; ok_("SEED", "\"ok\":true"); break;
        case Cmd::POLICY: policy_ = c.sel == 0 ? runner::Policy::STOP : runner::Policy::CONTINUE; ok_("POLICY", "\"ok\":true"); break;
        case Cmd::MODE: mode_cfg_ = kModes[c.sel]; ok_("MODE", "\"ok\":true"); break;
        case Cmd::ADAPTIVE: adaptive_ = c.num[0] != 0; ok_("ADAPTIVE", "\"ok\":true"); break;
        case Cmd::DIAGPOLL: diagpoll_ = c.num[0] != 0; ok_("DIAGPOLL", "\"ok\":true"); break;
        case Cmd::DIAG: cmd_diag_(now); break;
        case Cmd::DUTRST: cmd_dutrst_(now); break;
        case Cmd::SIMFAIL: simfail_ = c.num[0] != 0; if (h_.fakehb) h_.fakehb(h_.ctx, fakehb_, simfail_); ok_("SIMFAIL", "\"ok\":true"); break;
        case Cmd::FAKEHB: fakehb_ = c.num[0] != 0; if (h_.fakehb) h_.fakehb(h_.ctx, fakehb_, simfail_); ok_("FAKEHB", "\"ok\":true"); break;
        default: err_("unhandled", c.name); break;
    }
}

void App::finish_sub_(uint64_t now) {
    (void)now;
    if (sub_tr_) sub_tr_->end();
    sub_tr_ = nullptr; mode_ = Sub::IDLE;
}

void App::tick(uint64_t now) {
    run_.tick(now);
    if (was_active_ && !run_.active()) {
        was_active_ = false;
        if (h_.on_run) h_.on_run(h_.ctx, false, (int)run_.last_verdict());
    }
    const ProbeEnv env = {sub_tr_, h_.reset, h_.hb, sub_prof_ ? sub_prof_->t_hb_ms : 350u, sub_prof_ ? sub_prof_->reply_timeout_ms : 20u, diagpoll_};
    switch (mode_) {
        case Sub::REPLAY_SETTLE: case Sub::MIN_SETTLE:
            if (h_.hb) hb_drain(*h_.hb);
            if (now < settle_until_) break;
            if (mode_ == Sub::REPLAY_SETTLE) {
                const FailureRecord* r = h_.store->get(rec_id_);
                if (!r || !replay_.start(env, *r, cold_, R_, now)) { err_(replay_.reason(), "REPLAY"); finish_sub_(now); }
                else mode_ = Sub::REPLAY;
            } else {
                const FailureRecord* r = h_.store->get(rec_id_); uint8_t sig = 0;
                for (uint8_t i = 0; i < AF_STORE_CAP; ++i) if (det_id_[i] == rec_id_) sig = det_sig_[i];
                if (!r || !min_.start(env, *r, sig, now)) { err_(min_.reason(), "MINIMISE"); finish_sub_(now); }
                else mode_ = Sub::MINIMISE;
            }
            break;
        case Sub::REPLAY: {
            const ReplayEngine::State s = replay_.tick(now);
            if (s == ReplayEngine::State::RUNNING) break;
            if (s == ReplayEngine::State::DONE) {
                evlog::replay(replay_.cold() ? "cold" : "warm", replay_.R(), replay_.k(), replay_.classify(), rec_id_);
                if (replay_.cold() && replay_.k() == replay_.R()) {
                    h_.store->set_signature(rec_id_, replay_.signature());
                    const uint8_t slot = (uint8_t)(rec_id_ % AF_STORE_CAP); det_id_[slot] = rec_id_; det_sig_[slot] = replay_.signature();
                }
            } else err_(replay_.reason(), "REPLAY");
            finish_sub_(now); break; }
        case Sub::MINIMISE: {
            const MinimiseEngine::State s = min_.tick(now);
            if (s == MinimiseEngine::State::RUNNING) break;
            if (s == MinimiseEngine::State::DONE) {
                uint8_t f[64]; const size_t n = min_.ddmin().result_frame(f);
                evlog::minimise(rec_id_, min_.orig_len(), (uint32_t)n, min_.ddmin().probes(), f, n);
            } else err_(min_.reason(), "MINIMISE");
            finish_sub_(now); break; }
        case Sub::DIAG_ONE: {
            const DiagExchange::State s = one_dx_.tick(now);
            if (s == DiagExchange::State::PENDING) break;
            if (s == DiagExchange::State::GOT) evlog::diag(one_dx_.diag()); else err_(s == DiagExchange::State::TIMEOUT ? "diag timeout" : transport::status_name(one_dx_.error()), "DIAG");
            finish_sub_(now); break; }
        case Sub::PREFLIGHT_DIAG: {
            const DiagExchange::State s = one_dx_.tick(now);
            if (s == DiagExchange::State::PENDING) break;
            static const char* const nm[2] = {"uart", "i2c"};
            char m[320]; const uint32_t rxd = sub_tr_->rx_bytes_total() - pf_rx0_; uint8_t f[8]; const uint32_t dlen = (uint32_t)frame_build_diag_request(f, 0);
            if (s == DiagExchange::State::SEND_ERROR)
                snprintf(m, sizeof(m), "\"ok\":false,\"if\":\"%s\",\"begin\":\"ok\",\"send_diag\":\"%s\"", nm[pf_if_], transport::status_name(one_dx_.error()));
            else if (pf_if_ == 0)
                snprintf(m, sizeof(m), "\"ok\":true,\"if\":\"uart\",\"begin\":\"ok\",\"diag_reply\":%s,\"rx_bytes\":%lu,\"loop_free\":%s,\"note\":\"UART has no passive probe; no reply does not prove DUT absent, use heartbeat/DIAG evidence\"",
                         s == DiagExchange::State::GOT ? "true" : "false", (unsigned long)rxd, (s != DiagExchange::State::GOT && rxd >= dlen) ? "false" : "true");
            else
                snprintf(m, sizeof(m), "\"ok\":true,\"if\":\"i2c\",\"begin\":\"ok\",\"addr_ack\":true,\"diag_reply\":%s,\"note\":\"address probe = DIAG write endTransmission()==0 (addr_ack); no reply does not prove DUT application alive\"",
                         s == DiagExchange::State::GOT ? "true" : "false");
            ok_("PREFLIGHT", m); finish_sub_(now); break; }
        case Sub::HBWIN: {
            HbEdge x;
            for (int g = 0; g < 128 && h_.hb->pop(x); ++g) {
                if (hw_n_ == 0) hw_first_ = x.t_us; else { const uint64_t d = x.t_us - hw_last_; if (hw_n_ == 1 || d < hw_min_) hw_min_ = d; if (hw_n_ == 1 || d > hw_max_) hw_max_ = d; }
                hw_last_ = x.t_us; ++hw_n_;
            }
            if (now < hw_end_us_) break;
            char m[320];
            snprintf(m, sizeof(m), "\"ok\":true,\"window_ms\":%lu,\"edges\":%lu,\"isr_edges\":%lu,\"overflow\":%lu,\"first_edge_us\":%lu,\"last_edge_us\":%lu,\"min_interval_us\":%lu,\"max_interval_us\":%lu",
                     (unsigned long)hw_window_ms_, (unsigned long)hw_n_, (unsigned long)(h_.hb->edge_count() - hw_edge0_), (unsigned long)(h_.hb->overflow_count() - hw_ov0_),
                     (unsigned long)hw_first_, (unsigned long)hw_last_, (unsigned long)hw_min_, (unsigned long)hw_max_);
            ok_("HBRAW", m); mode_ = Sub::IDLE; break; }
        default: break;
    }
    evlog::pump();
}
}  // namespace app
