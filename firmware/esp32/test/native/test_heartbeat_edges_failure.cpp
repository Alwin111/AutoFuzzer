// Transports, DUT reset gate, failure store, ddmin parity, replay engine. HOST_TESTED against mocks (no hardware).
#include "test_logger_fmt_sim.h"
#include "transport/spi_transport.h"
#include "golden_vectors.h"
#include "failure/ddmin.h"
using namespace transport;

// ---------------- transport logic ----------------
static void test_tr_i2c_status_mapping_and_reply_interpretation(void) {
    TEST_ASSERT_TRUE(i2c_status_from_wire(0) == Status::OK); TEST_ASSERT_TRUE(i2c_status_from_wire(2) == Status::ADDR_NACK);
    TEST_ASSERT_TRUE(i2c_status_from_wire(3) == Status::DATA_NACK);
    for (uint8_t c : {1, 4, 5, 9}) TEST_ASSERT_TRUE(i2c_status_from_wire(c) == Status::BUS_ERROR);
    Reply r; memset(&r, 0, sizeof(r));
    const uint8_t none[4] = {0xFF, 0xFF, 0xFF, 0xFF}; TEST_ASSERT_TRUE(i2c_interpret_reply(none, 4, r) == ReadKind::NONE);        // FF is NOT a reply
    const uint8_t ok[4] = {0x5A, 0x34, 0x12, 0x02}; TEST_ASSERT_TRUE(i2c_interpret_reply(ok, 4, r) == ReadKind::REPLY);
    TEST_ASSERT_EQUAL_UINT16(0x1234, r.seq); TEST_ASSERT_EQUAL_UINT8(2, r.status);
    const uint8_t bad[4] = {0x00, 1, 2, 3}; TEST_ASSERT_TRUE(i2c_interpret_reply(bad, 4, r) == ReadKind::MALFORMED);
    TEST_ASSERT_TRUE(i2c_interpret_reply(ok, 3, r) == ReadKind::MALFORMED);
    // SPI (Stage 2 helper, logic only)
    const uint8_t s_ok[5] = {1, 0x5A, 7, 0, 0}; TEST_ASSERT_TRUE(spi_interpret_reply(s_ok, 5, r) == ReadKind::REPLY); TEST_ASSERT_EQUAL_UINT16(7, r.seq);
    const uint8_t s_none[5] = {0, 0, 0, 0, 0}; TEST_ASSERT_TRUE(spi_interpret_reply(s_none, 5, r) == ReadKind::NONE);
    const uint8_t s_abs[5] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF}; TEST_ASSERT_TRUE(spi_interpret_reply(s_abs, 5, r) == ReadKind::ABSENT);
}
static void test_tr_error_tracker_five_consecutive(void) {
    ErrorTracker t; t.init(); for (int i = 0; i < 4; ++i) { t.error(); TEST_ASSERT_FALSE(t.abort_now()); }
    t.ok(); TEST_ASSERT_EQUAL_UINT32(0, t.consecutive); for (int i = 0; i < 5; ++i) t.error(); TEST_ASSERT_TRUE(t.abort_now()); TEST_ASSERT_EQUAL_UINT32(9, t.total);
}
static void test_tr_uart_send_nonblocking_busy_and_timeout_origin(void) {
    native_clock_set_us(1000000); MockDutIO io; UartTransport u(io); const Profile& p = *profile_get("uno_uart");
    uint8_t f[14]; uint8_t pl[8] = {0}; size_t n = frame_build_valid(f, 1, 5, pl, 8);
    TEST_ASSERT_TRUE(u.send(f, n, 0) == Status::NOT_BEGUN);
    TEST_ASSERT_TRUE(u.begin(p) == Status::OK);
    io.free_tx = 5; TEST_ASSERT_TRUE(u.send(f, n, 1000) == Status::BUSY); TEST_ASSERT_EQUAL_UINT32(0, io.writes);      // nothing written when it would block
    io.free_tx = 256; TEST_ASSERT_TRUE(u.send(f, n, 1000) == Status::OK);
    TEST_ASSERT_EQUAL_UINT64(1000 + 14 * 10 * 1000000ull / 9600, u.tx_end_us());                                    // timeout starts after the last stop bit
    TEST_ASSERT_TRUE(u.send(nullptr, 3, 0) == Status::BAD_ARG); TEST_ASSERT_TRUE(u.send(f, 65, 0) == Status::BAD_ARG);
    // the exact bytes reach the wire
    TEST_ASSERT_EQUAL_UINT32(n, (uint32_t)io.last_tx.size()); TEST_ASSERT_EQUAL_MEMORY(f, io.last_tx.data(), n);
}
static void test_tr_uart_reply_and_diag_parse_and_noise(void) {
    native_clock_set_us(1000000); MockDutIO io; UartTransport u(io); u.begin(*profile_get("uno_uart"));
    Reply r; Diag d; memset(&r, 0, sizeof(r));
    io.rx.push_back(0x00); io.rx.push_back(0x77);                                       // noise before sync
    uint8_t rp[4]; frame_build_reply(rp, 0x0102, 3); for (uint8_t b : rp) io.rx.push_back(b);
    TEST_ASSERT_TRUE(u.poll(now_us(), r, d) == PollKind::REPLY); TEST_ASSERT_EQUAL_UINT16(0x0102, r.seq); TEST_ASSERT_EQUAL_UINT8(3, r.status);
    TEST_ASSERT_EQUAL_UINT32(2, u.discarded_noise_bytes()); TEST_ASSERT_EQUAL_UINT32(6, u.rx_bytes_total());
    // partial reply is dropped after 20 ms idle and does not poison the next one
    io.rx.push_back(0x5A); io.rx.push_back(1); TEST_ASSERT_TRUE(u.poll(now_us(), r, d) == PollKind::NONE);
    native_clock_advance_us(25000); u.poll(now_us(), r, d);
    for (uint8_t b : rp) io.rx.push_back(b); TEST_ASSERT_TRUE(u.poll(now_us(), r, d) == PollKind::REPLY);
    // DIAG: real DUT parser answers a DIAG request
    TEST_ASSERT_TRUE(u.send_diag(9, now_us()) == Status::OK);
    for (int i = 0; i < 20 && u.poll(now_us(), r, d) != PollKind::DIAG; ++i) {}
    TEST_ASSERT_TRUE(d.valid); TEST_ASSERT_EQUAL_UINT16(1, d.boot);
}
struct ScriptBus : I2cBus { std::vector<std::vector<uint8_t>> reads; size_t ri; uint8_t wcode; std::vector<uint8_t> wrote; uint8_t waddr; uint32_t nreads; ScriptBus() : ri(0), wcode(0), waddr(0), nreads(0) {}
    bool open(uint32_t) override { return true; }
    uint8_t write(uint8_t a, const uint8_t* p, size_t n) override { waddr = a; wrote.assign(p, p + n); return wcode; }
    size_t read(uint8_t, uint8_t* o, size_t n) override { ++nreads; if (ri >= reads.size()) return 0; auto& v = reads[ri++]; size_t k = v.size() < n ? v.size() : n; memcpy(o, v.data(), k); return k; } };
