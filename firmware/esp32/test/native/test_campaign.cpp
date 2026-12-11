#include "test_common.h"
#include <math.h>

static void test_phase_mapping_ut05(void) {
    struct { uint32_t t; Phase p; } c[] = {
        {0, Phase::BASELINE}, {4999, Phase::BASELINE}, {5000, Phase::BOUNDARY}, {9999, Phase::BOUNDARY},
        {10000, Phase::OVERLENGTH}, {14999, Phase::OVERLENGTH}, {15000, Phase::CHECKSUM}, {19999, Phase::CHECKSUM},
        {20000, Phase::MALFORMED}, {24999, Phase::MALFORMED}, {25000, Phase::RANDOM}, {29999, Phase::RANDOM},
        {30000, Phase::FREEFORM}, {299999, Phase::FREEFORM}, {0xFFFFFFFFu, Phase::FREEFORM} };
    for (size_t i = 0; i < sizeof c / sizeof c[0]; ++i) TEST_ASSERT_EQUAL_UINT8((uint8_t)c[i].p, (uint8_t)campaign_phase_d(c[i].t, 0));
    TEST_ASSERT_EQUAL_UINT8((uint8_t)Phase::FREEFORM, (uint8_t)campaign_phase_d(59999, 60000));
    TEST_ASSERT_EQUAL_UINT8((uint8_t)Phase::DONE, (uint8_t)campaign_phase_d(60000, 60000));
    TEST_ASSERT_EQUAL_UINT8((uint8_t)Phase::DONE, (uint8_t)campaign_phase_d(70000, 60000));
}
static void test_done_never_indexes_tables(void) {
    TEST_ASSERT_TRUE(campaign_start(5, 1000));
    TEST_ASSERT_EQUAL_UINT8((uint8_t)Phase::DONE, (uint8_t)campaign_phase(1000));
    uint32_t st = prng_state();
    TEST_ASSERT_TRUE(campaign_select(Phase::DONE) == MutClass::COUNT);
    TEST_ASSERT_TRUE(campaign_select((Phase)200) == MutClass::COUNT);
    TEST_ASSERT_EQUAL_HEX32(st, prng_state());
    TEST_ASSERT_EQUAL_UINT8(0, campaign_base_weight(Phase::DONE, MutClass::VALID));
    TEST_ASSERT_EQUAL_UINT8(0, campaign_base_weight(Phase::BASELINE, MutClass::COUNT));
    TestCase tc; TEST_ASSERT_FALSE(campaign_next_case(tc, 0, 5000, 0, *profile_get("uno_uart")));
}
static void test_campaign_start_rejects_seed0(void) {
    prng_seed(9); uint32_t st = prng_state();
    TEST_ASSERT_FALSE(campaign_start(0, 60000));
    TEST_ASSERT_EQUAL_HEX32(st, prng_state());
}
static void test_weight_rows_sum(void) {
    const uint16_t sum[7] = {100, 100, 100, 100, 100, 100, 102};   // FREEFORM row sums to 102 in the spec table (verified by hand)
    for (uint8_t p = 0; p < 7; ++p) TEST_ASSERT_EQUAL_UINT16(sum[p], campaign_weight_total((Phase)p));
}
static void test_pause_resume_clock(void) {
    CampaignClock c; clock_start(c, 1000);
    TEST_ASSERT_EQUAL_UINT32(500, clock_elapsed_ms(c, 1500));
    clock_pause(c, 1500); TEST_ASSERT_EQUAL_UINT32(500, clock_elapsed_ms(c, 9000));
    clock_pause(c, 2000);                                  // idempotent
    clock_resume(c, 10000); TEST_ASSERT_EQUAL_UINT32(500, clock_elapsed_ms(c, 10000));
    TEST_ASSERT_EQUAL_UINT32(1500, clock_elapsed_ms(c, 11000));
    clock_resume(c, 12000); TEST_ASSERT_EQUAL_UINT32(2500, clock_elapsed_ms(c, 12000));
}
// UT-06: chi-square of class draws vs weights; 100000 draws per phase; critical values for p=0.001, df=1..9.
static void test_class_distribution_chi_square(void) {
    const double crit[10] = {0, 10.828, 13.816, 16.266, 18.467, 20.515, 22.458, 24.322, 26.124, 27.877};
    for (uint8_t ph = 0; ph < 7; ++ph) {
        TEST_ASSERT_TRUE(campaign_start(1000u + ph, 0)); campaign_set_adaptive(false);
        uint32_t cnt[10] = {0}; const int N = 100000;
        for (int i = 0; i < N; ++i) { MutClass c = campaign_select((Phase)ph); TEST_ASSERT_TRUE((uint8_t)c < 10); ++cnt[(uint8_t)c]; }
        double chi = 0; int k = 0; const double tot = campaign_weight_total((Phase)ph);
        for (uint8_t c = 0; c < 10; ++c) {
            const double w = campaign_base_weight((Phase)ph, (MutClass)c);
            if (w == 0) { TEST_ASSERT_EQUAL_UINT32(0, cnt[c]); continue; }     // zero-weight classes never selected
            const double e = N * w / tot; chi += (cnt[c] - e) * (cnt[c] - e) / e; ++k;
        }
        char msg[64]; snprintf(msg, sizeof msg, "phase %u chi2=%.2f df=%d", ph, chi, k - 1);
        TEST_ASSERT_TRUE_MESSAGE(chi < crit[k - 1], msg);
    }
}
// UT-15: adaptive bounds over 1e6 synthetic updates.
static void test_adaptive_bounds_ut15(void) {
    TEST_ASSERT_TRUE(campaign_start(77, 0)); campaign_set_adaptive(true);
    TestRng g(5);
    for (uint8_t ph = 0; ph < 7; ++ph) {
        campaign_select((Phase)ph);                          // enters phase -> weights reset
        for (uint8_t c = 0; c < 10; ++c) TEST_ASSERT_EQUAL_UINT8(campaign_base_weight((Phase)ph, (MutClass)c), campaign_weight((MutClass)c));
        for (int i = 0; i < 1000000 / 7; ++i) {
            MutClass c = (MutClass)(g.next() % 10);
            campaign_reward(c, (g.next() % 4) ? Outcome::UNEXPECTED_REPLY : Outcome::CONFORMS);
        }
        for (uint8_t c = 0; c < 10; ++c) {
            const uint8_t base = campaign_base_weight((Phase)ph, (MutClass)c);
            TEST_ASSERT_TRUE(campaign_weight((MutClass)c) <= 4 * base);
            if (base == 0) TEST_ASSERT_EQUAL_UINT8(0, campaign_weight((MutClass)c));   // base 0 stays 0
        }
        uint32_t cnt[10] = {0};
        for (int i = 0; i < 30000; ++i) ++cnt[(uint8_t)campaign_select((Phase)ph)];
        for (uint8_t c = 0; c < 10; ++c) if (campaign_base_weight((Phase)ph, (MutClass)c) > 0) TEST_ASSERT_TRUE(cnt[c] > 0);
        for (uint8_t c = 0; c < 10; ++c) if (campaign_base_weight((Phase)ph, (MutClass)c) == 0) TEST_ASSERT_EQUAL_UINT32(0, cnt[c]);
    }
    campaign_set_adaptive(false);
}
static void test_correct_behaviour_not_rewarded(void) {
    TEST_ASSERT_TRUE(campaign_start(3, 0)); campaign_set_adaptive(true);
    campaign_select(Phase::BASELINE);
    campaign_reward(MutClass::VALID, Outcome::CONFORMS);
    TEST_ASSERT_EQUAL_UINT8(80, campaign_weight(MutClass::VALID));
    campaign_reward(MutClass::VALID, Outcome::SILENT_GAP);
    TEST_ASSERT_EQUAL_UINT8(81, campaign_weight(MutClass::VALID));
    campaign_set_adaptive(false);
    campaign_reward(MutClass::VALID, Outcome::SILENT_GAP);          // no-op when static
    TEST_ASSERT_EQUAL_UINT8(81, campaign_weight(MutClass::VALID));
}
static void test_static_by_default(void) { TEST_ASSERT_FALSE(AF_ADAPTIVE != 0); }
void run_campaign_tests() {
    RUN_TEST(test_phase_mapping_ut05);
    RUN_TEST(test_done_never_indexes_tables);
    RUN_TEST(test_campaign_start_rejects_seed0);
    RUN_TEST(test_weight_rows_sum);
    RUN_TEST(test_pause_resume_clock);
    RUN_TEST(test_class_distribution_chi_square);
    RUN_TEST(test_adaptive_bounds_ut15);
    RUN_TEST(test_correct_behaviour_not_rewarded);
    RUN_TEST(test_static_by_default);
}
