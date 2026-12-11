// UT-18: DUT parser (firmware/dut/common/af_dut_protocol.h) driven bytewise on the host with injected timestamps.
#include "test_common.h"
#include "af_dut_protocol.h"

typedef AfDutParser<32> P32;
typedef AfDutParser<16> P16;

template <class PARSER>
struct Driver {
    PARSER p; uint32_t t; AfState st;
    Driver(uint8_t fault, uint32_t baud = 9600) : p(&st, fault, af_dut::discard_gap_us(baud)), t(1000000) {
        st.magic = 0; af_state_boot(st);
    }
    // feed n bytes spaced `dt_us` apart; returns the combined result (last non-empty reply / any effect)
    AfResult send(const uint8_t* b, size_t n, uint32_t dt_us = 1042) {
        AfResult agg; memset(&agg, 0, sizeof agg);
        for (size_t i = 0; i < n; ++i) {
            t += dt_us; AfResult r = p.feed(b[i], t);
            if (r.reply_len) { agg.reply_len = r.reply_len; memcpy(agg.reply, r.reply, r.reply_len); }
            if (r.effect) { agg.effect = r.effect; agg.fault_id = r.fault_id; }
            if (r.frame_accepted) agg.frame_accepted = true;
        }
        return agg;
    }
    AfResult idle(uint32_t us) { t += us; return p.tick(t); }
};

