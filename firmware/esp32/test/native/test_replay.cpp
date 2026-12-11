// UT-10 exact replay (core/replay): stored bytes verbatim, classification, rejection of missing bytes.
#include "test_common.h"
#include "core/replay.h"

namespace {
struct Rec { int resets, sends; uint8_t last[64]; uint8_t last_len; bool bad_len; bool differs; const uint8_t* ref; uint8_t ref_len;
             const bool* script; int script_n; bool tamper; };
void do_reset(void* c) { ((Rec*)c)->resets++; }
void do_tx(void* c, const uint8_t* b, uint8_t n) {
    Rec* r = (Rec*)c; r->sends++;
    if (n != r->ref_len || memcmp(b, r->ref, n) != 0) r->differs = true;
    memcpy(r->last, b, n); r->last_len = n;
    if (r->tamper) { uint8_t* m = (uint8_t*)b; m[0] ^= 0xFF; }          // callback scribbles on its scratch copy
}
bool do_failed(void* c) { Rec* r = (Rec*)c; return r->script[(r->sends - 1) % r->script_n]; }
}  // namespace

static void test_replay_ut10_verbatim_cold_x5(void) {
    TestCase tc; memset(&tc, 0, sizeof tc);
    uint8_t stored[8] = {0xA5, 1, 2, 3, 0, 0x55, 0xAA, 0x77};            // deliberately wrong checksum: must NOT be repaired
    uint8_t keep[8]; memcpy(keep, stored, 8);
    static const bool all[1] = {true};
    Rec r; memset(&r, 0, sizeof r); r.ref = keep; r.ref_len = 8; r.script = all; r.script_n = 1;
    afreplay::Callbacks cb = { &r, do_reset, do_tx, do_failed };
    afreplay::Result res = afreplay::replay(stored, 8, afreplay::Mode::COLD, 5, cb);
    TEST_ASSERT_EQUAL_INT((int)afreplay::Status::OK, (int)res.status);
    TEST_ASSERT_EQUAL_INT(5, r.sends); TEST_ASSERT_EQUAL_INT(5, r.resets); TEST_ASSERT_FALSE(r.differs);
    TEST_ASSERT_EQUAL_UINT32(5, res.k_failures);
    TEST_ASSERT_EQUAL_INT((int)afreplay::Class::DETERMINISTIC, (int)res.cls);
    TEST_ASSERT_EQUAL_STRING("DETERMINISTIC", afreplay::class_name(res.cls));
    TEST_ASSERT_EQUAL_UINT8_ARRAY(keep, stored, 8);
    r.tamper = true; r.sends = 0; r.differs = false;                       // tampering with the scratch must not leak into later iterations or the record
    afreplay::replay(stored, 8, afreplay::Mode::WARM, 5, cb);
    TEST_ASSERT_FALSE(r.differs); TEST_ASSERT_EQUAL_UINT8_ARRAY(keep, stored, 8);
}

static void test_replay_warm_intermittent_and_not_reproduced(void) {
    uint8_t stored[6] = {0xA5, 1, 0, 1, 0, 1};
    static const bool pat[5] = {true, false, true, false, false};
    Rec r; memset(&r, 0, sizeof r); r.ref = stored; r.ref_len = 6; r.script = pat; r.script_n = 5;
    afreplay::Callbacks cb = { &r, do_reset, do_tx, do_failed };
    afreplay::Result res = afreplay::replay(stored, 6, afreplay::Mode::WARM, 5, cb);
    TEST_ASSERT_EQUAL_INT(0, r.resets); TEST_ASSERT_EQUAL_UINT32(2, res.k_failures);
    TEST_ASSERT_EQUAL_INT((int)afreplay::Class::INTERMITTENT, (int)res.cls);
    static const bool none[1] = {false};
    Rec r2; memset(&r2, 0, sizeof r2); r2.ref = stored; r2.ref_len = 6; r2.script = none; r2.script_n = 1;
    afreplay::Callbacks cb2 = { &r2, do_reset, do_tx, do_failed };
    res = afreplay::replay(stored, 6, afreplay::Mode::COLD, 3, cb2);
    TEST_ASSERT_EQUAL_INT((int)afreplay::Class::NOT_REPRODUCED, (int)res.cls);
    TEST_ASSERT_EQUAL_INT(3, r2.resets);
}

static void test_replay_rejections(void) {
    uint8_t stored[6] = {0xA5, 1, 0, 1, 0, 1};
    static const bool all[1] = {true};
    Rec r; memset(&r, 0, sizeof r); r.ref = stored; r.ref_len = 6; r.script = all; r.script_n = 1;
    afreplay::Callbacks cb = { &r, do_reset, do_tx, do_failed };
    TEST_ASSERT_EQUAL_INT((int)afreplay::Status::REJECTED_MISSING_BYTES, (int)afreplay::replay(nullptr, 6, afreplay::Mode::COLD, 3, cb).status);
    TEST_ASSERT_EQUAL_INT((int)afreplay::Status::REJECTED_MISSING_BYTES, (int)afreplay::replay(stored, 0, afreplay::Mode::COLD, 3, cb).status);
    TEST_ASSERT_EQUAL_INT((int)afreplay::Status::REJECTED_BAD_R, (int)afreplay::replay(stored, 6, afreplay::Mode::COLD, 0, cb).status);
    TEST_ASSERT_EQUAL_INT((int)afreplay::Status::REJECTED_TOO_LONG, (int)afreplay::replay(stored, 65, afreplay::Mode::WARM, 3, cb).status);
    afreplay::Callbacks nr = { &r, nullptr, do_tx, do_failed };
    TEST_ASSERT_EQUAL_INT((int)afreplay::Status::REJECTED_NO_CALLBACK, (int)afreplay::replay(stored, 6, afreplay::Mode::COLD, 3, nr).status);
    TEST_ASSERT_EQUAL_INT((int)afreplay::Status::OK, (int)afreplay::replay(stored, 6, afreplay::Mode::WARM, 1, nr).status);
    TEST_ASSERT_EQUAL_INT(1, r.sends);                                     // rejected replays transmit nothing
    TEST_ASSERT_EQUAL_INT((int)afreplay::Class::NOT_REPRODUCED, (int)afreplay::classify(7, 5));
    TEST_ASSERT_EQUAL_INT((int)afreplay::Class::DETERMINISTIC, (int)afreplay::classify(5, 5));
}

void run_replay_tests() {
    RUN_TEST(test_replay_ut10_verbatim_cold_x5);
    RUN_TEST(test_replay_warm_intermittent_and_not_reproduced);
    RUN_TEST(test_replay_rejections);
}
