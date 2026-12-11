// Host test of the Uno-SPI (EXTENSION, DL-SPI01) transaction / response-ready model. Plain C++11, no framework.
// Build/run (from firmware/dut/avr):
//   g++ -std=c++11 -Wall -Wextra -Isrc -I../common -o /tmp/test_uno_spi_model test/test_uno_spi_model.cpp && /tmp/test_uno_spi_model
// Evidence level: HOST_TESTED for the model logic only. AVR registers, ISR timing, MISO tri-state: NOT tested.
#include <stdio.h>
#include <string.h>
#include "af_spi_slave_model.h"
#include "af_trigger_frames.h"

static int g_fail = 0, g_checks = 0;
#define CHECK(c) do { ++g_checks; if (!(c)) { ++g_fail; printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #c); } } while (0)

typedef AfSpiSlaveModel<32> Model;

// Emulates the AVR SPI slave byte pipeline: SPDR preloaded while CS high; per byte, the master sees the
// current SPDR; at byte completion the ISR does { rx=SPDR_rx; SPDR=next_tx(); byte_rx(rx); }.
struct Bus {
    Model& m; uint8_t spdr; uint32_t now;
    Bus(Model& mm) : m(mm), spdr(mm.preload()), now(1000000) {}
    uint8_t w(const uint8_t* f, uint8_t n) {              // W transaction; returns pending effect
        m.cs_fall();
        for (uint8_t i = 0; i < n; ++i) { spdr = m.next_tx(); m.byte_rx(f[i]); }
        uint8_t fx = m.cs_rise(now); spdr = m.preload(); return fx;
    }
    void r(uint8_t k, uint8_t* out) {                     // R transaction of k zero bytes; out[i] = MISO byte i
        spdr = m.preload();                               // value present at CS fall
        m.cs_fall();
        for (uint8_t i = 0; i < k; ++i) { out[i] = spdr; spdr = m.next_tx(); m.byte_rx(0x00); }
        m.cs_rise(now); spdr = m.preload();
    }
    void gap(uint32_t us) { now += us; if (m.tick(now)) spdr = m.preload(); }
};

static uint8_t xr(const uint8_t* b, uint8_t n) { uint8_t x = 0; for (uint8_t i = 0; i < n; ++i) x ^= b[i]; return x; }
static uint8_t mk(uint8_t* f, uint8_t cmd, uint8_t len, uint16_t seq, uint8_t fill) {
    uint8_t n = 0; f[n++] = 0xA5; f[n++] = cmd; f[n++] = len; f[n++] = (uint8_t)seq; f[n++] = (uint8_t)(seq >> 8);
    for (uint8_t i = 0; i < len; ++i) f[n++] = (uint8_t)(fill + i);
    f[n] = xr(f + 1, n - 1); return (uint8_t)(n + 1);
}
static bool allz(const uint8_t* b, uint8_t n) { for (uint8_t i = 0; i < n; ++i) if (b[i]) return false; return true; }

