#include "prng.h"

static uint32_t     g_state   = 0xC0DEC0DEu;
static PrngVersion  g_version = PrngVersion::V2_REJECT;

void        prng_set_version(PrngVersion v) { g_version = v; }
PrngVersion prng_get_version() { return g_version; }
const char* prng_version_name() {
    return g_version == PrngVersion::V2_REJECT ? "xorshift32-reject-v2" : "xorshift32-modulo-v1";
}

bool prng_seed(uint32_t seed) {
    if (seed == 0) return false;
    g_state = seed;
    return true;
}
void prng_set_state(uint32_t s) { if (s != 0) g_state = s; }
uint32_t prng_state() { return g_state; }

uint32_t prng_next() {
    uint32_t x = g_state;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    g_state = x;
    return x;
}
uint8_t prng_byte() { return (uint8_t)(prng_next() & 0xFFu); }

uint32_t prng_range(uint32_t n) {
    if (n == 0) return 0;
    if (g_version == PrngVersion::V1_MODULO) return prng_next() % n;
    const uint32_t limit = 0xFFFFFFFFu - (0xFFFFFFFFu % n);
    uint32_t x = prng_next();
    while (x >= limit) x = prng_next();     // terminates: xorshift32 is a full-period permutation of non-zero states
    return x % n;
}
