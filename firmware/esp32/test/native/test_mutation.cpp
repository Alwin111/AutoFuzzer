#include "test_common.h"

static const Profile& P(const char* id) { const Profile* p = profile_get(id); TEST_ASSERT_NOT_NULL(p); return *p; }

// UT-02: 10 classes x 1000 seeds x both profiles; independent XOR recomputation + size/shape invariants.
static void test_mutation_all_classes_invariants(void) {
    const char* ids[2] = { "uno_uart", "uno_i2c" };
    for (int pi = 0; pi < 2; ++pi) {
        const Profile& p = P(ids[pi]);
        for (uint8_t c = 0; c < AF_NUM_CLASSES; ++c) {
            for (uint32_t s = 1; s <= 1000; ++s) {
                prng_seed(s);
                TestCase tc; memset(&tc, 0, sizeof tc);
                uint16_t seq = (uint16_t)(s * 257u);
                TEST_ASSERT_TRUE(mutation_build(tc, (MutClass)c, seq, p));
                TEST_ASSERT_TRUE(tc.len_full >= 6 && tc.len_full <= 64);
                TEST_ASSERT_TRUE(tc.len_tx <= tc.len_full);
                const uint8_t* b = tc.bytes;
                const uint8_t declared = b[2];
                MutClass cls = (MutClass)c;
                if (cls != MutClass::BAD_HEADER) TEST_ASSERT_EQUAL_HEX8(0xA5, b[0]);
                TEST_ASSERT_EQUAL_HEX8(0x01, b[1]);
                TEST_ASSERT_EQUAL_UINT16(tc.wire_seq, (uint16_t)(b[3] | (b[4] << 8)));
                TEST_ASSERT_EQUAL_UINT16(seq, tc.seq);
                uint8_t x = ref_xor(b + 1, (size_t)tc.len_full - 2);       // CMD..last payload byte
                if (cls == MutClass::BAD_CHECKSUM) TEST_ASSERT_EQUAL_HEX8((uint8_t)~x, b[tc.len_full - 1]);
                else TEST_ASSERT_EQUAL_HEX8(x, b[tc.len_full - 1]);
                if (cls != MutClass::BAD_LEN) TEST_ASSERT_EQUAL_UINT(declared + 6u, tc.len_full);
                switch (cls) {
                    case MutClass::VALID:      TEST_ASSERT_EQUAL_UINT8(14, tc.len_full); break;
                    case MutClass::EMPTY:      TEST_ASSERT_EQUAL_UINT8(6, tc.len_full); break;
                    case MutClass::MAX_LEN:    TEST_ASSERT_EQUAL_UINT8(p.max_payload + 6, tc.len_full); break;
                    case MutClass::OVERLENGTH: TEST_ASSERT_EQUAL_UINT8(p.overlength_len + 6, tc.len_full); TEST_ASSERT_TRUE(declared > p.max_payload); break;
                    case MutClass::TRUNCATED:  TEST_ASSERT_EQUAL_UINT8(18, tc.len_full); TEST_ASSERT_EQUAL_UINT8(9, tc.len_tx); break;
                    case MutClass::RANDOM:     TEST_ASSERT_TRUE(declared >= 1 && declared <= p.max_payload); break;
                    case MutClass::BAD_LEN:    TEST_ASSERT_EQUAL_HEX8(0xFF, declared); TEST_ASSERT_EQUAL_UINT8(14, tc.len_full); break;
                    case MutClass::SEQ_JUMP: {
                        uint16_t off = (uint16_t)(tc.wire_seq - seq);
                        TEST_ASSERT_TRUE(off >= 0x0100 && off <= 0xFFFF - 0 && off != 0);
                        break; }
                    case MutClass::BAD_HEADER: TEST_ASSERT_TRUE(b[0] != 0xA5 && b[0] != 0); break;
                    default: break;
                }
                if (cls != MutClass::TRUNCATED) TEST_ASSERT_EQUAL_UINT8(tc.len_full, tc.len_tx);
                TEST_ASSERT_EQUAL_UINT8((uint8_t)frame_expected(cls), (uint8_t)tc.expect);
                TEST_ASSERT_EQUAL_HEX32(s == 0 ? 0 : s, tc.prng_before);
                TEST_ASSERT_EQUAL_HEX32(prng_state(), tc.prng_after);
                for (uint8_t i = tc.len_full; i < 64; ++i) TEST_ASSERT_EQUAL_HEX8(0, tc.bytes[i]);
            }
        }
    }
}
// UT-04: no stray 0xA5 in BAD_HEADER / TRUNCATED. Scan excludes SYNC position and the two SEQ bytes (counter, cannot be
// redrawn). DL-C02.1: BAD_HEADER cases whose SEQ_L/SEQ_H is 0xA5 are AMBIGUOUS/SEQ_CONTAINS_SYNC; they are COUNTED here,
// cross-checked against an independent byte scan and the oracle, and the count must be non-zero and ~1/128 of cases.
static void test_mutation_no_stray_a5_100k(void) {
    const Profile& p = P("uno_uart");
    uint32_t viol = 0, amb_bad_header = 0, amb_truncated = 0, bad_header_n = 0, oracle_amb = 0; uint32_t seed = 1;
    for (int cls = 0; cls < 2; ++cls) {
        MutClass c = cls ? MutClass::TRUNCATED : MutClass::BAD_HEADER;
        for (int i = 0; i < 100000; ++i, ++seed) {
            prng_seed(seed); TestCase tc;
            mutation_build(tc, c, (uint16_t)i, p);
            if (c == MutClass::BAD_HEADER && tc.bytes[0] == 0xA5) ++viol;
            for (uint8_t k = 1; k < tc.len_tx; ++k) if (k != 3 && k != 4 && tc.bytes[k] == 0xA5) ++viol;
            if (c == MutClass::BAD_HEADER && tc.bytes[tc.len_full - 1] == 0xA5) ++viol;    // XOR byte too
            const bool seq_a5 = tc.bytes[3] == 0xA5 || tc.bytes[4] == 0xA5;                // independent of core code
            if (c == MutClass::BAD_HEADER) { ++bad_header_n; if (seq_a5) ++amb_bad_header; }
            else if (seq_a5) ++amb_truncated;
            const bool is_amb = oracle_classify_detail(tc, Reply{false, 0, 0, 0, MatchKind::NONE}, true, true, BadLenContract::NAK) == OutcomeDetail::AMBIGUOUS;
            if (is_amb) ++oracle_amb;
            TEST_ASSERT_EQUAL_INT(c == MutClass::BAD_HEADER && seq_a5 ? 1 : 0, is_amb ? 1 : 0);
        }
    }
    TEST_ASSERT_EQUAL_UINT32(0, viol);
    TEST_ASSERT_EQUAL_UINT32(oracle_amb, amb_bad_header);                  // every ambiguous BAD_HEADER case is classified, none lost
    TEST_ASSERT_TRUE(amb_bad_header > 0);
    TEST_ASSERT_TRUE(amb_bad_header * 200u > bad_header_n && amb_bad_header * 80u < bad_header_n);   // ~ 2/256 = 1/128
    printf("UT-04: BAD_HEADER cases %u, ambiguous SEQ_CONTAINS_SYNC %u; TRUNCATED with SEQ 0xA5 (not ambiguous) %u\n",
           (unsigned)bad_header_n, (unsigned)amb_bad_header, (unsigned)amb_truncated);
}
static void test_mutation_fails_closed(void) {
    TestCase tc; prng_seed(3); uint32_t st = prng_state();
    TEST_ASSERT_FALSE(mutation_build(tc, MutClass::COUNT, 0, P("uno_uart")));
    TEST_ASSERT_EQUAL_UINT8(0, tc.len_tx); TEST_ASSERT_EQUAL_UINT8(0, tc.len_full);
    TEST_ASSERT_EQUAL_HEX32(st, prng_state());                                   // no draws on rejection
    Profile bad = P("uno_uart"); bad.overlength_len = 100;
    TEST_ASSERT_FALSE(mutation_build(tc, MutClass::VALID, 0, bad));
    bad = P("uno_uart"); bad.max_payload = 0; TEST_ASSERT_FALSE(mutation_build(tc, MutClass::VALID, 0, bad));
    bad = P("uno_uart"); bad.overlength_len = bad.max_payload; TEST_ASSERT_FALSE(mutation_build(tc, MutClass::OVERLENGTH, 0, bad));
}
static void test_mutation_deterministic_repeat(void) {
    TestCase a, b;
    for (uint8_t c = 0; c < AF_NUM_CLASSES; ++c) {
        prng_seed(0xC0DEC0DEu); mutation_build(a, (MutClass)c, 9, P("uno_uart"));
        prng_seed(0xC0DEC0DEu); mutation_build(b, (MutClass)c, 9, P("uno_uart"));
        TEST_ASSERT_EQUAL_MEMORY(a.bytes, b.bytes, 64); TEST_ASSERT_EQUAL_HEX32(a.prng_after, b.prng_after);
    }
}
static void test_seq_wraparound_and_i2c_frame_limit(void) {
    prng_seed(11); TestCase tc;
    mutation_build(tc, MutClass::VALID, 0xFFFF, P("uno_i2c"));
    TEST_ASSERT_EQUAL_HEX8(0xFF, tc.bytes[3]); TEST_ASSERT_EQUAL_HEX8(0xFF, tc.bytes[4]);
    prng_seed(11); mutation_build(tc, MutClass::OVERLENGTH, 0, P("uno_i2c"));
    TEST_ASSERT_EQUAL_UINT8(30, tc.len_full);                 // D-18: <= 32 B Wire buffer
    prng_seed(11); mutation_build(tc, MutClass::OVERLENGTH, 0, P("uno_uart"));
    TEST_ASSERT_EQUAL_UINT8(51, tc.len_full);
    prng_seed(11); mutation_build(tc, MutClass::MAX_LEN, 0, P("uno_uart"));
    TEST_ASSERT_EQUAL_UINT8(38, tc.len_full);
}
void run_mutation_tests() {
    RUN_TEST(test_mutation_all_classes_invariants);
    RUN_TEST(test_mutation_no_stray_a5_100k);
    RUN_TEST(test_mutation_fails_closed);
    RUN_TEST(test_mutation_deterministic_repeat);
    RUN_TEST(test_seq_wraparound_and_i2c_frame_limit);
}