static void t_basic_write_then_read() {
    AfState st; st.magic = 0; af_state_boot(st);
    Model m(&st, 0); Bus b(m); uint8_t f[64], o[16];
    b.r(5, o); CHECK(allz(o, 5));                                  // nothing staged: RDY=0 + zeros
    const uint8_t n = mk(f, 0x01, 4, 0x0102, 0x40);
    CHECK(b.w(f, n) == AF_FX_NONE);
    CHECK(m.staged() && b.spdr == 0x01);                           // staged AFTER cs rise, RDY preloaded
    b.gap(1000); b.r(5, o);
    CHECK(o[0] == 0x01 && o[1] == 0x5A && o[2] == 0x02 && o[3] == 0x01 && o[4] == 0x00);
    CHECK(!m.staged());
    b.r(5, o); CHECK(allz(o, 5));                                  // cleared after one read
    CHECK(m.reads() == 3 && m.writes() == 1);
}
static void t_reply_not_visible_during_write() {
    AfState st; st.magic = 0; af_state_boot(st);
    Model m(&st, 0); Bus b(m); uint8_t f[64];
    const uint8_t n = mk(f, 0x01, 0, 7, 0);
    b.spdr = m.preload(); m.cs_fall();
    for (uint8_t i = 0; i < n; ++i) { CHECK(m.next_tx() == 0x00); m.byte_rx(f[i]); }   // MISO all zero during W
    m.cs_rise(1); CHECK(m.staged());
}
static void t_diag_12() {
    AfState st; st.magic = 0; af_state_boot(st); af_state_boot(st);   // boot=2
    Model m(&st, 3); Bus b(m); uint8_t f[64], o[16];
    const uint8_t n = mk(f, 0x02, 0, 0x0A0B, 0);
    b.w(f, n); b.gap(1000); b.r(af_spi::READ_LEN_DIAG, o);
    CHECK(o[0] == 0x01 && o[1] == 0x5B && o[2] == 0x0B && o[3] == 0x0A && o[4] == 0x00);
    CHECK(o[5] == 2 && o[6] == 0 && o[7] == 0x01 && o[8] == 0 && o[9] == 0 && o[10] == 0);
    CHECK(o[11] == xr(o + 2, 9));                                  // XOR over reply bytes 1..9 = o[2..10]
    CHECK(af_spi::READ_LEN_DIAG == 12 && af_spi::TX_LEN == 12);
    b.r(12, o); CHECK(allz(o, 12));
}
static void t_data_read_longer_pads_zero() {
    AfState st; st.magic = 0; af_state_boot(st); Model m(&st, 0); Bus b(m); uint8_t f[64], o[16];
    b.w(f, mk(f, 0x01, 2, 5, 9)); b.r(8, o);
    CHECK(o[0] == 1 && o[1] == 0x5A && o[5] == 0 && o[6] == 0 && o[7] == 0);
}
static void t_stale_expiry() {
    AfState st; st.magic = 0; af_state_boot(st); Model m(&st, 0); Bus b(m); uint8_t f[64], o[16];
    b.w(f, mk(f, 0x01, 0, 1, 0));
    b.gap(af_spi::STALE_US - 1); CHECK(m.staged() && b.spdr == 1);
    b.gap(2); CHECK(!m.staged() && b.spdr == 0 && m.stale_dropped() == 1);
    b.r(5, o); CHECK(allz(o, 5));
}
static void t_new_write_clears_unread() {
    AfState st; st.magic = 0; af_state_boot(st); Model m(&st, 0); Bus b(m); uint8_t f[64], o[16];
    b.w(f, mk(f, 0x01, 0, 0x11, 0));
    const uint8_t junk[3] = {0x5A, 0x01, 0x02};                    // BAD_HEADER-like: nonzero, parser hunts, no reply
    b.w(junk, 3);
    CHECK(!m.staged()); b.r(5, o); CHECK(allz(o, 5));              // old reply gone (stale clearing), none new
    b.w(f, mk(f, 0x01, 0, 0x22, 0)); b.w(f, mk(f, 0x01, 0, 0x33, 0)); b.r(5, o);
    CHECK(o[0] == 1 && o[2] == 0x33);                               // only the newest reply is exposed
}
static void t_classification() {
    AfState st; st.magic = 0; af_state_boot(st); Model m(&st, 0); Bus b(m); uint8_t f[64], o[16];
    b.w(f, mk(f, 0x01, 0, 1, 0)); b.m.cs_fall(); b.m.cs_rise(1);   // CS pulse with no clocks: no change
    CHECK(m.staged() && m.empty_txn() == 1);
    uint8_t z[40]; memset(z, 0, sizeof z); b.w(z, 40);              // all-zero = read, even if long (consumes)
    CHECK(!m.staged() && m.reads() == 1 && m.writes() == 1);
    uint8_t bad[6]; mk(bad, 0x01, 0, 1, 0); bad[0] = 0xB5;          // corrupt sync, still a W (parser hunts)
    b.w(bad, 6); CHECK(m.writes() == 2 && !m.staged());
    (void)o;
}
static void t_overlength_nak_and_discard_resync() {
    AfState st; st.magic = 0; af_state_boot(st); Model m(&st, 0); Bus b(m); uint8_t f[64], o[16];
    uint8_t n = mk(f, 0x01, 33, 0x44, 1);                          // LEN 33 > 32: NAK_LEN, DISCARD
    b.w(f, n); b.r(5, o); CHECK(o[0] == 1 && o[1] == 0x5A && o[2] == 0x44 && o[4] == 0x02);
    b.w(f, mk(f, 0x01, 0, 0x45, 0)); b.r(5, o);                    // CS rise ended the discard burst
    CHECK(o[0] == 1 && o[2] == 0x45 && o[4] == 0x00);
}
static void t_bad_xor_nak() {
    AfState st; st.magic = 0; af_state_boot(st); Model m(&st, 0); Bus b(m); uint8_t f[64], o[16];
    uint8_t n = mk(f, 0x01, 2, 0x66, 1); f[n - 1] ^= 0xFF; b.w(f, n); b.r(5, o);
    CHECK(o[0] == 1 && o[4] == 0x03);
}
static void t_rx_overflow() {
    AfState st; st.magic = 0; af_state_boot(st); Model m(&st, 0); Bus b(m); uint8_t big[100];
    for (int i = 0; i < 100; ++i) big[i] = (uint8_t)(0x30 + i);
    b.w(big, 100); CHECK(m.rx_overflow() == 36 && !m.staged());   // 64 stored, 36 counted; no reply, no crash
}
static void t_fault(uint8_t fault, uint8_t expect_fx, bool reply_after_effect) {
    AfState st; st.magic = 0; af_state_boot(st); Model m(&st, fault); Bus b(m); uint8_t f[64], o[16];
    uint8_t n = af_build_trigger(fault, 32, 0x1234, f);
    uint8_t fx = b.w(f, n);
    CHECK(fx == expect_fx);
    CHECK(st.fault_count == 1 && st.fault_seq == 0x1234);          // recorded BEFORE acting (D-19)
    CHECK(m.busy());
    b.r(5, o); CHECK(allz(o, 5));                                  // busy: reads return RDY=0 (like a hung loop)
    uint8_t g[64]; uint8_t gn = mk(g, 0x01, 0, 0x77, 0);
    b.w(g, gn); CHECK(m.ignored_busy() == 1 && st.fault_count == 1);
    if (expect_fx == AF_FX_STALL_2000MS) {                          // glue: stall done -> deferred NAK is staged
        m.effect_done(b.now); b.spdr = m.preload(); b.r(5, o);
        CHECK(reply_after_effect && o[0] == 1 && o[2] == 0x34 && o[3] == 0x12 && o[4] == 0x03);
    } else CHECK(!reply_after_effect);
}
static void t_faults_inert_when_clean() {
    for (uint8_t k = 1; k <= 5; ++k) {                              // trigger frames on an F0 build: no effect
        AfState st; st.magic = 0; af_state_boot(st); Model m(&st, 0); Bus b(m); uint8_t f[64];
        uint8_t n = af_build_trigger(k, 32, 0x1234, f);
        CHECK(b.w(f, n) == AF_FX_NONE && st.fault_count == 0 && !m.busy());
    }
}
static void t_f3_needs_8_bytes() {
    AfState st; st.magic = 0; af_state_boot(st); Model m(&st, 3); Bus b(m); uint8_t f[64];
    uint8_t n = af_build_trigger(3, 32, 0x1234, f); CHECK(n == 8);
    uint8_t part[7]; memcpy(part, f, 7);
    CHECK(b.w(part, 7) == AF_FX_NONE && st.fault_count == 0);       // 7 bytes: below the F3 threshold
}
static void t_lookahead_matches_direct_indexing() {
    AfState st; st.magic = 0; af_state_boot(st); Model m(&st, 0); Bus b(m); uint8_t f[64], o[16];
    b.w(f, mk(f, 0x02, 0, 0x0102, 0));
    uint8_t ref[12]; for (uint8_t i = 0; i < 12; ++i) ref[i] = m.tx_byte(i);
    b.r(12, o); CHECK(memcmp(o, ref, 12) == 0);
    b.w(f, mk(f, 0x02, 0, 0x0103, 0)); uint8_t o2[20]; b.r(14, o2);   // over-read: 0x00 beyond TX_LEN
    CHECK(o2[12] == 0 && o2[13] == 0 && o2[0] == 1);
}
static void t_patch_hook() {
    AfState st; st.magic = 0; af_state_boot(st); Model m(&st, 0); Bus b(m); uint8_t f[64], o[16];
    struct P { static void fn(uint8_t* r, uint8_t n) { if (n == 11) { r[6] |= 2; uint8_t x = 0; for (int i = 1; i <= 9; ++i) x ^= r[i]; r[10] = x; } } };
    m.set_patch(P::fn); b.w(f, mk(f, 0x02, 0, 1, 0)); b.r(12, o);
    CHECK((o[7] & 2) == 2 && o[11] == xr(o + 2, 9));
}

int main() {
    t_basic_write_then_read(); t_reply_not_visible_during_write(); t_diag_12(); t_data_read_longer_pads_zero();
    t_stale_expiry(); t_new_write_clears_unread(); t_classification(); t_overlength_nak_and_discard_resync();
    t_bad_xor_nak(); t_rx_overflow();
    t_fault(1, AF_FX_HANG, false); t_fault(2, AF_FX_STALL_2000MS, true); t_fault(3, AF_FX_HANG, false);
    t_fault(4, AF_FX_HANG, false); t_fault(5, AF_FX_RESET, false);
    t_faults_inert_when_clean(); t_f3_needs_8_bytes(); t_lookahead_matches_direct_indexing(); t_patch_hook();
    printf("test_uno_spi_model: %d checks, %d failed\n", g_checks, g_fail);
    return g_fail ? 1 : 0;
}
