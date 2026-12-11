// UT-11 ddmin (core/ddmin) + parity with tools/af_model/replay.py ddmin (DDMIN_* golden + generated candidate traces).
#include "test_common.h"
#include "core/ddmin.h"
#include "golden_vectors.h"
#include "ddmin_trace_vectors.h"
using namespace af_golden;

namespace {
bool payload_has(const uint8_t* f, uint8_t n, uint8_t v) { for (uint8_t i = 5; i + 1 < n; ++i) if (f[i] == v) return true; return false; }

struct TraceCtx { const DdminTraceCase* tc; size_t pos; size_t off; bool order_ok; };
uint8_t trace_probe(void* c, const uint8_t* f, uint8_t n) {
    TraceCtx* t = (TraceCtx*)c;
    if (t->pos >= t->tc->n_cand || n != t->tc->cand_len[t->pos] || memcmp(f, t->tc->cand_flat + t->off, n) != 0) t->order_ok = false;
    else { t->off += n; }
    ++t->pos;
    bool fail = false;
    switch (t->tc->oracle) {
        case 0: fail = payload_has(f, n, 0x7E); break;
        case 1: fail = true; break;
        case 2: fail = false; break;
        default: fail = payload_has(f, n, 0x11) && payload_has(f, n, 0x22); break;
    }
    return fail ? 7 : 0;
}
struct CountCtx { int calls; uint8_t sig; };
uint8_t count_probe(void* c, const uint8_t*, uint8_t) { CountCtx* x = (CountCtx*)c; ++x->calls; return x->sig; }
}  // namespace

static void test_ddmin_golden_vector_exact(void) {
    uint8_t orig[sizeof DDMIN_ORIG]; memcpy(orig, DDMIN_ORIG, sizeof orig);
    TraceCtx dummy; (void)dummy;
    struct O { static uint8_t p(void*, const uint8_t* f, uint8_t n) { return payload_has(f, n, 0x7E) ? 1 : 0; } };
    afmin::Result r = afmin::minimise(orig, sizeof orig, MutClass::MAX_LEN, O::p, nullptr, 1);
    TEST_ASSERT_EQUAL_INT((int)afmin::Status::OK, (int)r.status);
    TEST_ASSERT_EQUAL_UINT8(DDMIN_PROBES, r.probes_used);
    TEST_ASSERT_EQUAL_UINT8(1, r.min_payload_len_bytes);
    TEST_ASSERT_EQUAL_UINT8(sizeof DDMIN_MIN, r.min_frame_len_bytes);
    TEST_ASSERT_EQUAL_UINT8_ARRAY(DDMIN_MIN, r.min_frame, sizeof DDMIN_MIN);
    TEST_ASSERT_EQUAL_UINT8(sizeof DDMIN_ORIG - 6, r.orig_payload_len_bytes);
    TEST_ASSERT_EQUAL_UINT8_ARRAY(DDMIN_ORIG, orig, sizeof orig);          // original never modified
    TEST_ASSERT_TRUE(r.probes_used <= 64);
    TEST_ASSERT_EQUAL_UINT16((1000u * 7u) / 38u, r.ratio_permille());
}

static void test_ddmin_python_candidate_traces(void) {
    for (size_t i = 0; i < N_DDMIN_TRACES; ++i) {
        const DdminTraceCase& tc = DDMIN_TRACES[i];
        uint8_t orig[64]; memcpy(orig, tc.orig, tc.orig_len);
        TraceCtx t = { &tc, 0, 0, true };
        afmin::Result r = afmin::minimise(orig, tc.orig_len, (MutClass)tc.cls, trace_probe, &t, 7, tc.budget);
        if (tc.name[0]) { char m[64]; snprintf(m, sizeof m, "trace %s", tc.name); TEST_ASSERT_TRUE_MESSAGE(t.order_ok, m); }
        TEST_ASSERT_EQUAL_size_t(tc.n_cand, t.pos);                                  // same candidate count
        TEST_ASSERT_EQUAL_UINT8(tc.probes, r.probes_used);
        TEST_ASSERT_EQUAL_UINT8(tc.min_len, r.min_payload_len_bytes);
        TEST_ASSERT_EQUAL_INT(tc.exhausted, r.budget_exhausted() ? 1 : 0);
        TEST_ASSERT_EQUAL_UINT8(tc.min_len + 6, r.min_frame_len_bytes);
        TEST_ASSERT_EQUAL_UINT8_ARRAY(tc.min_bytes, r.min_frame, r.min_frame_len_bytes);
        TEST_ASSERT_EQUAL_UINT8_ARRAY(tc.orig, orig, tc.orig_len);
    }
}

static void test_ddmin_budget_exhaustion_partial(void) {
    const DdminTraceCase& tc = DDMIN_TRACES[4];                                 // BUDGET5
    uint8_t orig[64]; memcpy(orig, tc.orig, tc.orig_len);
    TraceCtx t = { &tc, 0, 0, true };
    afmin::Result r = afmin::minimise(orig, tc.orig_len, (MutClass)tc.cls, trace_probe, &t, 7, 5);
    TEST_ASSERT_EQUAL_INT((int)afmin::Status::BUDGET_EXHAUSTED, (int)r.status);
    TEST_ASSERT_EQUAL_size_t(5, t.pos);                                         // never exceeds budget
    TEST_ASSERT_EQUAL_UINT8(5, r.probes_used);
    TEST_ASSERT_TRUE(r.min_payload_len_bytes < r.orig_payload_len_bytes);        // partial but valid reduction
    CountCtx c = { 0, 7 };
    // default budget 64 caps probes even for a never-converging oracle
    uint8_t big[64]; for (int i = 0; i < 64; ++i) big[i] = (uint8_t)(i * 7);
    big[0] = 0xA5; big[2] = 58;
    c.calls = 0; c.sig = 0;
    afmin::Result r2 = afmin::minimise(big, 64, MutClass::VALID, count_probe, &c, 7);
    TEST_ASSERT_TRUE(c.calls <= 64);
    TEST_ASSERT_TRUE(r2.probes_used <= 64);
}

