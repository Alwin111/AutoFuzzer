#include "test_common.h"
// UT-01 (C++ side). Independent reference: textbook xorshift32 re-implemented here.
static uint32_t ref_step(uint32_t x) { x ^= x << 13; x ^= x >> 17; x ^= x << 5; return x; }

static void test_prng_matches_reference_10000(void) {
    const uint32_t seeds[] = { 1u, 0xC0DEC0DEu, 0xFFFFFFFFu };
    for (uint8_t k = 0; k < 3; ++k) {
        TEST_ASSERT_TRUE(prng_seed(seeds[k]));
        uint32_t r = seeds[k];
        for (int i = 0; i < 10000; ++i) { r = ref_step(r); TEST_ASSERT_EQUAL_HEX32(r, prng_next()); }
        TEST_ASSERT_EQUAL_HEX32(r, prng_state());
    }
}
static void test_prng_known_first_value(void) {   // seed 1: 1<<13 ^ ... = 270369 (hand computed in the Python vectors too)
    prng_seed(1);
    TEST_ASSERT_EQUAL_UINT32(270369u, prng_next());
}
static void test_prng_seed0_rejected_no_remap(void) {
    prng_seed(7);
    uint32_t before = prng_state();
    TEST_ASSERT_FALSE(prng_seed(0));
    TEST_ASSERT_EQUAL_HEX32(before, prng_state());     // state unchanged, never remapped to 0xC0DEC0DE
    prng_set_state(0);
    TEST_ASSERT_EQUAL_HEX32(before, prng_state());     // zero state impossible
}
static void test_prng_state_never_zero(void) {
    prng_seed(0xFFFFFFFFu);
    for (int i = 0; i < 200000; ++i) TEST_ASSERT_NOT_EQUAL(0u, prng_next());
}
static void test_prng_range_bounds_and_zero(void) {
    prng_seed(5);
    uint32_t st = prng_state();
    TEST_ASSERT_EQUAL_UINT32(0, prng_range(0));
    TEST_ASSERT_EQUAL_HEX32(st, prng_state());          // n==0 draws nothing
    for (uint32_t n = 1; n < 300; ++n) for (int i = 0; i < 50; ++i) TEST_ASSERT_TRUE(prng_range(n) < n);
}
static void test_prng_range_reject_v2_formula(void) {
    prng_set_version(PrngVersion::V2_REJECT);
    TEST_ASSERT_EQUAL_STRING("xorshift32-reject-v2", prng_version_name());
    // r = 0xC0000000: limit = 0xFFFFFFFF - 0x3FFFFFFF = 0xC0000000 -> values >= limit are redrawn
    prng_seed(1);
    for (int i = 0; i < 2000; ++i) {
        uint32_t s = prng_state();
        uint32_t x = ref_step(s), draws = 1;
        const uint32_t r = 0xC0000000u, limit = 0xFFFFFFFFu - (0xFFFFFFFFu % r);
        while (x >= limit) { x = ref_step(x); ++draws; }
        TEST_ASSERT_EQUAL_UINT32(x % r, prng_range(r));
        (void)draws;
    }
}
static void test_prng_range_modulo_v1_separate(void) {
    prng_set_version(PrngVersion::V1_MODULO);
    TEST_ASSERT_EQUAL_STRING("xorshift32-modulo-v1", prng_version_name());
    prng_seed(1);
    uint32_t x = ref_step(1);
    TEST_ASSERT_EQUAL_UINT32(x % 10, prng_range(10));
    prng_set_version(PrngVersion::V2_REJECT);
}
static void test_prng_byte_is_low8(void) {
    prng_seed(1); uint32_t x = ref_step(1);
    TEST_ASSERT_EQUAL_UINT8(x & 0xFF, prng_byte());
}
void run_prng_tests() {
    RUN_TEST(test_prng_matches_reference_10000);
    RUN_TEST(test_prng_known_first_value);
    RUN_TEST(test_prng_seed0_rejected_no_remap);
    RUN_TEST(test_prng_state_never_zero);
    RUN_TEST(test_prng_range_bounds_and_zero);
    RUN_TEST(test_prng_range_reject_v2_formula);
    RUN_TEST(test_prng_range_modulo_v1_separate);
    RUN_TEST(test_prng_byte_is_low8);
}