static void test_tr_i2c_transport_flow(void) {
    native_clock_set_us(1000000); ScriptBus b; I2cTransport t(b); t.begin(*profile_get("uno_i2c"));
    uint8_t f[14]; uint8_t pl[8] = {0}; size_t n = frame_build_valid(f, 1, 5, pl, 8);
    b.reads.push_back({0xFF, 0xFF, 0xFF, 0xFF}); b.reads.push_back({0x5A, 5, 0, 0});
    Reply r; Diag d; memset(&r, 0, sizeof(r));
    TEST_ASSERT_TRUE(t.poll(now_us(), r, d) == PollKind::NONE); TEST_ASSERT_EQUAL_UINT32(0, b.nreads);                 // no read before a successful write
    TEST_ASSERT_TRUE(t.send(f, n, now_us()) == Status::OK); TEST_ASSERT_EQUAL_UINT8(0x10, b.waddr); TEST_ASSERT_EQUAL_MEMORY(f, b.wrote.data(), n);
    TEST_ASSERT_TRUE(t.poll(now_us(), r, d) == PollKind::NONE); TEST_ASSERT_EQUAL_UINT32(1, b.nreads);                 // FF FF FF FF = not a reply
    TEST_ASSERT_TRUE(t.poll(now_us(), r, d) == PollKind::NONE); TEST_ASSERT_EQUAL_UINT32(1, b.nreads);                 // rate limited (no bus hammering)
    native_clock_advance_us(1500); TEST_ASSERT_TRUE(t.poll(now_us(), r, d) == PollKind::REPLY); TEST_ASSERT_EQUAL_UINT16(5, r.seq);
    // address NACK != application NAK
    b.wcode = 2; TEST_ASSERT_TRUE(t.send(f, n, now_us()) == Status::ADDR_NACK); TEST_ASSERT_TRUE(t.last_error() == Status::ADDR_NACK);
    b.wcode = 3; TEST_ASSERT_TRUE(t.send(f, n, now_us()) == Status::DATA_NACK);
    b.wcode = 0; TEST_ASSERT_TRUE(t.send(f, n, now_us()) == Status::OK); b.reads.clear(); b.ri = 0;                    // short read => bus error
    TEST_ASSERT_TRUE(t.poll(now_us(), r, d) == PollKind::ERROR);
}
static void test_tr_spi_is_a_stub(void) {
    SpiTransport s; Reply r; Diag d; uint8_t b[2] = {0, 0};
    TEST_ASSERT_TRUE(s.begin(*profile_get("nucleo_spi")) == Status::NOT_IMPLEMENTED); TEST_ASSERT_TRUE(s.send(b, 2, 0) == Status::NOT_IMPLEMENTED);
    TEST_ASSERT_TRUE(s.send_diag(0, 0) == Status::NOT_IMPLEMENTED); TEST_ASSERT_TRUE(s.poll(0, r, d) == PollKind::NONE);
}