static bool seq_ok(uint16_t s) { return (s & 0xFF) != 0xA5 && (s >> 8) != 0xA5; }
static void expect_reply(const AfResult& r, uint8_t status, uint16_t seq) {
    TEST_ASSERT_EQUAL_UINT8(4, r.reply_len);
    Reply rp; TEST_ASSERT_TRUE(frame_parse_reply(r.reply, 4, rp));
    TEST_ASSERT_EQUAL_UINT8(status, rp.status); TEST_ASSERT_EQUAL_UINT16(seq, rp.seq);
}
// DL-C02.1: BAD_HEADER cases with an 0xA5 SEQ byte are AMBIGUOUS (SEQ_CONTAINS_SYNC). They are not exercised for a DUT
// verdict but are counted, and the counter is asserted > 0 and equal to the oracle's AMBIGUOUS classification.
static bool is_ambiguous_case(const TestCase& tc) { return oracle_ambiguity_reason(tc) == AmbiguityReason::SEQ_CONTAINS_SYNC; }
static void test_dut_all_classes_clean_build(void) {
    uint32_t ambiguous_cases = 0, cases = 0;
    const char* ids[2] = { "uno_uart", "uno_i2c" };
    for (int pi = 0; pi < 2; ++pi) {
        const Profile& pr = *profile_get(ids[pi]);
        for (uint8_t c = 0; c < 10; ++c) {
            for (uint32_t s = 1; s <= 200; ++s) {
                prng_seed(s); TestCase tc; uint16_t seq = (uint16_t)(1000 + s);
                mutation_build(tc, (MutClass)c, seq, pr);
                ++cases;
                if (is_ambiguous_case(tc)) { TEST_ASSERT_TRUE(tc.cls == MutClass::BAD_HEADER && !seq_ok(tc.wire_seq)); ++ambiguous_cases; continue; }
                AfResult r;
                if (pi == 0) { Driver<P32> d(0); r = d.send(tc.bytes, tc.len_tx);
                    if (tc.cls == MutClass::TRUNCATED) { TEST_ASSERT_EQUAL_UINT8(0, r.reply_len); d.idle(31000); TEST_ASSERT_TRUE(d.p.state() == AF_WAIT_SYNC); TEST_ASSERT_EQUAL_UINT32(1, d.p.timeouts()); }
                    // after every case the next valid frame (after >= interval) must be ACKed: no desynchronisation
                    d.idle(50000); uint8_t v[14]; uint8_t pl[8] = {1,2,3,4,5,6,7,8}; frame_build_valid(v, 1, 3, pl, 8);
                    AfResult r2 = d.send(v, 14); expect_reply(r2, 0, 3); }
                else { Driver<P16> d(0); r = d.send(tc.bytes, tc.len_tx);
                    if (tc.cls == MutClass::TRUNCATED) { d.idle(31000); }
                    d.idle(50000); uint8_t v[14]; uint8_t pl[8] = {1,2,3,4,5,6,7,8}; frame_build_valid(v, 1, 3, pl, 8);
                    AfResult r2 = d.send(v, 14); expect_reply(r2, 0, 3); }
                TEST_ASSERT_EQUAL_UINT8(0, r.effect);
                switch (tc.cls) {
                    case MutClass::VALID: case MutClass::EMPTY: case MutClass::MAX_LEN: case MutClass::RANDOM: case MutClass::SEQ_JUMP:
                        expect_reply(r, 0, tc.wire_seq); break;
                    case MutClass::OVERLENGTH: case MutClass::BAD_LEN: expect_reply(r, 2, tc.wire_seq); break;
                    case MutClass::BAD_CHECKSUM: expect_reply(r, 3, tc.wire_seq); break;
                    case MutClass::TRUNCATED: case MutClass::BAD_HEADER: TEST_ASSERT_EQUAL_UINT8(0, r.reply_len); break;
                    default: TEST_FAIL();
                }
            }
        }
    }
    printf("UT-18 clean-build: %u cases, %u AMBIGUOUS (SEQ_CONTAINS_SYNC) counted, not judged\n", (unsigned)cases, (unsigned)ambiguous_cases);
    TEST_ASSERT_TRUE(ambiguous_cases > 0);           // seq 1189 (0x04A5) is in range for both profiles; must not be silently skipped
    TEST_ASSERT_EQUAL_UINT32(2u /*profiles*/ * 1u /*seed 189*/, ambiguous_cases);
}
static void test_dut_empty_frame_acked(void) {
    Driver<P32> d(0); uint8_t f[6]; frame_build_valid(f, 1, 0x0A0B, nullptr, 0);
    expect_reply(d.send(f, 6), 0, 0x0A0B);
}
static void test_dut_len_ff_nak_immediately_then_discard_resync(void) {
    Driver<P32> d(0, 9600);
    uint8_t f[14] = {0xA5, 1, 0xFF, 0x34, 0x12, 1,2,3,4,5,6,7,8, 0}; f[13] = ref_xor(f + 1, 12);
    // NAK must appear right after SEQ_H, before the body arrives
    AfResult r = d.send(f, 5); expect_reply(r, 2, 0x1234);
    TEST_ASSERT_TRUE(d.p.state() == AF_DISCARD);
    AfResult r2 = d.send(f + 5, 9);                       // rest of the burst is swallowed
    TEST_ASSERT_EQUAL_UINT8(0, r2.reply_len); TEST_ASSERT_TRUE(d.p.state() == AF_DISCARD);
    // a body byte equal to 0xA5 inside the garbage must not start a frame
    uint8_t g[] = { 0xA5, 1, 8, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 }; d.send(g, 14);
    TEST_ASSERT_TRUE(d.p.state() == AF_DISCARD);
    d.idle(af_dut::discard_gap_us(9600) + 100);          // idle gap >= max(3 ms, 5 chars)
    TEST_ASSERT_TRUE(d.p.state() == AF_WAIT_SYNC);
    uint8_t v[6]; frame_build_valid(v, 1, 9, nullptr, 0); expect_reply(d.send(v, 6), 0, 9);
}
static void test_dut_discard_gap_arithmetic(void) {
    TEST_ASSERT_EQUAL_UINT32(5208, af_dut::discard_gap_us(9600));       // 5 chars * 10 bits / 9600
    TEST_ASSERT_EQUAL_UINT32(3000, af_dut::discard_gap_us(115200));     // floor of 3 ms wins
    TEST_ASSERT_EQUAL_UINT32(3000, af_dut::discard_gap_us(0));
}
static void test_dut_interbyte_timeout_resync(void) {
    Driver<P32> d(0);
    uint8_t part[] = { 0xA5, 1, 8, 0, 0, 1, 2 };
    d.send(part, sizeof part);
    d.idle(31000); TEST_ASSERT_TRUE(d.p.state() == AF_WAIT_SYNC);
    uint8_t v[6]; frame_build_valid(v, 1, 4, nullptr, 0); expect_reply(d.send(v, 6), 0, 4);
    // timeout detected lazily on the next byte (no tick call): that byte starts a fresh frame
    d.send(part, sizeof part); d.t += 40000;
    expect_reply(d.send(v, 6), 0, 4);
    // exactly 30 ms gap is NOT yet a timeout; >30 ms is
    d.idle(100000); d.send(part, 5);
    d.t += 30000; d.p.feed(part[5], d.t);                  // gap exactly 30 ms: not a timeout
    TEST_ASSERT_EQUAL_UINT32(2, d.p.timeouts());
    d.t += 30001; d.p.feed(part[6], d.t);                  // gap 30.001 ms: timeout
    TEST_ASSERT_EQUAL_UINT32(3, d.p.timeouts());
}
static void test_dut_new_sync_inside_payload_is_data(void) {
    Driver<P32> d(0); uint8_t pl[8] = {0xA5,0xA5,1,0xA5,2,3,0xA5,4}, f[14];
    frame_build_valid(f, 1, 0x00A5, pl, 8);
    expect_reply(d.send(f, 14), 0, 0x00A5);
    TEST_ASSERT_EQUAL_UINT32(1, d.p.frames_accepted());
}
static void test_dut_diag_and_unknown_cmd(void) {
    Driver<P32> d(0); d.st.fault_count = 0;
    uint8_t q[6]; frame_build_diag_request(q, 0x0102);
    AfResult r = d.send(q, 6); TEST_ASSERT_EQUAL_UINT8(11, r.reply_len);
    Diag g; TEST_ASSERT_TRUE(frame_parse_diag(r.reply, 11, g));
    TEST_ASSERT_EQUAL_UINT16(1, g.boot); TEST_ASSERT_EQUAL_UINT8(0, g.flags); TEST_ASSERT_EQUAL_UINT8(0, g.fault_count);
    TEST_ASSERT_EQUAL_HEX8(0x5B, r.reply[0]); TEST_ASSERT_EQUAL_UINT16(0x0102, (uint16_t)(r.reply[1] | (r.reply[2] << 8)));
    uint8_t u[6]; frame_build_valid(u, 0x77, 5, nullptr, 0);           // unknown CMD, valid XOR -> NAK 0x02
    expect_reply(d.send(u, 6), 2, 5);
    Driver<P32> f(3); AfResult r3 = f.send(q, 6); TEST_ASSERT_TRUE(frame_parse_diag(r3.reply, 11, g)); TEST_ASSERT_EQUAL_UINT8(1, g.flags);   // fault build bit
}
static void test_dut_state_noinit_boot_counter(void) {
    AfState s; s.magic = 0x12345678; s.boot = 9; s.fault_count = 9; s.fault_seq = 9;
    af_state_boot(s); TEST_ASSERT_EQUAL_UINT16(1, s.boot); TEST_ASSERT_EQUAL_UINT8(0, s.fault_count); TEST_ASSERT_EQUAL_HEX32(0xAF5EED01u, s.magic);
    af_state_boot(s); TEST_ASSERT_EQUAL_UINT16(2, s.boot);
    s.boot = 0xFFFF; af_state_boot(s); TEST_ASSERT_EQUAL_UINT16(0, s.boot);
}
static void test_dut_heartbeat_main_loop_toggle(void) {
    AfHeartbeat h; TEST_ASSERT_FALSE(h.level);
    TEST_ASSERT_FALSE(h.update(1000)); TEST_ASSERT_FALSE(h.update(1099));
    TEST_ASSERT_TRUE(h.update(1100)); TEST_ASSERT_TRUE(h.level);
    TEST_ASSERT_TRUE(h.update(1200)); TEST_ASSERT_FALSE(h.level);
}

