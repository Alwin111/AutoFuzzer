#pragma once
#include <unity.h>
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include "core/types.h"
#include "core/prng.h"
#include "core/frame.h"
#include "core/mutation.h"
#include "core/campaign.h"
#include "core/oracle.h"
#include "config/profiles.h"
#include "config/pins.h"
#include "config/board_profile.h"
#include "config/build_flags.h"

// Independent XOR recomputation (not using core code).
static inline uint8_t ref_xor(const uint8_t* b, size_t n) { uint8_t x = 0; for (size_t i = 0; i < n; ++i) x ^= b[i]; return x; }
// Small deterministic generator for tests that need randomness independent of the code under test.
struct TestRng { uint64_t s; explicit TestRng(uint64_t seed) : s(seed ? seed : 1) {}
    uint32_t next() { s = s * 6364136223846793005ULL + 1442695040888963407ULL; return (uint32_t)(s >> 33); } };

void run_prng_tests();
void run_frame_tests();
void run_mutation_tests();
void run_campaign_tests();
void run_oracle_tests();
void run_profile_tests();
void run_dut_tests();
void run_parity_tests();
void run_ddmin_tests();
void run_replay_tests();