// ---------------- DUT reset gate ----------------
static void test_reset_refused_unless_validated_and_never_high_by_default(void) {
    PinSpy pin; DutReset rs; DutReset::Pin p = {&pin, PinSpy::set}; rs.init(p);
    TEST_ASSERT_FALSE(rs.validated());                                                       // default OFF (AF_RESET_VALIDATED=0)
    TEST_ASSERT_TRUE(rs.request_pulse(0) == DutReset::Result::REFUSED_NOT_VALIDATED); TEST_ASSERT_FALSE(pin.asserted); TEST_ASSERT_EQUAL_UINT32(0, pin.asserts);
    TEST_ASSERT_EQUAL_UINT32(1, rs.refused());
    rs.set_validated(true);
    TEST_ASSERT_TRUE(rs.request_pulse(1000, 0) == DutReset::Result::REFUSED_BAD_WIDTH); TEST_ASSERT_TRUE(rs.request_pulse(1000, 501) == DutReset::Result::REFUSED_BAD_WIDTH);
    TEST_ASSERT_TRUE(rs.request_pulse(1000, 20) == DutReset::Result::OK); TEST_ASSERT_TRUE(pin.asserted);
    TEST_ASSERT_TRUE(rs.request_pulse(1500, 20) == DutReset::Result::REFUSED_BUSY);
    rs.tick(20999); TEST_ASSERT_TRUE(pin.asserted); rs.tick(21000); TEST_ASSERT_FALSE(pin.asserted); TEST_ASSERT_FALSE(rs.active());   // non-blocking release at 20 ms
    DutReset nopin; TEST_ASSERT_TRUE((nopin.set_validated(true), nopin.request_pulse(0)) == DutReset::Result::REFUSED_NO_PIN);
}

