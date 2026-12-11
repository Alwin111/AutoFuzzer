// Shared host simulation rig for the application-layer tests (logger / runner / failure). Test-only.
#pragma once
#include "test_common.h"
#include "native_platform.h"
#include "core/platform.h"
#include "af_dut_protocol.h"
#include "logging/event_logger.h"
#include "transport/transport.h"
#include "transport/uart_transport.h"
#include "transport/i2c_transport.h"
#include "monitoring/heartbeat_ring.h"
#include "faults/dut_reset.h"
#include "failure/store.h"
#include "failure/probe.h"
#include "campaign_runner/runner.h"
#include "campaign_runner/app.h"
#include <string>
#include <vector>
#include <deque>

struct MemSink {
    std::string out; size_t room; bool unlimited;
    MemSink() : room(0), unlimited(true) {}
    static size_t wr(void* c, const uint8_t* p, size_t n) {
        MemSink* s = (MemSink*)c; if (!s->unlimited) { if (n > s->room) n = s->room; s->room -= n; }
        s->out.append((const char*)p, n); return n; }
    static size_t rm(void* c) { MemSink* s = (MemSink*)c; return s->unlimited ? 4096 : s->room; }
    evlog::Sink sink() { evlog::Sink k = {this, wr, rm}; return k; }
};

// Mock UART link to the real DUT parser (firmware/dut/common). Bytes written by the controller are fed to the DUT at the
// current virtual time; DUT replies are queued for the controller. `dead` => the DUT ignores everything.
struct MockDutIO : transport::ByteIO {
    AfState st; AfDutParser<32> dut; std::deque<uint8_t> rx; bool dead; bool silent; std::vector<uint8_t> last_tx; uint32_t writes; size_t free_tx;
    MockDutIO() : dut(&st, 0, af_dut::discard_gap_us(9600)), dead(false), silent(false), writes(0), free_tx(256) { st.magic = 0; af_state_boot(st); }
    void open(uint32_t) override {}
    void close() override {}
    int rx_available() override { return (int)rx.size(); }
    int rx_read() override { if (rx.empty()) return -1; uint8_t b = rx.front(); rx.pop_front(); return b; }
    size_t tx_free() override { return free_tx; }
    size_t tx_write(const uint8_t* p, size_t n) override {
        ++writes; last_tx.assign(p, p + n);
        if (dead) return n;
        for (size_t i = 0; i < n; ++i) { AfResult r = dut.feed(p[i], (uint32_t)now_us()); push(r); }
        return n;
    }
    void push(const AfResult& r) { if (!silent) for (uint8_t i = 0; i < r.reply_len; ++i) rx.push_back(r.reply[i]); }
    void tick() { if (!dead) { AfResult r = dut.tick((uint32_t)now_us()); push(r); } }
};

struct HbSim {   // DUT heartbeat: toggles every 100 ms into the ISR ring while `on`
    HbRing* ring; bool on; uint64_t next; uint8_t lvl;
    explicit HbSim(HbRing* r) : ring(r), on(true), next(0), lvl(0) {}
    void tick(uint64_t now) { if (on && now >= next) { lvl ^= 1; ring->push_from_isr(now, lvl); next = now + 100000u; } }
};

struct PinSpy { bool asserted; uint32_t asserts; PinSpy() : asserted(false), asserts(0) {}
    static void set(void* c, bool a) { PinSpy* p = (PinSpy*)c; if (a && !p->asserted) ++p->asserts; p->asserted = a; } };

struct Rig {
    MemSink sink; MockDutIO io; transport::UartTransport uart; HbRing hb; HbSim hbs; DutReset reset; PinSpy pin; FailureStore store; runner::Runner run;
    Rig() : uart(io), hbs(&hb) {
        native_clock_set_us(1000000); evlog::init(sink.sink());
        DutReset::Pin p = {&pin, PinSpy::set}; reset.init(p);
    }
    runner::RunConfig cfg(const char* profile = "uno_uart", uint32_t seed = 7, uint32_t dur_s = 8) {
        runner::RunConfig c; memset(&c, 0, sizeof(c)); c.profile = profile_get(profile); c.iface = Iface::UART; c.board = "uno"; c.iface_name = "uart";
        c.seed = seed; c.duration_s = dur_s; c.policy = runner::Policy::CONTINUE; c.mode = runner::Mode::FUZZ; c.adaptive = false; c.diagpoll = true;
        c.badlen = BadLenContract::NAK; c.fw = "0.1.0"; c.git = "native"; c.flags = "TEST"; c.fault_build = "unknown"; return c; }
    runner::Deps deps(transport::Transport* t = nullptr) { runner::Deps d = {t ? t : &uart, &reset, &hb, &store}; return d; }
    // advance virtual time in 1 ms steps for `ms` milliseconds
    template <class F> void step(uint32_t ms, F each) {
        for (uint32_t i = 0; i < ms; ++i) { native_clock_advance_us(1000); const uint64_t n = now_us(); hbs.tick(n); io.tick(); run.tick(n); each(n); evlog::pump(); }
    }
    void step(uint32_t ms) { step(ms, [](uint64_t) {}); }
    bool run_until_idle(uint32_t max_ms) { for (uint32_t i = 0; i < max_ms && run.active(); ++i) step(1); evlog::flush(1000); return !run.active(); }
};

// ---- JSONL helpers: tiny field extractors (the lines are produced by our own writer; full validation = jsonschema) ----
static inline std::vector<std::string> lines_of(const std::string& s, bool include_hash = false) {
    std::vector<std::string> v; size_t p = 0;
    while (p < s.size()) { size_t e = s.find('\n', p); if (e == std::string::npos) e = s.size(); std::string l = s.substr(p, e - p); if (!l.empty() && (include_hash || l[0] != '#')) v.push_back(l); p = e + 1; }
    return v;
}
static inline long jnum(const std::string& l, const char* key) {
    std::string k = std::string("\"") + key + "\":"; size_t p = l.find(k); if (p == std::string::npos) return -1; return atol(l.c_str() + p + k.size());
}
static inline std::string jstr(const std::string& l, const char* key) {
    std::string k = std::string("\"") + key + "\":\""; size_t p = l.find(k); if (p == std::string::npos) return ""; p += k.size();
    return l.substr(p, l.find('"', p) - p);
}
static inline size_t count_ev(const std::vector<std::string>& v, const char* ev) { size_t n = 0; for (auto& l : v) if (jstr(l, "ev") == ev) ++n; return n; }
// optional dump for external jsonschema validation (env AF_JSONL_DUMP=<path>); appended, one run per call
void af_dump_jsonl(const std::string& text);

void run_app_tests();   // registered via linker wrap (see test_heartbeat_edges.cpp)
void run_logger_tests(); void run_cli_tests(); void run_hb_tests(); void run_runner_tests(); void run_failure_tests();