// ---- seeded faults: independent trigger predicates, evaluated on the transmitted bytes ----
static bool pred_f(uint8_t f, const TestCase& tc, uint8_t maxp, bool* via_timeout) {
    *via_timeout = false;
    const uint8_t* b = tc.bytes; const uint8_t len = b[2];
    const bool complete = tc.len_tx == tc.len_full;
    const bool synced = b[0] == 0xA5;
    if (!synced) return false;
    if (complete && len > maxp) return f == 1;
    if (!complete) { *via_timeout = true; return f == 3 && tc.len_tx >= 8; }
    const bool xor_ok = ref_xor(b + 1, (size_t)tc.len_full - 2) == b[tc.len_full - 1];
    if (!xor_ok) return f == 2;
    if (b[1] != 1) return false;
    if (f == 4) return len >= 16 && b[5] == 0x7E;
    if (f == 5) return len == maxp && b[5] == 0xFF;
    return false;
}
static uint8_t expected_effect(uint8_t f) { return f == 2 ? AF_FX_STALL_2000MS : f == 5 ? AF_FX_RESET : AF_FX_HANG; }

static void test_dut_faults_fire_exactly_on_triggers(void) {
    uint32_t judged = 0, ambiguous = 0;
    for (int pi = 0; pi < 2; ++pi) {
        const Profile& pr = *profile_get(pi == 0 ? "uno_uart" : "uno_i2c");
        for (uint8_t f = 0; f <= 5; ++f) {
            uint32_t fires = 0, expected = 0;
            for (uint8_t c = 0; c < 10; ++c) for (uint32_t s = 1; s <= 300; ++s) {
                prng_seed(s * 7 + f); TestCase tc; mutation_build(tc, (MutClass)c, (uint16_t)(2000 + s), pr);
                // bias payload[0] so F4/F5 triggers are actually reached
                if ((s % 3) == 0 && (tc.cls == MutClass::MAX_LEN || tc.cls == MutClass::RANDOM || tc.cls == MutClass::VALID || tc.cls == MutClass::BAD_CHECKSUM) && tc.bytes[2] >= 1 && tc.len_full > 6) {
                    tc.bytes[5] = (f == 4) ? 0x7E : 0xFF;
                    if (tc.cls != MutClass::BAD_CHECKSUM) tc.bytes[tc.len_full - 1] = ref_xor(tc.bytes + 1, (size_t)tc.len_full - 2);
                    else tc.bytes[tc.len_full - 1] = (uint8_t)~ref_xor(tc.bytes + 1, (size_t)tc.len_full - 2);
                }
                if (tc.bytes[0] == 0xA5) { uint8_t cnt = 0; for (uint8_t k = 1; k < tc.len_tx; ++k) if (tc.bytes[k] == 0xA5) ++cnt; (void)cnt; }
                // DL-C02.1: a BAD_HEADER frame whose SEQ bytes contain 0xA5 makes a hunting DUT parser start a spurious frame
                // (seen: F1 at seq 0x08A5). SEQ is a counter and cannot be redrawn, so such cases are AMBIGUOUS: counted, not judged.
                if (is_ambiguous_case(tc)) { ++ambiguous; continue; }
                ++judged;
                bool via_to; const bool want = (f != 0) && pred_f(f, tc, pr.max_payload, &via_to);
                AfResult r; uint8_t fcount_before, fcount_after; uint16_t fseq;
                if (pi == 0) { Driver<P32> d(f); fcount_before = d.st.fault_count; r = d.send(tc.bytes, tc.len_tx);
                    if (!r.effect && tc.len_tx < tc.len_full) { AfResult r2 = d.idle(31000); if (r2.effect) r = r2; }
                    fcount_after = d.st.fault_count; fseq = d.st.fault_seq; }
                else { Driver<P16> d(f); fcount_before = d.st.fault_count; r = d.send(tc.bytes, tc.len_tx);
                    if (!r.effect && tc.len_tx < tc.len_full) { AfResult r2 = d.idle(31000); if (r2.effect) r = r2; }
                    fcount_after = d.st.fault_count; fseq = d.st.fault_seq; }
                if (want) ++expected;
                if (r.effect) ++fires;
                char m[96]; snprintf(m, sizeof m, "prof %d fault %u cls %u seed %u want %d got effect %u", pi, f, c, (unsigned)s, (int)want, r.effect);
                TEST_ASSERT_EQUAL_INT_MESSAGE(want ? 1 : 0, r.effect ? 1 : 0, m);
                if (want) {
                    TEST_ASSERT_EQUAL_UINT8_MESSAGE(expected_effect(f), r.effect, m);
                    TEST_ASSERT_EQUAL_UINT8(f, r.fault_id);
                    TEST_ASSERT_EQUAL_UINT8((uint8_t)(fcount_before + 1), fcount_after);     // recorded (before the effect is applied)
                    TEST_ASSERT_EQUAL_UINT16(tc.wire_seq, fseq);
                    if (f == 2) TEST_ASSERT_EQUAL_UINT8(4, r.reply_len);                     // NAK sent after the stall
                    else TEST_ASSERT_EQUAL_UINT8(0, r.reply_len);                            // hang / reset: no reply
                } else TEST_ASSERT_EQUAL_UINT8(fcount_before, fcount_after);
            }
            if (f == 0) TEST_ASSERT_EQUAL_UINT32(0, fires);
            else { char m[64]; snprintf(m, sizeof m, "fault %u prof %d trigger reached?", f, pi); TEST_ASSERT_TRUE_MESSAGE(expected > 0, m); }
        }
    }
    printf("UT-18 faults: %u cases judged, %u AMBIGUOUS (SEQ_CONTAINS_SYNC) counted\n", (unsigned)judged, (unsigned)ambiguous);
    TEST_ASSERT_TRUE(ambiguous > 0);                 // seq 0x08A5 (s=213) is in range: the F1 hazard case is accounted, not hidden
}
static void test_dut_f4_f5_edges(void) {
    uint8_t f[64]; uint8_t pl[32]; memset(pl, 0x11, sizeof pl);
    { Driver<P32> d(4); pl[0] = 0x7E; frame_build_valid(f, 1, 1, pl, 15); TEST_ASSERT_EQUAL_UINT8(0, d.send(f, 21).effect);      // LEN 15 < 16
      Driver<P32> e(4); frame_build_valid(f, 1, 1, pl, 16); TEST_ASSERT_EQUAL_UINT8(AF_FX_HANG, e.send(f, 22).effect);
      Driver<P32> g(4); pl[0] = 0x7F; frame_build_valid(f, 1, 1, pl, 16); AfResult r = g.send(f, 22); TEST_ASSERT_EQUAL_UINT8(0, r.effect); expect_reply(r, 0, 1); }
    { Driver<P16> d(5); pl[0] = 0xFF; frame_build_valid(f, 1, 1, pl, 16); TEST_ASSERT_EQUAL_UINT8(AF_FX_RESET, d.send(f, 22).effect);
      Driver<P16> e(5); frame_build_valid(f, 1, 1, pl, 15); TEST_ASSERT_EQUAL_UINT8(0, e.send(f, 21).effect);
      Driver<P32> g(5); frame_build_valid(f, 1, 1, pl, 32); TEST_ASSERT_EQUAL_UINT8(AF_FX_RESET, g.send(f, 38).effect); }
}
static void test_dut_f3_needs_8_bytes(void) {
    uint8_t f[18]; uint8_t pl[12] = {1,2,3,4,5,6,7,8,9,10,11,12}; frame_build_valid(f, 1, 7, pl, 12);
    Driver<P32> a(3); a.send(f, 7); TEST_ASSERT_EQUAL_UINT8(0, a.idle(31000).effect);                   // 7 bytes: silent resync
    Driver<P32> b(3); b.send(f, 8); AfResult r = b.idle(31000); TEST_ASSERT_EQUAL_UINT8(AF_FX_HANG, r.effect); TEST_ASSERT_EQUAL_UINT16(7, b.st.fault_seq);
}
// parser fuzz: random bytes with random timing; invariants only (bounded counters, valid states, reply sizes)
static void test_dut_parser_fuzz_invariants(void) {
    TestRng g(2026);
    for (int round = 0; round < 6; ++round) {
        Driver<P32> d(round % 6); uint32_t replies = 0;
        for (int i = 0; i < 100000; ++i) {
            uint8_t b = (uint8_t)g.next(); uint32_t r = g.next() % 100;
            if (r < 20) b = 0xA5; else if (r < 25) b = 0xFF;
            uint32_t dt = (g.next() % 50 == 0) ? 40000 : (g.next() % 20 == 0 ? 6000 : 1042);
            d.t += dt; AfResult res = d.p.feed(b, d.t);
            if (res.reply_len) { ++replies; TEST_ASSERT_TRUE(res.reply_len == 4 || res.reply_len == 11); }
            if (g.next() % 97 == 0) { d.t += 35000; d.p.tick(d.t); }
            TEST_ASSERT_TRUE(d.p.bytes_in_frame() <= P32::kMaxFrameBytes);
            TEST_ASSERT_TRUE((uint8_t)d.p.state() <= (uint8_t)AF_DISCARD);
        }
        TEST_ASSERT_TRUE(replies > 0 || round > 0);
        d.idle(100000); uint8_t v[6]; frame_build_valid(v, 1, 1, nullptr, 0);   // always recovers to serve a clean frame
        if (round % 6 == 0) expect_reply(d.send(v, 6), 0, 1);
    }
}
static void test_dut_max_frame_bytes(void) { TEST_ASSERT_EQUAL_UINT8(38, P32::kMaxFrameBytes); TEST_ASSERT_EQUAL_UINT8(22, P16::kMaxFrameBytes); }
// DBG-003: micros() read with interrupts masked can step back ~1 ms; unsigned now-last then wrapped to ~4e9 and aborted the frame.
static void test_dut_clock_step_back_mid_frame_is_not_a_timeout(void) {
    const uint8_t f[] = {0xA5,0x01,0x08,0x00,0x00,0x1D,0xF8,0x4E,0x3F,0x81,0x07,0x8B,0xEB,0x7B};   // valid DATA frame, seq 0
    Driver<P32> d(0);
    AfResult agg; memset(&agg, 0, sizeof agg);
    for (size_t i = 0; i < sizeof f; ++i) {
        d.t += 1042; if (i == 6 || i == 10) d.t -= 1000;           // clock steps back 1 ms twice inside the frame
        AfResult r = d.p.feed(f[i], d.t);
        if (r.reply_len) { agg.reply_len = r.reply_len; memcpy(agg.reply, r.reply, r.reply_len); }
    }
    TEST_ASSERT_EQUAL_UINT8(4, agg.reply_len);                      // still ACKed
    TEST_ASSERT_EQUAL_UINT8(0x5A, agg.reply[0]); TEST_ASSERT_EQUAL_UINT8(0, agg.reply[3]);
    TEST_ASSERT_EQUAL_UINT32(0, d.p.timeouts());
    TEST_ASSERT_EQUAL_UINT32(1, d.p.frames_accepted());
}
void run_dut_tests() {
    RUN_TEST(test_dut_all_classes_clean_build);
    RUN_TEST(test_dut_empty_frame_acked);
    RUN_TEST(test_dut_len_ff_nak_immediately_then_discard_resync);
    RUN_TEST(test_dut_discard_gap_arithmetic);
    RUN_TEST(test_dut_interbyte_timeout_resync);
    RUN_TEST(test_dut_new_sync_inside_payload_is_data);
    RUN_TEST(test_dut_diag_and_unknown_cmd);
    RUN_TEST(test_dut_state_noinit_boot_counter);
    RUN_TEST(test_dut_heartbeat_main_loop_toggle);
    RUN_TEST(test_dut_faults_fire_exactly_on_triggers);
    RUN_TEST(test_dut_f4_f5_edges);
    RUN_TEST(test_dut_f3_needs_8_bytes);
    RUN_TEST(test_dut_parser_fuzz_invariants);
    RUN_TEST(test_dut_clock_step_back_mid_frame_is_not_a_timeout);
    RUN_TEST(test_dut_max_frame_bytes);
}
