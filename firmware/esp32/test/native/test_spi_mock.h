// Mock SPI slave implementing the NC-07 response-ready model (host test only). Virtual clock `t` is advanced by delay_us/xfer.
#pragma once
#include "test_common.h"
#include "transport/spi_transport.h"
#include <vector>

struct MockSpiSlave : transport::SpiBus {
    enum Mode { HEALTHY, ABSENT_FF, STUCK_LOW, JUNK_NOT_READY, NO_CLEAR, BAD_DIAG, GARBAGE_RDY, SILENT_NO_STAGE, BAD_REPLY_BYTES } mode = HEALTHY;
    uint64_t t = 0; uint32_t hz = 0; bool opened = false, cs_low = false, fail_xfer = false;
    uint32_t stage_delay_us = 0, expire_us = 100000, boot = 0x0102;
    // trace
    int n_cs_assert = 0, n_xfers = 0, n_w = 0, n_r = 0, violations = 0; std::vector<size_t> r_lens; std::vector<uint8_t> last_w;
    // slave state
    bool staged = false; uint8_t buf[16]; size_t buf_n = 0; uint64_t ready_at = 0, stage_at = 0; bool in_w = false; std::vector<uint8_t> cur;

    bool open(uint32_t f) override { hz = f; opened = true; return true; }
    void close() override { opened = false; }
    void cs(bool a) override {
        if (a) { if (cs_low) ++violations; cs_low = true; ++n_cs_assert; cur.clear(); in_w = false; }
        else {   // CS rising edge: a completed W stages its response now (NC-07)
            if (!cs_low) ++violations; cs_low = false;
            if (in_w) stage_(); }
    }
    void delay_us(uint32_t us) override { t += us; }
    uint64_t now_us() override { return t; }
    bool xfer(const uint8_t* tx, uint8_t* rx, size_t n) override {
        if (!cs_low || !opened) ++violations;                 // data may only move while CS is low
        ++n_xfers; if (fail_xfer) return false;
        if (n > 0 && tx[0] == 0xA5) {                          // W transaction
            ++n_w; in_w = true; staged = false; cur.assign(tx, tx + n); last_w = cur;   // CS-fall of a new W discards stale staged data
            if (rx) memset(rx, 0xFF, n);
        } else {                                               // R transaction
            ++n_r; r_lens.push_back(n);
            uint8_t out[16]; memset(out, 0, sizeof out);
            if (mode == ABSENT_FF) memset(out, 0xFF, sizeof out);
            else if (mode == STUCK_LOW) {}
            else if (mode == JUNK_NOT_READY) { out[1] = 0x12; }
            else if (mode == GARBAGE_RDY) { out[0] = 0x02; }
            else if (staged && t >= ready_at && t < stage_at + expire_us) {
                out[0] = 1; memcpy(out + 1, buf, buf_n);
                if (mode != NO_CLEAR) staged = false;           // single-read semantics
            } else if (staged && t >= stage_at + expire_us) staged = false;   // expiry
            if (rx) memcpy(rx, out, n);
        }
        t += ((uint64_t)n * 8u * 1000000u) / hz; return true;
    }
    void stage_() {
        in_w = false; if (cur.size() < 6 || mode == SILENT_NO_STAGE || mode == ABSENT_FF || mode == STUCK_LOW) return;
        const uint8_t cmd = cur[1], sl = cur[3], sh = cur[4];
        if (cmd == 0x02) {
            uint8_t d[11] = {0x5B, sl, sh, 0, (uint8_t)boot, (uint8_t)(boot >> 8), 0x01, 3, 0x34, 0x12, 0};
            uint8_t x = 0; for (int i = 1; i < 10; ++i) x ^= d[i]; d[10] = x; if (mode == BAD_DIAG) d[10] ^= 0x55;
            memcpy(buf, d, 11); buf_n = 11;
        } else {
            const uint8_t r[4] = {mode == BAD_REPLY_BYTES ? (uint8_t)0x77 : (uint8_t)0x5A, sl, sh, 0}; memcpy(buf, r, 4); buf_n = 4;
        }
        staged = true; stage_at = t; ready_at = t + stage_delay_us;
    }
};
