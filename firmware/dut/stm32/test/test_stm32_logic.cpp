// Host test of the Nucleo DUT logic (af_stm32_logic.h): I2C slave staging, SPI byte pipeline vs an emulated STM32 SPI
// TX-buffer/shift-register, heartbeat gate. Plain C++11. Build/run (from firmware/dut/stm32):
//   g++ -std=c++11 -Wall -Wextra -Isrc -I../common -I../avr/src -o /tmp/t_stm32 test/test_stm32_logic.cpp && /tmp/t_stm32
// Evidence: HOST_TESTED logic only. Registers, ISR timing, real SPI/I2C hardware behaviour are NOT tested.
#include <stdio.h>
#include "af_stm32_logic.h"
#include "af_trigger_frames.h"
static int g_fail = 0, g_checks = 0;
#define CHECK(c) do { ++g_checks; if (!(c)) { ++g_fail; printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #c); } } while (0)

static uint8_t mk(uint8_t* f, uint8_t cmd, uint8_t len, uint16_t seq, uint8_t fill) {
    uint8_t n = 0; f[n++] = 0xA5; f[n++] = cmd; f[n++] = len; f[n++] = (uint8_t)seq; f[n++] = (uint8_t)(seq >> 8);
    for (uint8_t i = 0; i < len; ++i) f[n++] = (uint8_t)(fill + i);
    uint8_t x = 0; for (uint8_t i = 1; i < n; ++i) x ^= f[i]; f[n] = x; return (uint8_t)(n + 1);
}
static void patch(uint8_t* r, uint8_t n) { if (n == 11 && r[0] == 0x5B) { r[6] |= 2; uint8_t x = 0; for (int i = 1; i <= 9; ++i) x ^= r[i]; r[10] = x; } }

