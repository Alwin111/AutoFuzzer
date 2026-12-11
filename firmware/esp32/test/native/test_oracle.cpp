#include "test_common.h"

static TestCase make(MutClass c, uint16_t wire) { TestCase t; memset(&t, 0, sizeof t); t.cls = c; t.expect = frame_expected(c); t.seq = wire; t.wire_seq = wire; return t; }
static Reply rep(bool valid, uint8_t st, uint16_t seq, MatchKind m) { Reply r; r.valid = valid; r.status = st; r.seq = seq; r.t_rx_us = 0; r.match = m; return r; }

// UT-08 table-driven: 10 classes x {ACK, NAK2, NAK3, none, malformed}
static void test_oracle_matrix_ut08(void) {
    for (uint8_t c = 0; c < 10; ++c) {
        TestCase tc = make((MutClass)c, 77);
        const Expect e = tc.expect;
        const Reply rs[5] = { rep(true, 0, 77, MatchKind::MATCHED), rep(true, 2, 77, MatchKind::MATCHED), rep(true, 3, 77, MatchKind::MATCHED),
                              rep(false, 0, 0, MatchKind::NONE), rep(true, 0, 77, MatchKind::MALFORMED) };
        const uint8_t wantstatus[5] = { 0, 2, 3, 0xFF, 0xFF };
        for (int k = 0; k < 5; ++k) {
            OutcomeDetail want;
            if (e == Expect::NONE) want = (k == 3) ? OutcomeDetail::EXPECTED_SILENCE : OutcomeDetail::UNEXPECTED_REPLY;
            else if (k == 3) want = OutcomeDetail::SILENT_GAP;
            else if (k == 4) want = OutcomeDetail::UNEXPECTED_REPLY;
            else want = (wantstatus[k] == oracle_expect_status(e)) ? OutcomeDetail::CONFORMS : OutcomeDetail::WRONG_STATUS;
            char m[64]; snprintf(m, sizeof m, "cls %u reply %d", c, k);
            TEST_ASSERT_EQUAL_UINT8_MESSAGE((uint8_t)want, (uint8_t)oracle_classify_detail(tc, rs[k], k == 3, true, BadLenContract::NAK), m);
        }
    }
}
static void test_oracle_wrong_sequence_and_labels(void) {
    TestCase tc = make(MutClass::VALID, 10);
    TEST_ASSERT_EQUAL_UINT8((uint8_t)OutcomeDetail::WRONG_SEQUENCE, (uint8_t)oracle_classify_detail(tc, rep(true, 0, 11, MatchKind::MATCHED), false, true, BadLenContract::NAK));
    TEST_ASSERT_EQUAL_UINT8((uint8_t)OutcomeDetail::WRONG_SEQUENCE, (uint8_t)oracle_classify_detail(tc, rep(true, 0, 10, MatchKind::LATE), false, true, BadLenContract::NAK));
    TEST_ASSERT_EQUAL_UINT8((uint8_t)OutcomeDetail::WRONG_SEQUENCE, (uint8_t)oracle_classify_detail(tc, rep(true, 0, 10, MatchKind::DUPLICATE), false, true, BadLenContract::NAK));
    // wrong seq AND wrong status: sequence judged first (status belongs to another frame)
    TEST_ASSERT_EQUAL_UINT8((uint8_t)OutcomeDetail::WRONG_SEQUENCE, (uint8_t)oracle_classify_detail(tc, rep(true, 3, 99, MatchKind::MATCHED), false, true, BadLenContract::NAK));
    // freshly parsed reply (match NONE = not yet correlated) is compared by seq
    TEST_ASSERT_EQUAL_UINT8((uint8_t)OutcomeDetail::CONFORMS, (uint8_t)oracle_classify_detail(tc, rep(true, 0, 10, MatchKind::NONE), false, true, BadLenContract::NAK));
}
static void test_oracle_nc11_transport_fault_is_not_dut_event(void) {
    for (uint8_t c = 0; c < 10; ++c) {
        TestCase tc = make((MutClass)c, 1);
        OutcomeDetail d = oracle_classify_detail(tc, rep(false, 0, 0, MatchKind::NONE), true, false, BadLenContract::NAK);
        TEST_ASSERT_EQUAL_UINT8((uint8_t)OutcomeDetail::TRANSPORT_ERROR, (uint8_t)d);
        TEST_ASSERT_FALSE(oracle_detail_is_dut_event(d));
    }
    // expected silence (timeout) is not a failure
    TestCase t = make(MutClass::TRUNCATED, 1);
    OutcomeDetail d = oracle_classify_detail(t, rep(false, 0, 0, MatchKind::NONE), true, true, BadLenContract::NAK);
    TEST_ASSERT_FALSE(oracle_detail_is_dut_event(d));
    TEST_ASSERT_EQUAL_UINT8((uint8_t)Outcome::CONFORMS, (uint8_t)oracle_classify(t, rep(false, 0, 0, MatchKind::NONE), true));
}
static void test_oracle_nc12_bad_len_contract(void) {
    TestCase tc = make(MutClass::BAD_LEN, 5);
    Reply none = rep(false, 0, 0, MatchKind::NONE), nak = rep(true, 2, 5, MatchKind::MATCHED);
    TEST_ASSERT_EQUAL_UINT8((uint8_t)OutcomeDetail::SILENT_GAP, (uint8_t)oracle_classify_detail(tc, none, true, true, BadLenContract::NAK));
    TEST_ASSERT_EQUAL_UINT8((uint8_t)OutcomeDetail::EXPECTED_SILENCE, (uint8_t)oracle_classify_detail(tc, none, true, true, BadLenContract::SILENT));
    TEST_ASSERT_EQUAL_UINT8((uint8_t)OutcomeDetail::CONFORMS, (uint8_t)oracle_classify_detail(tc, nak, false, true, BadLenContract::NAK));
    TEST_ASSERT_EQUAL_UINT8((uint8_t)OutcomeDetail::UNEXPECTED_REPLY, (uint8_t)oracle_classify_detail(tc, nak, false, true, BadLenContract::SILENT));
}
static void test_oracle_five_value_form(void) {
    TestCase tc = make(MutClass::VALID, 3);
    TEST_ASSERT_EQUAL_UINT8((uint8_t)Outcome::CONFORMS, (uint8_t)oracle_classify(tc, rep(true, 0, 3, MatchKind::MATCHED), false));
    TEST_ASSERT_EQUAL_UINT8((uint8_t)Outcome::SILENT_GAP, (uint8_t)oracle_classify(tc, rep(false, 0, 0, MatchKind::NONE), true));
    TEST_ASSERT_EQUAL_UINT8((uint8_t)Outcome::UNEXPECTED_REPLY, (uint8_t)oracle_classify(tc, rep(true, 3, 3, MatchKind::MATCHED), false));
    // a rejected (unparsable) reply is a reply, not silence
    TEST_ASSERT_EQUAL_UINT8((uint8_t)Outcome::UNEXPECTED_REPLY, (uint8_t)oracle_classify(tc, rep(false, 0, 0, MatchKind::MALFORMED), false));
}
static void test_correlation_labels(void) {
    CorrelationState s; oracle_corr_init(s);
    oracle_corr_sent(s, 5);
    TEST_ASSERT_TRUE(oracle_correlate(s, rep(true, 0, 5, MatchKind::NONE)) == MatchKind::MATCHED);
    TEST_ASSERT_TRUE(oracle_correlate(s, rep(true, 0, 5, MatchKind::NONE)) == MatchKind::DUPLICATE);
    oracle_corr_sent(s, 6); oracle_corr_timeout(s); oracle_corr_sent(s, 7);
    TEST_ASSERT_TRUE(oracle_correlate(s, rep(true, 0, 6, MatchKind::NONE)) == MatchKind::LATE);      // never assigned to seq 7
    TEST_ASSERT_TRUE(oracle_correlate(s, rep(true, 0, 999, MatchKind::NONE)) == MatchKind::UNSOLICITED);
    TEST_ASSERT_TRUE(oracle_correlate(s, rep(false, 0, 0, MatchKind::NONE)) == MatchKind::MALFORMED);
    TEST_ASSERT_TRUE(oracle_correlate(s, rep(true, 0, 7, MatchKind::NONE)) == MatchKind::MATCHED);
    for (uint16_t i = 100; i < 140; ++i) { oracle_corr_sent(s, i); oracle_correlate(s, rep(true, 0, i, MatchKind::NONE)); }   // history stays bounded
    TEST_ASSERT_TRUE(oracle_correlate(s, rep(true, 0, 5, MatchKind::NONE)) == MatchKind::UNSOLICITED);   // aged out of the 16-entry ring
}
// UT-09 heartbeat evaluator
static void test_heartbeat_ut09(void) {
    heartbeat_run_start();
    TEST_ASSERT_FALSE(heartbeat_alive(1000000, 350));                   // no edge yet
    TEST_ASSERT_FALSE(heartbeat_loss(5000000, 350));                    // never seen -> no loss claim
    uint64_t t = 1000000;
    TEST_ASSERT_TRUE(heartbeat_edge(t));
    TEST_ASSERT_FALSE(heartbeat_edge(t + 500));                         // noise < 10 ms ignored
    TEST_ASSERT_FALSE(heartbeat_edge(t + 9999));
    TEST_ASSERT_EQUAL_UINT64(t, heartbeat_last_edge_us());
    for (int i = 1; i <= 10; ++i) { t += 100000; TEST_ASSERT_TRUE(heartbeat_edge(t)); TEST_ASSERT_TRUE(heartbeat_alive(t + 99000, 350)); }
    TEST_ASSERT_TRUE(heartbeat_alive(t + 349000, 350));  TEST_ASSERT_FALSE(heartbeat_loss(t + 349000, 350));
    TEST_ASSERT_TRUE(heartbeat_alive(t + 350000, 350));                 // boundary inclusive
    TEST_ASSERT_FALSE(heartbeat_alive(t + 351000, 350)); TEST_ASSERT_TRUE(heartbeat_loss(t + 351000, 350));
    TEST_ASSERT_TRUE(heartbeat_edge(t + 600000));                       // resume
    TEST_ASSERT_TRUE(heartbeat_alive(t + 600000 + 100000, 350)); TEST_ASSERT_FALSE(heartbeat_loss(t + 700000, 350));
    // slow 250 ms toggling is still alive at T_hb=350
    for (int i = 1; i <= 5; ++i) { uint64_t e = t + 600000 + 250000u * i; heartbeat_edge(e); TEST_ASSERT_TRUE(heartbeat_alive(e + 249000, 350)); }
}
static void test_heartbeat_overflow_invalidates_loss_nc09(void) {
    heartbeat_run_start(); heartbeat_edge(1000000);
    heartbeat_note_overflow(3);
    TEST_ASSERT_TRUE(heartbeat_overflowed()); TEST_ASSERT_EQUAL_UINT32(3, heartbeat_overflow_count());
    TEST_ASSERT_FALSE(heartbeat_loss(9000000, 350));                    // instrumentation invalid -> no DUT liveness claim
}
static void test_heartbeat_grace_after_reset(void) {
    heartbeat_run_start(); heartbeat_edge(1000000);
    heartbeat_grace_start(2000000);
    TEST_ASSERT_FALSE(heartbeat_alive(2000001, 350));                   // edge_seen cleared
    TEST_ASSERT_FALSE(heartbeat_loss(2000001 + 1999000, 350));          // inside 2 s grace: ignored
    TEST_ASSERT_TRUE(heartbeat_edge(2500000));
    TEST_ASSERT_TRUE(heartbeat_alive(2600000, 350));
    TEST_ASSERT_FALSE(heartbeat_loss(2600000, 350));
}
// DL-C02.1: BAD_HEADER with SEQ_L/SEQ_H == 0xA5 is AMBIGUOUS (reason SEQ_CONTAINS_SYNC), whatever the DUT did; other classes unaffected.
static void test_oracle_ambiguous_seq_contains_sync(void) {
    const uint16_t seqs[4] = { 0x08A5, 0xA508, 0xA5A5, 0x1234 };
    const Reply rs[5] = { rep(true, 0, 0, MatchKind::MATCHED), rep(false, 0, 0, MatchKind::NONE), rep(true, 2, 0, MatchKind::MATCHED),
                          rep(true, 0, 0, MatchKind::MALFORMED), rep(false, 0, 0, MatchKind::MALFORMED) };
    for (uint8_t c = 0; c < 10; ++c) for (int q = 0; q < 4; ++q) {
        TestCase tc = make((MutClass)c, seqs[q]);
        const bool amb = (MutClass)c == MutClass::BAD_HEADER && q < 3;
        TEST_ASSERT_EQUAL_UINT8(amb ? (uint8_t)AmbiguityReason::SEQ_CONTAINS_SYNC : (uint8_t)AmbiguityReason::NONE, (uint8_t)oracle_ambiguity_reason(tc));
        for (int k = 0; k < 5; ++k) {
            Reply r = rs[k]; if (r.valid) r.seq = tc.wire_seq;
            OutcomeDetail d = oracle_classify_detail(tc, r, !r.valid, true, BadLenContract::NAK);
            TEST_ASSERT_EQUAL_INT(amb ? 1 : 0, d == OutcomeDetail::AMBIGUOUS ? 1 : 0);
            // transport fault outranks ambiguity (NC-11)
            TEST_ASSERT_EQUAL_UINT8((uint8_t)OutcomeDetail::TRANSPORT_ERROR, (uint8_t)oracle_classify_detail(tc, r, true, false, BadLenContract::NAK));
        }
    }
    TEST_ASSERT_EQUAL_STRING("AMBIGUOUS", oracle_detail_name(OutcomeDetail::AMBIGUOUS));
    TEST_ASSERT_EQUAL_STRING("SEQ_CONTAINS_SYNC", oracle_ambiguity_name(AmbiguityReason::SEQ_CONTAINS_SYNC));
    TEST_ASSERT_FALSE(oracle_detail_is_dut_event(OutcomeDetail::AMBIGUOUS));
    TEST_ASSERT_EQUAL_UINT8((uint8_t)Outcome::CONFORMS, (uint8_t)oracle_detail_to_outcome(OutcomeDetail::AMBIGUOUS));
}
// DL-C02.3: valid=false && match==MALFORMED means bytes arrived but the parser rejected them: a reply, never silence.
static void test_oracle_malformed_invalid_reply_is_a_reply(void) {
    const Reply bad = rep(false, 0, 0, MatchKind::MALFORMED);
    for (uint8_t c = 0; c < 10; ++c) {
        TestCase tc = make((MutClass)c, 77);
        TEST_ASSERT_EQUAL_UINT8((uint8_t)OutcomeDetail::UNEXPECTED_REPLY, (uint8_t)oracle_classify_detail(tc, bad, false, true, BadLenContract::NAK));
    }
}
// DL-C02.2: reset pulse, 2 s grace ends with no new edge -> loss reported; edge during/after grace -> alive.
static void test_heartbeat_loss_after_reset_without_return(void) {
    heartbeat_run_start(); heartbeat_edge(1000000); heartbeat_grace_start(1200000);
    TEST_ASSERT_FALSE(heartbeat_loss(3199999, 350)); TEST_ASSERT_TRUE(heartbeat_in_grace(3199999));
    TEST_ASSERT_TRUE(heartbeat_loss(3200000, 350)); TEST_ASSERT_FALSE(heartbeat_in_grace(3200000));
    heartbeat_run_start(); heartbeat_grace_start(500000);        // reset before any edge ever seen: no claim
    TEST_ASSERT_FALSE(heartbeat_loss(9000000, 350));
}
static void test_diag_tracker(void) {
    DiagTracker t; oracle_diag_init(t);
    Diag d; d.valid = true; d.boot = 1; d.flags = 1; d.fault_count = 0; d.fault_seq = 0;
    TEST_ASSERT_EQUAL_UINT8((uint8_t)Outcome::CONFORMS, (uint8_t)oracle_diag_update(t, d));      // baseline
    d.fault_count = 2; d.fault_seq = 77;
    TEST_ASSERT_EQUAL_UINT8((uint8_t)Outcome::CONFORMS, (uint8_t)oracle_diag_update(t, d));
    TEST_ASSERT_EQUAL_UINT8(2, t.last_fault_delta); TEST_ASSERT_FALSE(t.reset_seen);
    d.boot = 2;
    TEST_ASSERT_EQUAL_UINT8((uint8_t)Outcome::RESET_DETECTED, (uint8_t)oracle_diag_update(t, d));
    TEST_ASSERT_TRUE(t.reset_seen);
    Diag bad; bad.valid = false; bad.boot = 99; bad.flags = 0; bad.fault_count = 0; bad.fault_seq = 0;
    for (int i = 0; i < 2; ++i) { oracle_diag_update(t, bad); TEST_ASSERT_FALSE(t.diag_unavailable); }
    oracle_diag_update(t, bad); TEST_ASSERT_TRUE(t.diag_unavailable);   // 3 consecutive invalid
    TEST_ASSERT_EQUAL_UINT16(2, t.boot);                                // invalid DIAG never changes baseline
    oracle_diag_update(t, d); TEST_ASSERT_FALSE(t.diag_unavailable);
}
void run_oracle_tests() {
    RUN_TEST(test_oracle_matrix_ut08);
    RUN_TEST(test_oracle_wrong_sequence_and_labels);
    RUN_TEST(test_oracle_nc11_transport_fault_is_not_dut_event);
    RUN_TEST(test_oracle_nc12_bad_len_contract);
    RUN_TEST(test_oracle_five_value_form);
    RUN_TEST(test_correlation_labels);
    RUN_TEST(test_heartbeat_ut09);
    RUN_TEST(test_heartbeat_overflow_invalidates_loss_nc09);
    RUN_TEST(test_heartbeat_grace_after_reset);
    RUN_TEST(test_oracle_ambiguous_seq_contains_sync);
    RUN_TEST(test_oracle_malformed_invalid_reply_is_a_reply);
    RUN_TEST(test_heartbeat_loss_after_reset_without_return);
    RUN_TEST(test_diag_tracker);
}
