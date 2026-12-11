// core/mutation.h -- test-case construction (spec 9.6.1 / 19.3). PRNG draw order is fixed, see mutation.cpp.
#ifndef AF_CORE_MUTATION_H
#define AF_CORE_MUTATION_H
#include "types.h"

// Fills tc.{seq,wire_seq,cls,expect,prng_before,prng_after,len_tx,len_full,bytes}; leaves tc.{idx,phase,t_tx_us} untouched.
// prng_before = PRNG state at entry (campaign_select draws happen BEFORE this call; use campaign_next_case() to
// record the pre-selection state). Fails closed: returns false and sets len_tx=len_full=0 for an invalid class,
// null profile, or profile bounds that do not fit the frame buffer.
bool mutation_build(TestCase& tc, MutClass c, uint16_t seq, const Profile& p);

static const uint8_t AF_VALID_LEN     = 8;    // VALID, BAD_CRC, BAD_HEADER, SEQ_JUMP, BAD_LEN body
static const uint8_t AF_TRUNC_TX      = 9;    // floor(18/2) bytes transmitted
static const uint8_t AF_TRUNC_LEN     = 12;   // TRUNCATED declared LEN; frame 18 B, transmit 9 B
#endif