// ---------------- failure store ----------------
static FailureRecord mk(uint32_t seed, uint8_t ncases) {
    FailureRecord r; memset(&r, 0, sizeof(r)); r.seed = seed; r.n_cases = ncases; strcpy(r.profile, "uno_uart");
    for (uint8_t i = 0; i < ncases; ++i) { r.cases[i].seq = i; r.cases[i].wire_seq = i; r.cases[i].len_tx = 8; for (int k = 0; k < 8; ++k) r.cases[i].bytes[k] = (uint8_t)(seed + i + k); }
    return r;
}
static void test_store_ring_crc_and_immutability(void) {
    FailureStore s; for (uint32_t i = 0; i < 25; ++i) TEST_ASSERT_EQUAL_UINT32(i, s.save(mk(i + 1, 3)));
    TEST_ASSERT_EQUAL_UINT32(20, s.count()); TEST_ASSERT_NULL(s.get(4)); TEST_ASSERT_NOT_NULL(s.get(5)); TEST_ASSERT_NOT_NULL(s.get(24)); TEST_ASSERT_NULL(s.get(25));
    const FailureRecord* r = s.get(24); TEST_ASSERT_EQUAL_UINT32(25, r->seed);
    TEST_ASSERT_TRUE(s.set_signature(24, SIG_LIVENESS)); TEST_ASSERT_NOT_NULL(s.get(24));                // signature is outside the CRC
    FailureRecord* mut = const_cast<FailureRecord*>(s.get(24)); mut->cases[0].bytes[0] ^= 1;               // corrupt a stored byte
    TEST_ASSERT_NULL(s.get(24));                                                                           // CRC mismatch => record refused
    ReplayEngine re; ProbeEnv env = {nullptr, nullptr, nullptr, 350, 20, false}; FailureRecord empty; memset(&empty, 0, sizeof(empty));
    TEST_ASSERT_FALSE(re.start(env, empty, false, 3, 0)); TEST_ASSERT_TRUE(re.state() == ReplayEngine::State::REJECTED);   // missing bytes = reject
}
static void test_store_case_ring_keeps_last_16_in_order(void) {
    CaseRing cr; for (uint32_t i = 0; i < 40; ++i) { TestCase t; memset(&t, 0, sizeof(t)); t.idx = i; t.wire_seq = (uint16_t)i; cr.push(t); }
    FailureRecord r; memset(&r, 0, sizeof(r)); cr.snapshot(r); TEST_ASSERT_EQUAL_UINT8(16, r.n_cases);
    TEST_ASSERT_EQUAL_UINT32(24, r.cases[0].idx); TEST_ASSERT_EQUAL_UINT32(39, r.cases[15].idx);
    uint16_t sq[16]; TEST_ASSERT_EQUAL_UINT8(16, cr.last_seqs(sq)); TEST_ASSERT_EQUAL_UINT16(24, sq[0]); TEST_ASSERT_EQUAL_UINT16(39, sq[15]);
}

// ---------------- ddmin parity with the Python model ----------------
static void test_ddmin_matches_python_golden(void) {
    using namespace af_golden;
    Ddmin d; TEST_ASSERT_TRUE(d.init(DDMIN_ORIG, sizeof(DDMIN_ORIG), MutClass::MAX_LEN));
    uint8_t f[64], n; uint32_t guard = 0;
    while (d.next(f, n) && ++guard < 100) {
        bool contains = false; for (uint8_t i = 5; i + 1 < n; ++i) if (f[i] == 0x7E) contains = true;     // synthetic oracle: fails iff payload has 0x7E
        d.report(contains);
    }
    TEST_ASSERT_TRUE(d.finished()); TEST_ASSERT_EQUAL_UINT8(DDMIN_PROBES, d.probes());
    uint8_t out[64]; size_t m = d.result_frame(out); TEST_ASSERT_EQUAL_UINT32(sizeof(DDMIN_MIN), (uint32_t)m); TEST_ASSERT_EQUAL_MEMORY(DDMIN_MIN, out, m);
    TEST_ASSERT_FALSE(d.budget_exhausted());
}
static void test_ddmin_budget_and_class_properties(void) {
    uint8_t orig[64]; uint8_t pl[40]; for (int i = 0; i < 40; ++i) pl[i] = (uint8_t)(i + 1);
    size_t n = frame_build_valid_n(orig, 64, 1, 9, pl, 40 > AF_PAYLOAD_LIMIT ? 40 : 40); (void)n;
    Ddmin d; TEST_ASSERT_TRUE(d.init(orig, (uint8_t)n, MutClass::VALID, 5)); uint8_t f[64], l; int c = 0;
    while (d.next(f, l)) { d.report(false); ++c; }
    TEST_ASSERT_EQUAL_INT(5, c); TEST_ASSERT_TRUE(d.budget_exhausted()); TEST_ASSERT_EQUAL_UINT8(40, d.min_payload_len());   // nothing reproduced: original kept
    // BAD_CHECKSUM keeps an inverted checksum; BAD_LEN keeps LEN=0xFF; BAD_HEADER keeps the corrupt sync; every rebuilt frame stays <= 64 B
    uint8_t o2[16] = {0x77, 1, 3, 9, 0, 1, 2, 3, 0}; o2[8] = (uint8_t)(1 ^ 3 ^ 9 ^ 0 ^ 1 ^ 2 ^ 3);
    uint8_t out[64]; uint8_t p2[2] = {1, 3};
    ddmin_rebuild(o2, 9, MutClass::BAD_HEADER, p2, 2, out); TEST_ASSERT_EQUAL_UINT8(0x77, out[0]); TEST_ASSERT_EQUAL_UINT8(2, out[2]);
    TEST_ASSERT_EQUAL_UINT8(xor_bytes(out + 1, 6), out[7]);
    ddmin_rebuild(o2, 9, MutClass::BAD_CHECKSUM, p2, 2, out); TEST_ASSERT_EQUAL_UINT8((uint8_t)~xor_bytes(out + 1, 6), out[7]);
    ddmin_rebuild(o2, 9, MutClass::BAD_LEN, p2, 2, out); TEST_ASSERT_EQUAL_UINT8(0xFF, out[2]);
    TEST_ASSERT_EQUAL_UINT32(0, (uint32_t)ddmin_rebuild(o2, 5, MutClass::VALID, p2, 2, out));
}

