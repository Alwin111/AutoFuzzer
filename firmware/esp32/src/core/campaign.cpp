#include "campaign.h"
#include "prng.h"
#include "mutation.h"

// Weights order [VALID, EMPTY, MAX, OVER, CRC, TRUNC, RAND, HDR, LEN, SEQ] (spec 9.6.1 phase table).
static const uint8_t kWeights[AF_NUM_PHASES][AF_NUM_CLASSES] = {
    { 80, 15,  5,  0,  0,  0,  0,  0,  0,  0 },   // BASELINE   0-5 s
    { 10, 30, 40, 10,  0, 10,  0,  0,  0,  0 },   // BOUNDARY   5-10 s
    {  5,  5, 10, 60,  5, 10,  5,  0,  0,  0 },   // OVERLENGTH 10-15 s
    {  5,  5,  5, 10, 60,  5, 10,  0,  0,  0 },   // CHECKSUM   15-20 s
    {  5,  5,  5, 10, 10, 20, 15, 15, 10,  5 },   // MALFORMED  20-25 s
    {  5,  5,  5, 10, 10, 10, 30, 10, 10,  5 },   // RANDOM     25-30 s
    { 10,  8,  8, 12, 12, 12, 18, 10,  8,  4 },   // FREEFORM   >= 30 s
};

static bool     g_adaptive = (AF_ADAPTIVE != 0);
static uint32_t g_duration_ms = 0;
static uint8_t  g_wcur[AF_NUM_CLASSES];
static Phase    g_active_phase = Phase::DONE;
static bool     g_started = false;

static bool phase_ok(Phase ph) { return static_cast<uint8_t>(ph) < AF_NUM_PHASES; }

static void reset_weights(Phase ph) {
    for (uint8_t i = 0; i < AF_NUM_CLASSES; ++i) g_wcur[i] = phase_ok(ph) ? kWeights[(uint8_t)ph][i] : 0;
    g_active_phase = ph;
}

bool campaign_start(uint32_t seed, uint32_t duration_ms) {
    if (!prng_seed(seed)) return false;
    g_duration_ms = duration_ms;
    g_started = true;
    reset_weights(Phase::BASELINE);
    return true;
}

Phase campaign_phase(uint32_t elapsed_ms) { return campaign_phase_d(elapsed_ms, g_started ? g_duration_ms : 0); }

Phase campaign_phase_d(uint32_t elapsed_ms, uint32_t duration_ms) {
    if (duration_ms != 0 && elapsed_ms >= duration_ms) return Phase::DONE;
    if (elapsed_ms >= 6u * AF_PHASE_WINDOW_MS) return Phase::FREEFORM;
    return static_cast<Phase>(elapsed_ms / AF_PHASE_WINDOW_MS);   // 0..5 -> BASELINE..RANDOM
}

uint8_t campaign_base_weight(Phase ph, MutClass c) {
    if (!phase_ok(ph) || static_cast<uint8_t>(c) >= AF_NUM_CLASSES) return 0;
    return kWeights[(uint8_t)ph][(uint8_t)c];
}
uint16_t campaign_weight_total(Phase ph) {
    uint16_t t = 0;
    for (uint8_t i = 0; i < AF_NUM_CLASSES; ++i) t = (uint16_t)(t + campaign_base_weight(ph, (MutClass)i));
    return t;
}
uint8_t campaign_weight(MutClass c) {
    return static_cast<uint8_t>(c) < AF_NUM_CLASSES ? g_wcur[(uint8_t)c] : 0;
}
void campaign_set_adaptive(bool on) { g_adaptive = on; }
bool campaign_adaptive() { return g_adaptive; }

MutClass campaign_select(Phase ph) {
    if (!phase_ok(ph)) return MutClass::COUNT;
    if (ph != g_active_phase) reset_weights(ph);           // weights reset at each phase change (9.6.6)
    if (g_adaptive) {
        // eps-greedy: draw 1 = prng_range(100) < eps -> draw 2 = uniform over classes with base>0.
        if (prng_range(100) < AF_ADAPTIVE_EPS_PERCENT) {
            uint32_t n = 0;
            for (uint8_t i = 0; i < AF_NUM_CLASSES; ++i) if (kWeights[(uint8_t)ph][i] > 0) ++n;
            uint32_t k = prng_range(n);
            for (uint8_t i = 0; i < AF_NUM_CLASSES; ++i)
                if (kWeights[(uint8_t)ph][i] > 0) { if (k == 0) return (MutClass)i; --k; }
        }
    }
    uint32_t total = 0;
    for (uint8_t i = 0; i < AF_NUM_CLASSES; ++i) total += g_adaptive ? g_wcur[i] : kWeights[(uint8_t)ph][i];
    if (total == 0) return MutClass::COUNT;
    uint32_t roll = prng_range(total), acc = 0;
    for (uint8_t i = 0; i < AF_NUM_CLASSES; ++i) {
        acc += g_adaptive ? g_wcur[i] : kWeights[(uint8_t)ph][i];
        if (roll < acc) return (MutClass)i;
    }
    return MutClass::COUNT;   // unreachable: roll < total
}

void campaign_reward(MutClass c, Outcome o) {
    if (!g_adaptive || !phase_ok(g_active_phase) || static_cast<uint8_t>(c) >= AF_NUM_CLASSES) return;
    if (o == Outcome::CONFORMS) return;                    // correct behaviour is never rewarded (D-06)
    const uint8_t base = kWeights[(uint8_t)g_active_phase][(uint8_t)c];
    if (base == 0) return;                                 // classes with base 0 stay 0
    const uint16_t wmax = (uint16_t)(AF_ADAPTIVE_WMAX_FACTOR * base);
    if (g_wcur[(uint8_t)c] < wmax) ++g_wcur[(uint8_t)c];
}

void clock_start(CampaignClock& c, uint32_t now_ms) { c.start_ms = now_ms; c.paused_total_ms = 0; c.pause_begin_ms = 0; c.paused = false; }
void clock_pause(CampaignClock& c, uint32_t now_ms) { if (!c.paused) { c.paused = true; c.pause_begin_ms = now_ms; } }
void clock_resume(CampaignClock& c, uint32_t now_ms) {
    if (c.paused) { c.paused_total_ms += now_ms - c.pause_begin_ms; c.paused = false; }
}
uint32_t clock_elapsed_ms(const CampaignClock& c, uint32_t now_ms) {
    const uint32_t ref = c.paused ? c.pause_begin_ms : now_ms;
    return ref - c.start_ms - c.paused_total_ms;
}

bool campaign_next_case(TestCase& tc, uint32_t idx, uint32_t elapsed_ms, uint16_t seq, const Profile& p) {
    const uint32_t before = prng_state();
    const Phase ph = campaign_phase(elapsed_ms);
    tc.idx = idx; tc.phase = ph; tc.t_tx_us = 0;
    const MutClass c = campaign_select(ph);
    const bool ok = mutation_build(tc, c, seq, p);
    tc.prng_before = before;
    return ok;
}
