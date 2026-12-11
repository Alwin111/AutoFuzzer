// core/campaign.h -- phase schedule, weighted class selection, optional adaptive layer (spec 9.6.1, 9.6.6, 19.9).
#ifndef AF_CORE_CAMPAIGN_H
#define AF_CORE_CAMPAIGN_H
#include "types.h"

#ifndef AF_ADAPTIVE
#define AF_ADAPTIVE 0           // static baseline by default (spec 21: "static baseline default")
#endif

static const uint32_t AF_PHASE_WINDOW_MS = 5000;     // BASELINE..RANDOM windows; FREEFORM from 30000 ms
static const uint8_t  AF_ADAPTIVE_WMAX_FACTOR = 4;
static const uint8_t  AF_ADAPTIVE_EPS_PERCENT = 10;

// Seeds the PRNG (xorshift32). seed==0 is REJECTED (returns false, nothing started) per spec 19.2.
bool     campaign_start(uint32_t seed, uint32_t duration_ms);
// duration_ms==0 means "unbounded" (never DONE). Elapsed time EXCLUDES paused intervals: the caller passes it in.
Phase    campaign_phase(uint32_t elapsed_ms);             // uses duration given to campaign_start
Phase    campaign_phase_d(uint32_t elapsed_ms, uint32_t duration_ms);   // pure; duration_ms==0 unbounded             // never returns an index outside tables
// Returns MutClass::COUNT (sentinel; mutation_build fails closed) when ph is DONE/invalid. Draws from the PRNG.
MutClass campaign_select(Phase ph);
void     campaign_reward(MutClass c, Outcome o);          // no-op unless adaptive
void     campaign_set_adaptive(bool on);
bool     campaign_adaptive();

// Introspection for logging/tests (bounds-checked; ph==DONE -> zeros).
uint8_t  campaign_base_weight(Phase ph, MutClass c);
uint8_t  campaign_weight(MutClass c);                     // current (adaptive) weight for the active phase
uint16_t campaign_weight_total(Phase ph);

// Pause bookkeeping helper: elapsed = now - start - paused.
struct CampaignClock { uint32_t start_ms, paused_total_ms, pause_begin_ms; bool paused; };
void     clock_start(CampaignClock& c, uint32_t now_ms);
void     clock_pause(CampaignClock& c, uint32_t now_ms);
void     clock_resume(CampaignClock& c, uint32_t now_ms);
uint32_t clock_elapsed_ms(const CampaignClock& c, uint32_t now_ms);

// Convenience for the main loop: select class, build the case, record prng_before as the PRE-SELECTION state.
bool campaign_next_case(TestCase& tc, uint32_t idx, uint32_t elapsed_ms, uint16_t seq, const Profile& p);
#endif
