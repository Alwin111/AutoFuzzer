// IT-01 / UT-01..UT-08 parity: C++ core vs Python reference-model golden vectors (tests/vectors/golden_vectors.h,
// generated from golden.json by the Python agent). Mismatches FAIL the test; they are never papered over.
#include "test_common.h"
#include "core/ddmin.h"
#include "golden_vectors.h"
using namespace af_golden;

// ---- minimal SHA-256 (test-only; used to compare golden digests) ----
struct Sha { uint32_t h[8]; uint8_t buf[64]; uint64_t len; size_t n; };
static const uint32_t K[64] = {
0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,
0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,
0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,
0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3,0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2 };
static uint32_t rotr(uint32_t x, int n) { return (x >> n) | (x << (32 - n)); }
static void sha_block(Sha& s, const uint8_t* p) {
    uint32_t w[64];
    for (int i = 0; i < 16; ++i) w[i] = (uint32_t)p[4*i] << 24 | (uint32_t)p[4*i+1] << 16 | (uint32_t)p[4*i+2] << 8 | p[4*i+3];
    for (int i = 16; i < 64; ++i) { uint32_t s0 = rotr(w[i-15],7) ^ rotr(w[i-15],18) ^ (w[i-15] >> 3), s1 = rotr(w[i-2],17) ^ rotr(w[i-2],19) ^ (w[i-2] >> 10); w[i] = w[i-16] + s0 + w[i-7] + s1; }
    uint32_t a=s.h[0],b=s.h[1],c=s.h[2],d=s.h[3],e=s.h[4],f=s.h[5],g=s.h[6],h=s.h[7];
    for (int i = 0; i < 64; ++i) {
        uint32_t t1 = h + (rotr(e,6)^rotr(e,11)^rotr(e,25)) + ((e&f)^(~e&g)) + K[i] + w[i];
        uint32_t t2 = (rotr(a,2)^rotr(a,13)^rotr(a,22)) + ((a&b)^(a&c)^(b&c));
        h=g; g=f; f=e; e=d+t1; d=c; c=b; b=a; a=t1+t2;
    }
    s.h[0]+=a; s.h[1]+=b; s.h[2]+=c; s.h[3]+=d; s.h[4]+=e; s.h[5]+=f; s.h[6]+=g; s.h[7]+=h;
}
static void sha_init(Sha& s) { static const uint32_t i[8] = {0x6a09e667,0xbb67ae85,0x3c6ef372,0xa54ff53a,0x510e527f,0x9b05688c,0x1f83d9ab,0x5be0cd19}; memcpy(s.h, i, 32); s.len = 0; s.n = 0; }
static void sha_upd(Sha& s, const uint8_t* p, size_t n) { for (size_t i = 0; i < n; ++i) { s.buf[s.n++] = p[i]; ++s.len; if (s.n == 64) { sha_block(s, s.buf); s.n = 0; } } }
static void sha_hex(Sha& s, char* out) {
    uint64_t bits = s.len * 8; uint8_t one = 0x80, z = 0; sha_upd(s, &one, 1); while (s.n != 56) sha_upd(s, &z, 1);
    uint8_t l[8]; for (int i = 0; i < 8; ++i) l[i] = (uint8_t)(bits >> (56 - 8 * i)); sha_upd(s, l, 8);
    for (int i = 0; i < 8; ++i) snprintf(out + 8 * i, 9, "%08x", (unsigned)s.h[i]);
}
static void test_sha256_self_check(void) {            // FIPS 180-4 "abc" vector, so the digest parity test can be trusted
    Sha s; sha_init(s); sha_upd(s, (const uint8_t*)"abc", 3); char o[65]; sha_hex(s, o);
    TEST_ASSERT_EQUAL_STRING("ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad", o);
}

