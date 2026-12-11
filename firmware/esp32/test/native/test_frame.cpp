#include "test_common.h"

static void test_frame_xor_cases_hand_computed(void) {
    const uint8_t f1[] = { 0xA5, 0x01, 0x00, 0x00, 0x00 };
    TEST_ASSERT_EQUAL_HEX8(0x01, frame_xor(f1, 5));
    const uint8_t f2[] = { 0xA5, 0x02, 0x00, 0x34, 0x12 };
    TEST_ASSERT_EQUAL_HEX8(0x02 ^ 0x34 ^ 0x12, frame_xor(f2, 5));
    const uint8_t f3[] = { 0xA5, 0x01, 0x01, 0xA5, 0xA5, 0xA5 };      // SYNC excluded, A5s inside count
    TEST_ASSERT_EQUAL_HEX8(0x01 ^ 0x01 ^ 0xA5 ^ 0xA5 ^ 0xA5, frame_xor(f3, 6));
}
static void test_frame_xor_bounds(void) {
    uint8_t big[80] = {0};
    TEST_ASSERT_EQUAL_HEX8(0, frame_xor(nullptr, 5));
    TEST_ASSERT_EQUAL_HEX8(0, frame_xor(big, 0));
    TEST_ASSERT_EQUAL_HEX8(0, frame_xor(big, 64));      // n > 63 rejected before any read
    TEST_ASSERT_EQUAL_HEX8(0, frame_xor(big, 255));
}
static void test_frame_build_valid_layout_and_sizes(void) {
    uint8_t out[64]; uint8_t p[8] = {1,2,3,4,5,6,7,8};
    TEST_ASSERT_EQUAL_UINT(14, frame_build_valid(out, 1, 0x1234, p, 8));
    TEST_ASSERT_EQUAL_HEX8(0xA5, out[0]); TEST_ASSERT_EQUAL_HEX8(1, out[1]); TEST_ASSERT_EQUAL_HEX8(8, out[2]);
    TEST_ASSERT_EQUAL_HEX8(0x34, out[3]); TEST_ASSERT_EQUAL_HEX8(0x12, out[4]);     // little endian SEQ
    TEST_ASSERT_EQUAL_HEX8(ref_xor(out + 1, 12), out[13]);
    TEST_ASSERT_EQUAL_UINT(6, frame_build_valid(out, 1, 0, nullptr, 0));            // EMPTY = 6 bytes
}
static void test_frame_build_rejects_oversize_before_access(void) {
    uint8_t guard[70]; memset(guard, 0x77, sizeof guard);
    uint8_t pl[64] = {0};
    TEST_ASSERT_EQUAL_UINT(0, frame_build_valid(guard, 1, 0, pl, 59));              // 59+6 = 65 > 64
    TEST_ASSERT_EQUAL_UINT(0, frame_build_valid(guard, 1, 0, pl, 255));
    for (size_t i = 0; i < sizeof guard; ++i) TEST_ASSERT_EQUAL_HEX8(0x77, guard[i]);   // untouched
    TEST_ASSERT_EQUAL_UINT(64, frame_build_valid(guard, 1, 0, pl, 58));             // exact fit
    TEST_ASSERT_EQUAL_UINT(0, frame_build_valid_n(guard, 10, 1, 0, pl, 8));         // out_cap too small
    TEST_ASSERT_EQUAL_UINT(0, frame_build_valid(nullptr, 1, 0, pl, 1));
    TEST_ASSERT_EQUAL_UINT(0, frame_build_valid(guard, 1, 0, nullptr, 1));
}
static void test_frame_expected_table_ut03(void) {   // table 9.6.1
    const Expect t[10] = { Expect::ACK, Expect::ACK, Expect::ACK, Expect::NAK_LEN, Expect::NAK_CHECKSUM,
                           Expect::NONE, Expect::ACK, Expect::NONE, Expect::NAK_LEN, Expect::ACK };
    for (uint8_t i = 0; i < 10; ++i) TEST_ASSERT_EQUAL_UINT8((uint8_t)t[i], (uint8_t)frame_expected((MutClass)i));
    TEST_ASSERT_TRUE(MutClass::BAD_CRC == MutClass::BAD_CHECKSUM);       // compat alias
    TEST_ASSERT_FALSE(frame_expected_valid(MutClass::COUNT));
}
static void test_parse_reply_clean_and_16bit_seq(void) {
    Reply r; const uint8_t b[] = { 0x5A, 0x34, 0x12, 0x03 };
    TEST_ASSERT_TRUE(frame_parse_reply(b, 4, r));
    TEST_ASSERT_EQUAL_UINT16(0x1234, r.seq); TEST_ASSERT_EQUAL_UINT8(3, r.status);
    const uint8_t hi[] = { 0x5A, 0xFF, 0xFF, 0x00 };
    TEST_ASSERT_TRUE(frame_parse_reply(hi, 4, r)); TEST_ASSERT_EQUAL_UINT16(0xFFFF, r.seq);
}
static void test_parse_reply_malformed(void) {
    Reply r; const uint8_t b[] = { 0x5A, 0, 0, 0, 0 };
    TEST_ASSERT_FALSE(frame_parse_reply(b, 3, r)); TEST_ASSERT_TRUE(r.match == MatchKind::MALFORMED);
    TEST_ASSERT_FALSE(frame_parse_reply(b, 5, r));
    const uint8_t bad[] = { 0x5B, 0, 0, 0 };
    TEST_ASSERT_FALSE(frame_parse_reply(bad, 4, r));
    TEST_ASSERT_FALSE(frame_parse_reply(nullptr, 4, r));
    TEST_ASSERT_FALSE(frame_parse_reply(b, 0, r));
}
static void test_parse_diag(void) {
    uint8_t d[11] = { 0x5B, 7, 0, 0, 0x02, 0x01, 1, 3, 0x02, 0x01, 0 };
    d[10] = ref_xor(d + 1, 9);
    Diag g; TEST_ASSERT_TRUE(frame_parse_diag(d, 11, g));
    TEST_ASSERT_EQUAL_UINT16(0x0102, g.boot); TEST_ASSERT_EQUAL_UINT8(1, g.flags);
    TEST_ASSERT_EQUAL_UINT8(3, g.fault_count); TEST_ASSERT_EQUAL_UINT16(0x0102, g.fault_seq);
    d[10] ^= 1; TEST_ASSERT_FALSE(frame_parse_diag(d, 11, g)); TEST_ASSERT_FALSE(g.valid);
    d[10] ^= 1; TEST_ASSERT_FALSE(frame_parse_diag(d, 10, g)); TEST_ASSERT_FALSE(frame_parse_diag(d, 12, g));
    d[0] = 0x5A; TEST_ASSERT_FALSE(frame_parse_diag(d, 11, g));
}
static ReplyAssembler::Kind feed_all(ReplyAssembler& a, const uint8_t* b, size_t n, uint64_t& t, Reply& r, Diag& d, int* nrep, int* ndiag, int* nbad) {
    ReplyAssembler::Kind last = ReplyAssembler::NONE;
    for (size_t i = 0; i < n; ++i) {
        t += 1000;
        ReplyAssembler::Kind k = reply_asm_feed(a, b[i], t, r, d);
        if (k == ReplyAssembler::REPLY) ++*nrep; else if (k == ReplyAssembler::DIAG) ++*ndiag; else if (k == ReplyAssembler::MALFORMED_DIAG) ++*nbad;
        if (k != ReplyAssembler::NONE) last = k;
    }
    return last;
}
static void test_assembler_split_noisy_truncated_duplicate(void) {
    ReplyAssembler a; reply_asm_init(a); Reply r; Diag d; uint64_t t = 0; int nr = 0, nd = 0, nb = 0;
    const uint8_t noisy[] = { 0x00, 0x13, 0x5A, 0x01, 0x00, 0x00, 0xEE, 0x5A, 0x02, 0x00, 0x03 };
    feed_all(a, noisy, sizeof noisy, t, r, d, &nr, &nd, &nb);
    TEST_ASSERT_EQUAL_INT(2, nr); TEST_ASSERT_EQUAL_UINT32(3, a.discarded_bytes);   // 00 13 + EE
    TEST_ASSERT_EQUAL_UINT16(2, r.seq); TEST_ASSERT_EQUAL_UINT8(3, r.status);
    // split across idle gap shorter than 20 ms still assembles
    nr = 0; const uint8_t p1[] = { 0x5A, 0x09 }, p2[] = { 0x00, 0x00 };
    feed_all(a, p1, 2, t, r, d, &nr, &nd, &nb); t += 10000; feed_all(a, p2, 2, t, r, d, &nr, &nd, &nb);
    TEST_ASSERT_EQUAL_INT(1, nr);
    // truncated then >20 ms idle: partial dropped, next reply is clean
    nr = 0; const uint8_t tr[] = { 0x5A, 0x01 };
    feed_all(a, tr, 2, t, r, d, &nr, &nd, &nb); t += 25000;
    const uint8_t ok[] = { 0x5A, 0x05, 0x00, 0x02 }; feed_all(a, ok, 4, t, r, d, &nr, &nd, &nb);
    TEST_ASSERT_EQUAL_INT(1, nr); TEST_ASSERT_EQUAL_UINT16(5, r.seq); TEST_ASSERT_EQUAL_UINT32(1, a.idle_resets);
    // duplicate back-to-back replies are both emitted (correlation labels DUPLICATE in the oracle layer)
    nr = 0; feed_all(a, ok, 4, t, r, d, &nr, &nd, &nb); feed_all(a, ok, 4, t, r, d, &nr, &nd, &nb);
    TEST_ASSERT_EQUAL_INT(2, nr);
    // DIAG good + bad XOR
    uint8_t dg[11] = { 0x5B, 1, 0, 0, 1, 0, 0, 0, 0, 0, 0 }; dg[10] = ref_xor(dg + 1, 9);
    nd = 0; nb = 0; feed_all(a, dg, 11, t, r, d, &nr, &nd, &nb); TEST_ASSERT_EQUAL_INT(1, nd);
    dg[10] ^= 4; feed_all(a, dg, 11, t, r, d, &nr, &nd, &nb); TEST_ASSERT_EQUAL_INT(1, nb);
}
static void test_assembler_fuzz_never_overflows(void) {   // malformed-stream fuzz, 300k random bytes, fixed seed
    ReplyAssembler a; reply_asm_init(a); Reply r; Diag d; TestRng g(99); uint64_t t = 0;
    for (int i = 0; i < 300000; ++i) {
        t += (g.next() % 8 == 0) ? 30000 : 500;
        uint8_t b = (uint8_t)g.next(); if (g.next() % 6 == 0) b = (g.next() & 1) ? 0x5A : 0x5B;
        reply_asm_feed(a, b, t, r, d);
        TEST_ASSERT_TRUE(a.n <= AF_DIAG_REPLY_LEN);
    }
}
static void test_build_reply_roundtrip(void) {
    uint8_t b[4]; Reply r;
    frame_build_reply(b, 0xBEEF, 2);
    TEST_ASSERT_TRUE(frame_parse_reply(b, 4, r)); TEST_ASSERT_EQUAL_UINT16(0xBEEF, r.seq);
    uint8_t q[8]; TEST_ASSERT_EQUAL_UINT(6, frame_build_diag_request(q, 0x0102));
    TEST_ASSERT_EQUAL_HEX8(2, q[1]); TEST_ASSERT_EQUAL_HEX8(0, q[2]);
}
void run_frame_tests() {
    RUN_TEST(test_frame_xor_cases_hand_computed);
    RUN_TEST(test_frame_xor_bounds);
    RUN_TEST(test_frame_build_valid_layout_and_sizes);
    RUN_TEST(test_frame_build_rejects_oversize_before_access);
    RUN_TEST(test_frame_expected_table_ut03);
    RUN_TEST(test_parse_reply_clean_and_16bit_seq);
    RUN_TEST(test_parse_reply_malformed);
    RUN_TEST(test_parse_diag);
    RUN_TEST(test_assembler_split_noisy_truncated_duplicate);
    RUN_TEST(test_assembler_fuzz_never_overflows);
    RUN_TEST(test_build_reply_roundtrip);
}