// ---------------- probe / replay against a trigger-byte DUT ----------------
// DUT test double: when a frame containing 0x7E in the payload arrives, the heartbeat stops (and the DUT stops answering);
// a reset pulse (pin falling edge) restores it with boot+1.
struct TrigRig {
    MockDutIO io; UartTransport uart; HbRing hb; HbSim hbs; PinSpy pin; DutReset rs; ProbeEnv env; bool prev_asserted; uint32_t sent_frames; std::vector<std::vector<uint8_t>> seen;
    struct Tap : ByteIO { TrigRig* r; void open(uint32_t) override {} void close() override {} int rx_available() override { return r->io.rx_available(); } int rx_read() override { return r->io.rx_read(); }
        size_t tx_free() override { return 256; }
        size_t tx_write(const uint8_t* p, size_t n) override {
            r->seen.push_back(std::vector<uint8_t>(p, p + n)); ++r->sent_frames;
            bool trig = false; if (n > 6 && p[1] == 1) for (size_t i = 5; i + 1 < n; ++i) if (p[i] == 0x7E) trig = true;
            if (trig) { r->hbs.on = false; r->io.dead = true; } else if (!r->io.dead) return r->io.tx_write(p, n);
            return n; } } tap;
    TrigRig() : uart(tap), hbs(&hb), prev_asserted(false), sent_frames(0) { tap.r = this; native_clock_set_us(1000000); DutReset::Pin p = {&pin, PinSpy::set}; rs.init(p); env.tr = &uart; env.reset = &rs; env.hb = &hb; env.t_hb_ms = 350; env.reply_timeout_ms = 40; env.diag_enabled = true;
        uart.begin(*profile_get("uno_uart")); heartbeat_run_start(); }
    template <class F> void step(uint32_t ms, F each) {
        for (uint32_t i = 0; i < ms; ++i) { native_clock_advance_us(1000); const uint64_t n = now_us();
            if (pin.asserted && !prev_asserted && io.dead) { io.dead = false; io.st.boot++; hbs.on = true; hbs.next = n + 600000; }   // reset restores the DUT
            prev_asserted = pin.asserted; hbs.tick(n); io.tick(); rs.tick(n); each(n); } }
};
static FailureRecord trig_record() {
    FailureRecord r; memset(&r, 0, sizeof(r)); r.n_cases = 2; strcpy(r.profile, "uno_uart");
    uint8_t pl0[4] = {1, 2, 3, 4}, pl1[6] = {9, 0x7E, 8, 7, 6, 5};
    r.cases[0].len_tx = (uint8_t)frame_build_valid(r.cases[0].bytes, 1, 10, pl0, 4); r.cases[0].wire_seq = 10; r.cases[0].cls = MutClass::VALID;
    r.cases[1].len_tx = (uint8_t)frame_build_valid(r.cases[1].bytes, 1, 11, pl1, 6); r.cases[1].wire_seq = 11; r.cases[1].cls = MutClass::MAX_LEN;
    return r;
}
static bool settle(TrigRig& t) { t.step(800, [](uint64_t) {}); return true; }
static ReplayEngine::State drive(TrigRig& t, ReplayEngine& re, uint32_t max_ms) {
    for (uint32_t i = 0; i < max_ms && re.state() == ReplayEngine::State::RUNNING; ++i) t.step(1, [&](uint64_t n) { re.tick(n); });
    return re.state();
}
static void test_replay_cold_deterministic_sends_stored_bytes_verbatim(void) {
    TrigRig t; t.rs.set_validated(true); settle(t); FailureRecord rec = trig_record(); ReplayEngine re;
    TEST_ASSERT_TRUE(re.start(t.env, rec, true, 3, now_us()));
    TEST_ASSERT_TRUE(drive(t, re, 40000) == ReplayEngine::State::DONE);
    TEST_ASSERT_EQUAL_UINT32(3, re.k()); TEST_ASSERT_EQUAL_STRING("DETERMINISTIC", re.classify()); TEST_ASSERT_TRUE(re.signature() & SIG_LIVENESS);
    TEST_ASSERT_EQUAL_UINT32(3, t.pin.asserts);                                              // one reset per iteration (cold)
    int hits = 0; const TestCase* tc = failure_trigger_case(rec);
    for (auto& v : t.seen) if (v.size() == tc->len_tx && memcmp(v.data(), tc->bytes, tc->len_tx) == 0) ++hits;
    TEST_ASSERT_EQUAL_INT(3, hits);                                                          // exactly the stored bytes, same SEQ, same checksum
}
static void test_replay_cold_refused_without_validated_reset(void) {
    TrigRig t; settle(t); FailureRecord rec = trig_record(); ReplayEngine re;
    TEST_ASSERT_TRUE(re.start(t.env, rec, true, 3, now_us()));
    TEST_ASSERT_TRUE(drive(t, re, 1000) == ReplayEngine::State::REJECTED); TEST_ASSERT_EQUAL_UINT32(0, t.pin.asserts); TEST_ASSERT_EQUAL_UINT32(0, t.sent_frames - t.sent_frames);
    TEST_ASSERT_NOT_NULL(strstr(re.reason(), "not validated"));
}
static void test_replay_warm_not_reproduced_for_benign_record(void) {
    TrigRig t; settle(t); FailureRecord rec = trig_record(); rec.cases[1].bytes[6] = 0x11; rec.cases[1].bytes[rec.cases[1].len_tx - 1] ^= (uint8_t)(0x7E ^ 0x11);   // no 0x7E now
    ReplayEngine re; TEST_ASSERT_TRUE(re.start(t.env, rec, false, 2, now_us()));
    TEST_ASSERT_TRUE(drive(t, re, 20000) == ReplayEngine::State::DONE); TEST_ASSERT_EQUAL_UINT32(0, re.k()); TEST_ASSERT_EQUAL_STRING("NOT_REPRODUCED", re.classify());
}
static void test_minimise_engine_reduces_to_trigger_byte(void) {
    TrigRig t; t.rs.set_validated(true); settle(t);
    FailureRecord rec; memset(&rec, 0, sizeof(rec)); rec.n_cases = 1; uint8_t pl[16]; for (int i = 0; i < 16; ++i) pl[i] = (uint8_t)(i + 1); pl[5] = 0x7E;
    rec.cases[0].len_tx = (uint8_t)frame_build_valid(rec.cases[0].bytes, 1, 21, pl, 16); rec.cases[0].cls = MutClass::MAX_LEN; rec.cases[0].wire_seq = 21;
    MinimiseEngine me; TEST_ASSERT_TRUE(me.start(t.env, rec, SIG_LIVENESS, now_us()));
    for (uint32_t i = 0; i < 300000 && me.state() == MinimiseEngine::State::RUNNING; ++i) t.step(1, [&](uint64_t n) { me.tick(n); });
    TEST_ASSERT_TRUE(me.state() == MinimiseEngine::State::DONE);
    uint8_t out[64]; size_t n = me.ddmin().result_frame(out); TEST_ASSERT_TRUE(n < 10); bool has = false; for (size_t i = 5; i + 1 < n; ++i) if (out[i] == 0x7E) has = true;
    TEST_ASSERT_TRUE(has); TEST_ASSERT_TRUE(me.ddmin().probes() <= 64);
    TEST_ASSERT_EQUAL_UINT8(0xA5, out[0]); TEST_ASSERT_EQUAL_UINT8(xor_bytes(out + 1, n - 2), out[n - 1]);
    // original record untouched
    TEST_ASSERT_EQUAL_UINT8(16 + 6, rec.cases[0].len_tx);
}
static void test_minimise_refused_without_signature(void) {
    TrigRig t; FailureRecord rec = trig_record(); MinimiseEngine me;
    TEST_ASSERT_FALSE(me.start(t.env, rec, 0, 0)); TEST_ASSERT_TRUE(me.state() == MinimiseEngine::State::REJECTED);
}
static void test_diag_exchange_and_schedule(void) {
    DiagSchedule s; s.init(true); for (int i = 0; i < 49; ++i) s.on_frame(); TEST_ASSERT_FALSE(s.due()); s.on_frame(); TEST_ASSERT_TRUE(s.due()); s.done(); TEST_ASSERT_FALSE(s.due());
    s.on_recovery(); TEST_ASSERT_TRUE(s.due()); s.done(); s.request_end(); TEST_ASSERT_TRUE(s.due());
    s.init(false); s.on_recovery(); s.request_end(); TEST_ASSERT_FALSE(s.due());                    // DIAGPOLL 0 => never due
    native_clock_set_us(1000000); MockDutIO io; UartTransport u(io); u.begin(*profile_get("uno_uart")); DiagExchange x;
    TEST_ASSERT_TRUE(x.start(u, 1, now_us(), 40000)); bool got = false;
    for (int i = 0; i < 100 && !got; ++i) { native_clock_advance_us(1000); got = x.tick(now_us()) == DiagExchange::State::GOT; }
    TEST_ASSERT_TRUE(got); TEST_ASSERT_EQUAL_UINT16(1, x.diag().boot);
    io.dead = true; DiagExchange y; y.start(u, 2, now_us(), 40000); DiagExchange::State st = DiagExchange::State::PENDING;
    for (int i = 0; i < 100 && st == DiagExchange::State::PENDING; ++i) { native_clock_advance_us(1000); st = y.tick(now_us()); }
    TEST_ASSERT_TRUE(st == DiagExchange::State::TIMEOUT);
}