static void test_parity_profiles(void) {
    TEST_ASSERT_EQUAL_UINT32(N_PROFILES, profile_count());
    for (size_t i = 0; i < N_PROFILES; ++i) {
        const Profile* p = profile_get(PROFILES[i].id); TEST_ASSERT_NOT_NULL(p);
        TEST_ASSERT_EQUAL_UINT32(PROFILES[i].rate, p->rate); TEST_ASSERT_EQUAL_UINT16(PROFILES[i].interval_ms, p->interval_ms);
        TEST_ASSERT_EQUAL_UINT16(PROFILES[i].reply_timeout_ms, p->reply_timeout_ms); TEST_ASSERT_EQUAL_UINT16(PROFILES[i].t_hb_ms, p->t_hb_ms);
        TEST_ASSERT_EQUAL_UINT8(PROFILES[i].max_payload, p->max_payload); TEST_ASSERT_EQUAL_UINT8(PROFILES[i].overlength_len, p->overlength_len);
    }
}
static void test_parity_prng_streams(void) {
    TEST_ASSERT_EQUAL_STRING(PRNG_VERSION, prng_version_name());
    for (size_t i = 0; i < N_PRNG_SEEDS; ++i) {
        TEST_ASSERT_TRUE(prng_seed(PRNG_SEEDS[i].seed));
        for (int k = 0; k < 100; ++k) TEST_ASSERT_EQUAL_UINT32(PRNG_SEEDS[i].first100[k], prng_next());
        prng_seed(PRNG_SEEDS[i].seed); uint32_t last = 0;
        Sha s; sha_init(s);
        for (int k = 0; k < 10000; ++k) { last = prng_next(); uint8_t le[4] = {(uint8_t)last,(uint8_t)(last>>8),(uint8_t)(last>>16),(uint8_t)(last>>24)}; sha_upd(s, le, 4); }
        TEST_ASSERT_EQUAL_UINT32(PRNG_SEEDS[i].out_10000th, last);
        char hex[65]; sha_hex(s, hex); TEST_ASSERT_EQUAL_STRING(PRNG_SEEDS[i].sha256_10000_le, hex);
    }
    prng_seed(1); for (int k = 0; k < 32; ++k) TEST_ASSERT_EQUAL_UINT8(PRNG_BYTE_SEED1[k], prng_byte());
}
static void test_parity_prng_range(void) {
    for (size_t i = 0; i < N_PRNG_RANGE; ++i) {
        const GRange& g = PRNG_RANGE[i];
        for (int v = 0; v < 2; ++v) {
            prng_set_version(v == 0 ? PrngVersion::V2_REJECT : PrngVersion::V1_MODULO);
            prng_seed(g.seed);
            for (int k = 0; k < 16; ++k) {
                char m[64]; snprintf(m, sizeof m, "range seed %u n %u v%d k %d", (unsigned)g.seed, (unsigned)g.n, 2 - v, k);
                TEST_ASSERT_EQUAL_UINT32_MESSAGE(v == 0 ? g.v2[k] : g.v1[k], prng_range(g.n), m);
            }
            TEST_ASSERT_EQUAL_UINT32(v == 0 ? g.v2_state_after : g.v1_state_after, prng_state());
        }
    }
    prng_set_version(PrngVersion::V2_REJECT);
}
static void test_parity_xor_and_expected_and_phase_tables(void) {
    for (size_t i = 0; i < N_XOR_CASES; ++i) TEST_ASSERT_EQUAL_HEX8(XOR_CASES[i].xor_, frame_xor(XOR_CASES[i].prefix, XOR_CASES[i].n));
    for (uint8_t c = 0; c < 10; ++c) TEST_ASSERT_EQUAL_UINT8(EXPECTED_BY_CLASS[c], (uint8_t)frame_expected((MutClass)c));
    for (size_t p = 0; p < N_PHASES; ++p) for (uint8_t c = 0; c < 10; ++c)
        TEST_ASSERT_EQUAL_UINT8(PHASE_TABLE[p].weights[c], campaign_base_weight((Phase)PHASE_TABLE[p].phase, (MutClass)c));
    for (size_t i = 0; i < N_PHASE_PROBES; ++i)
        TEST_ASSERT_EQUAL_UINT8(PHASE_PROBES[i].phase, (uint8_t)campaign_phase_d(PHASE_PROBES[i].elapsed_ms, PHASE_PROBES[i].duration_ms));
}
static void test_parity_frames_2000(void) {
    uint32_t bad = 0;
    for (size_t i = 0; i < N_FRAMES; ++i) {
        const GFrame& g = FRAMES[i];
        const Profile* p = profile_get(PROFILES[g.profile].id);
        prng_seed(g.seed); TestCase tc; mutation_build(tc, (MutClass)g.cls, g.seq, *p);
        bool ok = tc.seq == g.seq && tc.wire_seq == g.wire_seq && (uint8_t)tc.expect == g.expect && tc.len_tx == g.len_tx &&
                  tc.len_full == g.len_full && tc.prng_before == g.prng_before && tc.prng_after == g.prng_after &&
                  memcmp(tc.bytes, g.bytes, g.len_full) == 0;
        if (!ok && bad++ < 5) printf("MISMATCH frame %u: profile %u cls %u seed %u\n", (unsigned)i, g.profile, g.cls, (unsigned)g.seed);
    }
    TEST_ASSERT_EQUAL_UINT32(0, bad);
}
static void campaign_replay(const GCampaignMeta& m, uint32_t* mism, char* digest_hex, const GCase* cmp) {
    const Profile* p = profile_get(PROFILES[m.profile].id);
    TEST_ASSERT_TRUE(campaign_start(m.seed, m.duration_ms)); campaign_set_adaptive(false);
    Sha s; sha_init(s); uint32_t i = 0, seq = 0;
    for (; (uint64_t)i * p->interval_ms < m.duration_ms; ++i, seq = (seq + 1) & 0xFFFF) {
        TestCase tc; TEST_ASSERT_TRUE(campaign_next_case(tc, i, i * p->interval_ms, (uint16_t)seq, *p));
        if (cmp) {
            const GCase& g = cmp[i];
            bool ok = tc.idx == g.idx && (uint8_t)tc.cls == g.cls && (uint8_t)tc.phase == g.phase && tc.seq == g.seq && tc.wire_seq == g.wire_seq &&
                      (uint8_t)tc.expect == g.expect && tc.len_tx == g.len_tx && tc.len_full == g.len_full && tc.prng_before == g.prng_before &&
                      tc.prng_after == g.prng_after && memcmp(tc.bytes, g.bytes, g.len_full) == 0;
            if (!ok && (*mism)++ < 5) printf("MISMATCH campaign seed %u case %u\n", (unsigned)m.seed, (unsigned)i);
        }
        uint8_t h[8] = { (uint8_t)i, (uint8_t)(i >> 8), (uint8_t)(i >> 16), (uint8_t)(i >> 24), (uint8_t)tc.cls, (uint8_t)tc.wire_seq, (uint8_t)(tc.wire_seq >> 8), tc.len_tx };
        sha_upd(s, h, 8); sha_upd(s, tc.bytes, tc.len_tx);
        uint8_t t[8] = { (uint8_t)tc.prng_before, (uint8_t)(tc.prng_before >> 8), (uint8_t)(tc.prng_before >> 16), (uint8_t)(tc.prng_before >> 24),
                         (uint8_t)tc.prng_after, (uint8_t)(tc.prng_after >> 8), (uint8_t)(tc.prng_after >> 16), (uint8_t)(tc.prng_after >> 24) };
        sha_upd(s, t, 8);
    }
    sha_hex(s, digest_hex);
    if (cmp) TEST_ASSERT_EQUAL_UINT32(m.n, i);
}
static void test_parity_campaigns_full_cases(void) {
    for (size_t k = 0; k < N_CAMPAIGNS; ++k) {
        uint32_t mism = 0; char hex[65]; campaign_replay(CAMPAIGNS[k], &mism, hex, CAMPAIGNS[k].cases);
        TEST_ASSERT_EQUAL_UINT32(0, mism);
        TEST_ASSERT_EQUAL_STRING(CAMPAIGNS[k].digest, hex);
    }
}
static void test_parity_campaign_digests(void) {
    for (size_t k = 0; k < N_CAMPAIGN_DIGESTS; ++k) {
        GCampaignMeta m = { CAMPAIGN_DIGESTS[k].seed, CAMPAIGN_DIGESTS[k].profile, CAMPAIGN_DIGESTS[k].duration_ms, CAMPAIGN_DIGESTS[k].n, nullptr, CAMPAIGN_DIGESTS[k].sha256 };
        uint32_t mism = 0; char hex[65]; campaign_replay(m, &mism, hex, nullptr);
        TEST_ASSERT_EQUAL_STRING(CAMPAIGN_DIGESTS[k].sha256, hex);
    }
}
static void test_parity_oracle_matrix(void) {
    uint32_t bad = 0, amb_rows = 0;
    for (size_t i = 0; i < N_ORACLE; ++i) {
        const GOracle& g = ORACLE_MATRIX[i];
        TestCase tc; memset(&tc, 0, sizeof tc); tc.cls = (MutClass)g.cls; tc.expect = frame_expected(tc.cls); tc.wire_seq = g.wire_seq; tc.seq = g.wire_seq;
        Reply r; r.valid = g.reply_valid; r.status = g.status; r.seq = g.reply_seq; r.t_rx_us = 0; r.match = (MatchKind)g.match;
        OutcomeDetail d = oracle_classify_detail(tc, r, g.timeout, g.transport_ok, BadLenContract::NAK);
        const AmbiguityReason ar = oracle_ambiguity_reason(tc);
        if ((uint8_t)ar != g.ambiguity && g.transport_ok) { if (bad++ < 5) printf("MISMATCH ambiguity row %u\n", (unsigned)i); }
        else if (g.ambiguity) ++amb_rows;
        if ((uint8_t)d != g.outcome) { if (bad++ < 5) printf("MISMATCH oracle %u: cls %u reply_kind %u want %s got %s\n", (unsigned)i, g.cls, g.reply_kind, OUTCOME_NAMES[g.outcome], oracle_detail_name(d)); }
        else TEST_ASSERT_EQUAL_STRING(OUTCOME_NAMES[g.outcome], oracle_detail_name(d));
    }
    TEST_ASSERT_EQUAL_UINT32(0, bad);
    TEST_ASSERT_TRUE(amb_rows > 0);                    // golden matrix does contain AMBIGUOUS rows (DL-C02.1)
}
static void test_parity_heartbeat(void) {
    for (size_t i = 0; i < N_HEARTBEAT; ++i) {
        heartbeat_run_start();
        for (uint8_t e = 0; e < HEARTBEAT[i].n_edges; ++e) heartbeat_edge(HEARTBEAT[i].edges_us[e]);
        TEST_ASSERT_EQUAL_INT(HEARTBEAT[i].alive ? 1 : 0, heartbeat_alive(HEARTBEAT[i].query_us, HEARTBEAT[i].t_hb_ms) ? 1 : 0);
    }
}
// DL-C02.2: Python-generated loss sequences (edges, reset pulses, ISR overflow); C++ must agree on grace and loss.
static void test_parity_heartbeat_loss_sequences(void) {
    for (size_t i = 0; i < N_HEARTBEAT_LOSS; ++i) {
        const GHbLoss& g = HEARTBEAT_LOSS[i];
        heartbeat_run_start();
        for (uint8_t e = 0; e < g.n_ev; ++e) {
            if (g.kind[e] == 0) heartbeat_edge(g.t_us[e]);
            else if (g.kind[e] == 1) heartbeat_grace_start(g.t_us[e]);
            else heartbeat_note_overflow(1);
        }
        char m[48]; snprintf(m, sizeof m, "hb-loss case %u", (unsigned)i);
        TEST_ASSERT_EQUAL_INT_MESSAGE(g.in_grace ? 1 : 0, heartbeat_in_grace(g.query_us) ? 1 : 0, m);
        TEST_ASSERT_EQUAL_INT_MESSAGE(g.loss ? 1 : 0, heartbeat_loss(g.query_us, g.t_hb_ms) ? 1 : 0, m);
    }
}
// reply_cases / diag_cases: parse accept/reject and every decoded field must equal the Python parser.
static void test_parity_reply_diag_cases(void) {
    TEST_ASSERT_TRUE(N_REPLY_CASES >= 4 && N_DIAG_CASES >= 2);
    for (size_t i = 0; i < N_REPLY_CASES; ++i) {
        const GReplyCase& g = REPLY_CASES[i]; Reply r; memset(&r, 0, sizeof r);
        TEST_ASSERT_EQUAL_INT(g.ok ? 1 : 0, frame_parse_reply(g.bytes, g.n, r) ? 1 : 0);
        if (g.ok) { TEST_ASSERT_EQUAL_UINT16(g.seq, r.seq); TEST_ASSERT_EQUAL_UINT8(g.status, r.status); }
    }
    for (size_t i = 0; i < N_DIAG_CASES; ++i) {
        const GDiagCase& g = DIAG_CASES[i]; Diag d; memset(&d, 0, sizeof d);
        TEST_ASSERT_EQUAL_INT(g.ok ? 1 : 0, frame_parse_diag(g.bytes, g.n, d) ? 1 : 0);
        if (g.ok) { TEST_ASSERT_EQUAL_UINT16(g.boot, d.boot); TEST_ASSERT_EQUAL_UINT8(g.flags, d.flags);
                    TEST_ASSERT_EQUAL_UINT8(g.fcount, d.fault_count); TEST_ASSERT_EQUAL_UINT16(g.fseq, d.fault_seq); }
    }
}
// ddmin: true replay of the Python reference over the DDMIN_* golden vector (synthetic oracle: fails iff payload contains 0x7E,
// class MAX_LEN). Candidate-order traces for further scenarios live in test_ddmin.cpp.
static uint8_t parity_ddmin_probe(void*, const uint8_t* f, uint8_t n) { for (uint8_t i = 5; i + 1 < n; ++i) if (f[i] == 0x7E) return 1; return 0; }
static void test_parity_ddmin_golden_consistency(void) {
    afmin::Result r = afmin::minimise(DDMIN_ORIG, (uint8_t)sizeof DDMIN_ORIG, MutClass::MAX_LEN, parity_ddmin_probe, nullptr, 1);
    TEST_ASSERT_EQUAL_UINT8(DDMIN_PROBES, r.probes_used);
    TEST_ASSERT_EQUAL_UINT8(sizeof DDMIN_MIN, r.min_frame_len_bytes);
    TEST_ASSERT_EQUAL_UINT8_ARRAY(DDMIN_MIN, r.min_frame, sizeof DDMIN_MIN);
    TEST_ASSERT_TRUE(r.probes_used <= 64);
}
void run_parity_tests() {
    RUN_TEST(test_sha256_self_check);
    RUN_TEST(test_parity_profiles);
    RUN_TEST(test_parity_prng_streams);
    RUN_TEST(test_parity_prng_range);
    RUN_TEST(test_parity_xor_and_expected_and_phase_tables);
    RUN_TEST(test_parity_frames_2000);
    RUN_TEST(test_parity_campaigns_full_cases);
    RUN_TEST(test_parity_campaign_digests);
    RUN_TEST(test_parity_oracle_matrix);
    RUN_TEST(test_parity_heartbeat);
    RUN_TEST(test_parity_heartbeat_loss_sequences);
    RUN_TEST(test_parity_reply_diag_cases);
    RUN_TEST(test_parity_ddmin_golden_consistency);
}
