#include "test_common.h"
void setUp(void) {}
void tearDown(void) {}
int main(int, char**) {
    UNITY_BEGIN();
    run_prng_tests();
    run_frame_tests();
    run_mutation_tests();
    run_campaign_tests();
    run_oracle_tests();
    run_profile_tests();
    run_dut_tests();
    run_parity_tests();
    run_ddmin_tests();
    run_replay_tests();
    return UNITY_END();
}