static void test_ddmin_signature_must_match(void) {
    const DdminTraceCase& tc = DDMIN_TRACES[0];
    uint8_t orig[64]; memcpy(orig, tc.orig, tc.orig_len);
    CountCtx c = { 0, 9 };                                                      // fails every time, but with ANOTHER signature
    afmin::Result r = afmin::minimise(orig, tc.orig_len, (MutClass)tc.cls, count_probe, &c, 7);
    TEST_ASSERT_EQUAL_UINT8(r.orig_payload_len_bytes, r.min_payload_len_bytes);   // nothing retained
    TEST_ASSERT_EQUAL_UINT8(0, r.reproductions);
    TEST_ASSERT_EQUAL_UINT8(0, r.n_removed_ranges);
}

static void test_ddmin_class_properties_and_ranges(void) {
    for (size_t i = 0; i < N_DDMIN_TRACES; ++i) {
        const DdminTraceCase& tc = DDMIN_TRACES[i];
        uint8_t orig[64]; memcpy(orig, tc.orig, tc.orig_len);
        TraceCtx t = { &tc, 0, 0, true };
        afmin::Result r = afmin::minimise(orig, tc.orig_len, (MutClass)tc.cls, trace_probe, &t, 7, tc.budget);
        const uint8_t* f = r.min_frame; const uint8_t pl = r.min_payload_len_bytes;
        TEST_ASSERT_EQUAL_UINT8(tc.orig[0], f[0]);                              // sync kept (BAD_HEADER corrupt sync preserved)
        uint8_t x = ref_xor(f + 1, 4 + pl);
        if ((MutClass)tc.cls == MutClass::BAD_CHECKSUM) TEST_ASSERT_EQUAL_UINT8((uint8_t)~x, f[5 + pl]); else TEST_ASSERT_EQUAL_UINT8(x, f[5 + pl]);
        if ((MutClass)tc.cls == MutClass::BAD_LEN) TEST_ASSERT_EQUAL_UINT8(0xFF, f[2]); else TEST_ASSERT_EQUAL_UINT8(pl, f[2]);
        // kept indices strictly increasing, bytes equal original, removed ranges + kept cover the original payload exactly
        uint16_t covered = pl;
        for (uint8_t k = 0; k < pl; ++k) {
            TEST_ASSERT_EQUAL_UINT8(tc.orig[5 + r.kept_orig_index[k]], f[5 + k]);
            if (k) TEST_ASSERT_TRUE(r.kept_orig_index[k] > r.kept_orig_index[k - 1]);
        }
        for (uint8_t k = 0; k < r.n_removed_ranges; ++k) covered += r.removed[k].len_bytes;
        TEST_ASSERT_EQUAL_UINT16(r.orig_payload_len_bytes, covered);
    }
}

static void test_ddmin_rejects_bad_input_and_deterministic(void) {
    uint8_t o[8] = {0xA5, 1, 2, 3, 0, 9, 9, 0};
    CountCtx c = { 0, 7 };
    TEST_ASSERT_EQUAL_INT((int)afmin::Status::REJECTED_BAD_INPUT, (int)afmin::minimise(nullptr, 8, MutClass::VALID, count_probe, &c, 7).status);
    TEST_ASSERT_EQUAL_INT((int)afmin::Status::REJECTED_BAD_INPUT, (int)afmin::minimise(o, 5, MutClass::VALID, count_probe, &c, 7).status);
    TEST_ASSERT_EQUAL_INT((int)afmin::Status::REJECTED_BAD_INPUT, (int)afmin::minimise(o, 8, MutClass::VALID, count_probe, &c, 0).status);
    TEST_ASSERT_EQUAL_INT((int)afmin::Status::REJECTED_BAD_INPUT, (int)afmin::minimise(o, 8, MutClass::VALID, nullptr, &c, 7).status);
    TEST_ASSERT_EQUAL_INT((int)afmin::Status::REJECTED_BAD_INPUT, (int)afmin::minimise(o, 8, MutClass::VALID, count_probe, &c, 7, 0).status);
    TEST_ASSERT_EQUAL_INT(0, c.calls);
    afmin::Result a = afmin::minimise(o, 8, MutClass::VALID, count_probe, &c, 7), b = afmin::minimise(o, 8, MutClass::VALID, count_probe, &c, 7);
    TEST_ASSERT_EQUAL_INT(0, memcmp(&a, &b, sizeof a));                         // deterministic
    TEST_ASSERT_EQUAL_size_t(0, afmin::rebuild_candidate(o, 8, MutClass::VALID, nullptr, 3, o));
}

void run_ddmin_tests() {
    RUN_TEST(test_ddmin_golden_vector_exact);
    RUN_TEST(test_ddmin_python_candidate_traces);
    RUN_TEST(test_ddmin_budget_exhaustion_partial);
    RUN_TEST(test_ddmin_signature_must_match);
    RUN_TEST(test_ddmin_class_properties_and_ranges);
    RUN_TEST(test_ddmin_rejects_bad_input_and_deterministic);
}