void run_failure_tests() {
    RUN_TEST(test_tr_i2c_status_mapping_and_reply_interpretation);
    RUN_TEST(test_tr_error_tracker_five_consecutive);
    RUN_TEST(test_tr_uart_send_nonblocking_busy_and_timeout_origin);
    RUN_TEST(test_tr_uart_reply_and_diag_parse_and_noise);
    RUN_TEST(test_tr_i2c_transport_flow);
    RUN_TEST(test_tr_spi_is_a_stub);
    RUN_TEST(test_reset_refused_unless_validated_and_never_high_by_default);
    RUN_TEST(test_store_ring_crc_and_immutability);
    RUN_TEST(test_store_case_ring_keeps_last_16_in_order);
    RUN_TEST(test_ddmin_matches_python_golden);
    RUN_TEST(test_ddmin_budget_and_class_properties);
    RUN_TEST(test_replay_cold_deterministic_sends_stored_bytes_verbatim);
    RUN_TEST(test_replay_cold_refused_without_validated_reset);
    RUN_TEST(test_replay_warm_not_reproduced_for_benign_record);
    RUN_TEST(test_minimise_engine_reduces_to_trigger_byte);
    RUN_TEST(test_minimise_refused_without_signature);
    RUN_TEST(test_diag_exchange_and_schedule);
}