// ---------------- I2C ----------------
static void test_i2c() {
    AfState st = {}; af_state_boot(st);
    AfI2cSlaveLogic<16> L(&st, 0, 3000); L.set_patch(patch);
    uint8_t f[64]; uint32_t t = 1000;
    const uint8_t* r = L.on_read_start();                       // nothing staged
    CHECK(r[0] == 0xFF && r[3] == 0xFF && r[31] == 0xFF);
    uint8_t n = mk(f, 1, 4, 0x0102, 0x10); L.on_write(f, n, t);
    CHECK(L.staged());
    r = L.on_read_start();
    CHECK(r[0] == 0x5A && r[1] == 0x02 && r[2] == 0x01 && r[3] == 0x00 && r[4] == 0x00 && r[31] == 0x00);   // ACK + 0 pad
    CHECK(!L.staged());
    r = L.on_read_start(); CHECK(r[0] == 0xFF);                // one read only
    // EMPTY frame (LEN=0) accepted
    n = mk(f, 1, 0, 7, 0); CHECK(n == 6); L.on_write(f, n, t += 10); r = L.on_read_start(); CHECK(r[0] == 0x5A && r[3] == 0);
    // stale reply cleared by next write
    n = mk(f, 1, 1, 9, 0); L.on_write(f, n, t += 10); CHECK(L.staged());
    n = mk(f, 1, 1, 10, 0); L.on_write(f, n, t += 10); r = L.on_read_start(); CHECK(r[1] == 10 && L.stale_cleared() == 1);
    // overlength 24 > 16 -> NAK_LENGTH(2)
    n = mk(f, 1, 24, 11, 0); L.on_write(f, n, t += 10); r = L.on_read_start(); CHECK(r[0] == 0x5A && r[3] == 0x02);
    // parser resync: after the discard, a >=3 ms gap then a valid frame is accepted
    n = mk(f, 1, 2, 12, 0); L.on_write(f, n, t += 5000); r = L.on_read_start(); CHECK(r[1] == 12 && r[3] == 0);
    // bad checksum -> NAK 3
    n = mk(f, 1, 2, 13, 0); f[n - 1] ^= 0xFF; L.on_write(f, n, t += 5000); r = L.on_read_start(); CHECK(r[3] == 0x03);
    // DIAG: 11 bytes, flags bit1 patched, xor valid
    n = mk(f, 2, 0, 0x0A0B, 0); L.on_write(f, n, t += 5000); r = L.on_read_start();
    CHECK(r[0] == 0x5B && r[1] == 0x0B && r[2] == 0x0A && r[4] == 1 && (r[6] & 2) && r[11] == 0);
    { uint8_t x = 0; for (int i = 1; i <= 9; ++i) x ^= r[i]; CHECK(x == r[10]); }
}
static void test_i2c_faults() {
    for (uint8_t fault = 1; fault <= 5; ++fault) {
        AfState st = {}; af_state_boot(st);
        AfI2cSlaveLogic<16> L(&st, fault, 3000);
        uint8_t f[64]; uint8_t n = af_build_trigger(fault, 16, 0x1234, f);
        L.on_write(f, n, 1000);
        if (fault == 3) { CHECK(L.pending_effect() == AF_FX_NONE); L.tick(1000 + 31000); }
        const uint8_t fx = L.pending_effect();
        CHECK(fx != AF_FX_NONE && L.busy());
        CHECK(st.fault_count == 1 && st.fault_seq == 0x1234);       // recorded BEFORE acting
        const uint8_t* r = L.on_read_start(); CHECK(r[0] == 0xFF);  // busy: reads give FF
        uint8_t g[64]; uint8_t m = af_build_trigger(0, 16, 1, g);   // ignored while busy
        uint8_t ok[16]; uint8_t k = mk(ok, 1, 1, 5, 0); L.on_write(ok, k, 2000); (void)g; (void)m;
        CHECK(L.ignored_busy() == 1 && st.fault_count == 1);
        L.effect_done();
        CHECK(!L.busy());
        if (fault == 2) { r = L.on_read_start(); CHECK(r[0] == 0x5A && r[3] == 0x03); }   // F2 NAK after stall
        else { r = L.on_read_start(); CHECK(r[0] == 0xFF); }
    }
}
// ---------------- SPI pipeline vs STM32 SPI emulation ----------------
// Emulates: DR write -> TX buffer; at start of each byte buffer -> shift (TXE=1 -> ISR writes next); master sees shift.
struct SpiHw {
    AfSpiPipe<32>& p; uint8_t txbuf; bool txfull; bool spe; int underruns; uint32_t now;
    explicit SpiHw(AfSpiPipe<32>& pp) : p(pp), txbuf(0), txfull(false), spe(false), underruns(0), now(5000000) {}
    void fall() { txbuf = p.cs_fall(); txfull = true; spe = true; }
    uint8_t byte(uint8_t mosi) {
        if (!txfull) ++underruns;
        const uint8_t shift = txbuf; txfull = false;               // byte start: TX buffer -> shift register, TXE=1
        txbuf = p.txe(); txfull = true;                            // TXE ISR loads next byte
        p.rxne(mosi);                                              // byte end: RXNE ISR
        return shift;
    }
    uint8_t rise() { spe = false; return p.cs_rise(now); }
    void w(const uint8_t* f, uint8_t n) { fall(); for (uint8_t i = 0; i < n; ++i) byte(f[i]); rise(); }
    void r(uint8_t k, uint8_t* out) { fall(); for (uint8_t i = 0; i < k; ++i) out[i] = byte(0); rise(); }
};
static void test_spi() {
    AfState st = {}; af_state_boot(st);
    AfSpiPipe<32> p(&st, 0); SpiHw hw(p);
    uint8_t f[64], o[16];
    hw.r(5, o); CHECK(o[0] == 0x00 && o[1] == 0 && o[4] == 0);            // nothing staged: RDY=0
    uint8_t n = mk(f, 1, 8, 0x0203, 0x30); hw.w(f, n);
    hw.r(5, o); CHECK(o[0] == 0x01 && o[1] == 0x5A && o[2] == 0x03 && o[3] == 0x02 && o[4] == 0x00);
    hw.r(5, o); CHECK(o[0] == 0x00);                                        // one read only
    n = mk(f, 2, 0, 0x0506, 0); hw.w(f, n);                                 // DIAG: RDY + 11 = 12 bytes
    hw.r(12, o); CHECK(o[0] == 0x01 && o[1] == 0x5B && o[2] == 0x06 && o[3] == 0x05);
    { uint8_t x = 0; for (int i = 2; i <= 10; ++i) x ^= o[i]; CHECK(x == o[11]); }
    // overlength 45 -> NAK_LENGTH; W longer than 64 bytes: stored 64, no crash
    n = mk(f, 1, 45, 0x0007, 0x40); hw.w(f, n); hw.r(5, o); CHECK(o[0] == 1 && o[4] == 0x02);
    uint8_t big[100]; for (int i = 0; i < 100; ++i) big[i] = (uint8_t)(i + 1); hw.w(big, 100);
    hw.r(5, o); CHECK(o[0] == 0x00);
    // a long R read returns 0 padding past the reply
    n = mk(f, 1, 1, 0x0001, 0); hw.w(f, n); uint8_t l[16]; hw.r(14, l); CHECK(l[0] == 1 && l[5] == 0 && l[13] == 0);
    CHECK(hw.underruns == 0);
    CHECK(p.tx_index() >= 1);
}
static void test_spi_faults() {
    for (uint8_t fault = 1; fault <= 5; ++fault) {
        AfState st = {}; af_state_boot(st);
        AfSpiPipe<32> p(&st, fault); SpiHw hw(p);
        uint8_t f[64]; uint8_t n = af_build_trigger(fault, 32, 0x1234, f);
        hw.fall(); for (uint8_t i = 0; i < n; ++i) hw.byte(f[i]);
        const uint8_t fx = hw.rise();
        CHECK(fx != AF_FX_NONE && st.fault_count == 1 && st.fault_seq == 0x1234);
        uint8_t o[5]; hw.r(5, o); CHECK(o[0] == 0x00);                      // busy: RDY=0
        p.model().effect_done(hw.now);
        if (fault == 2) { hw.r(5, o); CHECK(o[0] == 1 && o[4] == 3); }
    }
}
// ---------------- heartbeat gate ----------------
static void test_hb() {
    AfHbGate g(true); uint32_t prog = 0; int toggles = 0;
    for (int t = 0; t < 10; ++t) { prog += 5; if (g.tick(prog)) ++toggles; }
    CHECK(toggles == 10 && g.level == false);                               // 10 toggles from LOW -> LOW
    int more = 0; for (int t = 0; t < 20; ++t) if (g.tick(prog)) ++more;    // main loop hung: no progress
    CHECK(more == 0 && g.skipped == 20);
    prog += 1; CHECK(g.tick(prog));                                         // resumes
    AfHbGate u(false); int tu = 0; for (int t = 0; t < 20; ++t) if (u.tick(0)) ++tu;
    CHECK(tu == 20);                                                        // ungated: survives a hung loop
    AfHbGate z(true); CHECK(!z.level);                                      // initial LOW
}
int main() {
    test_i2c(); test_i2c_faults(); test_spi(); test_spi_faults(); test_hb();
    printf("%d checks, %d failed\n", g_checks, g_fail); return g_fail ? 1 : 0;
}
