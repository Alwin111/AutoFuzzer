// core/prng.h -- xorshift32 (13,17,5). Spec 9.2 + 19.2.
// Versions: V2_REJECT = "xorshift32-reject-v2" (DEFAULT, spec 19.2: unbiased range by rejection sampling)
//           V1_MODULO = "xorshift32-modulo-v1" (spec 9.2 literal; legacy). Never mix within one campaign.
#ifndef AF_CORE_PRNG_H
#define AF_CORE_PRNG_H
#include <stdint.h>

enum class PrngVersion : uint8_t { V2_REJECT = 2, V1_MODULO = 1 };

void        prng_set_version(PrngVersion v);
PrngVersion prng_get_version();
const char* prng_version_name();

// Spec 19.2 (governs over 9.2/UT-01): seed 0 is REJECTED, never remapped. Returns false and leaves state unchanged.
bool     prng_seed(uint32_t seed);
uint32_t prng_next();                         // x^=x<<13; x^=x>>17; x^=x<<5
uint32_t prng_state();
void     prng_set_state(uint32_t s);          // replay/test; 0 rejected (state unchanged)
uint8_t  prng_byte();                         // low 8 bits of prng_next()
uint32_t prng_range(uint32_t n);              // n==0 -> 0 (no draw); V2: reject x>=limit, x%n; V1: x%n
#endif
