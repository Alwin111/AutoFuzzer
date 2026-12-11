#include "spi_transport.h"
#include "core/frame.h"
#include "config/profiles.h"
#include "config/pins.h"
#include <string.h>

namespace transport {
// SPI bus pins must not collide with the other controller peripherals (OLED I2C 21/22, UART2 16/17, LEDs, buttons, ...).
// pins.h already proves global uniqueness; restate the SPI-specific facts here so a pin edit fails to compile.
static_assert(pins::SPI_SCK != pins::I2C_SDA && pins::SPI_SCK != pins::I2C_SCL && pins::SPI_MOSI != pins::I2C_SDA && pins::SPI_MISO != pins::I2C_SCL &&
              pins::SPI_CS != pins::I2C_SDA && pins::SPI_CS != pins::I2C_SCL, "SPI pins collide with the OLED I2C bus");
static_assert(!pins::forbidden(pins::SPI_SCK) && !pins::forbidden(pins::SPI_MISO) && !pins::forbidden(pins::SPI_MOSI) && !pins::forbidden(pins::SPI_CS),
              "SPI pin on the avoid list");

uint32_t spi_max_claimable_hz(uint32_t fs) {
    if (fs == 0) return 100000u;
    const uint32_t q = fs / 4u;
    if (q >= 4000000u) return 4000000u;
    if (q >= 2000000u) return 2000000u;
    if (q >= 1000000u) return 1000000u;
    return q;
}
bool spi_clock_permitted(uint32_t hz, uint32_t fs) { return hz >= 1000u && hz <= spi_max_claimable_hz(fs); }

const char* spi_status_name(SpiStatus s) {
    switch (s) {
        case SpiStatus::OK: return "ok"; case SpiStatus::NOT_BEGUN: return "not_begun"; case SpiStatus::BAD_ARG: return "bad_arg";
        case SpiStatus::CLOCK_REFUSED: return "clock_refused"; case SpiStatus::BUS_OPEN_FAIL: return "bus_open_fail";
        case SpiStatus::BUS_XFER_FAIL: return "bus_xfer_fail"; case SpiStatus::MISO_ALL_FF: return "miso_all_ff";
        case SpiStatus::MISO_ALL_00: return "miso_all_00"; case SpiStatus::NO_READY: return "no_ready";
        case SpiStatus::BAD_REPLY: return "bad_reply"; case SpiStatus::STALE_NOT_CLEARED: return "stale_not_cleared";
    }
    return "unknown";
}
Status spi_status_to_transport(SpiStatus s) {
    switch (s) {
        case SpiStatus::OK: return Status::OK;
        case SpiStatus::NOT_BEGUN: return Status::NOT_BEGUN;
        case SpiStatus::BAD_ARG: case SpiStatus::CLOCK_REFUSED: return Status::BAD_ARG;
        case SpiStatus::MISO_ALL_FF: case SpiStatus::MISO_ALL_00: case SpiStatus::NO_READY: return Status::SLAVE_ABSENT;
        default: return Status::BUS_ERROR;
    }
}

static bool all_eq(const uint8_t* b, size_t n, uint8_t v) { for (size_t i = 0; i < n; ++i) if (b[i] != v) return false; return true; }

void SpiTransport::reset_() {
    begun_ = preflight_ok_ = pending_ = pending_diag_ = false; hz_ = 0; pf_boot_ = 0; tx_end_us_ = next_read_us_ = window_end_us_ = 0;
    reads_ = 0; err_ = Status::OK; spi_ = SpiStatus::NOT_BEGUN; memset(&st_, 0, sizeof(st_));
}

bool SpiTransport::xfer_txn_(const uint8_t* tx, uint8_t* rx, size_t n) {
    bus_->cs(true); bus_->delay_us(AF_SPI_CS_SETUP_US);
    const bool ok = bus_->xfer(tx, rx, n);
    bus_->delay_us(AF_SPI_CS_HOLD_US); bus_->cs(false);          // always release CS, even after a failed transfer
    bus_->delay_us(AF_SPI_CS_IDLE_US);
    return ok;
}

Status SpiTransport::begin(const Profile&) {
    if (!bus_) return Status::NOT_IMPLEMENTED;
    if (begun_) bus_->close();
    const uint32_t keep_pf = st_.preflight_runs; reset_(); st_.preflight_runs = keep_pf;
    if (!spi_clock_permitted(AF_SPI_CLOCK_HZ, AF_SPI_ANALYZER_FS_HZ)) return fail_(SpiStatus::CLOCK_REFUSED);
    hz_ = AF_SPI_CLOCK_HZ;
    if (!bus_->open(hz_)) return fail_(SpiStatus::BUS_OPEN_FAIL);
    begun_ = true;
    SpiStatus s = SpiStatus::OK;
    for (uint8_t i = 0; i < kPreflightTries; ++i) { s = preflight(); if (s == SpiStatus::OK) break; }
    if (s != SpiStatus::OK) return fail_(s);          // bus stays open, preflight_ok_ false: send() refuses
    spi_ = SpiStatus::OK; return err_ = Status::OK;
}
void SpiTransport::end() { if (bus_ && begun_) bus_->close(); begun_ = false; preflight_ok_ = false; pending_ = false; }

SpiStatus SpiTransport::preflight() {
    if (!bus_ || !begun_) return SpiStatus::NOT_BEGUN;
    ++st_.preflight_runs; preflight_ok_ = false; pending_ = false;
    uint8_t zeros[kDiagRead]; memset(zeros, 0, sizeof(zeros)); uint8_t rx[kDiagRead];
    // 1. idle read: nothing has been written, so a healthy slave answers RDY=0x00. All 0xFF = absent / pulled-up MISO.
    if (!xfer_txn_(zeros, rx, kReplyRead)) return spi_ = SpiStatus::BUS_XFER_FAIL;
    if (all_eq(rx, kReplyRead, 0xFF)) return spi_ = SpiStatus::MISO_ALL_FF;
    if (rx[0] == 0x01) {   // stale reply left from an earlier session: consume it once, then it must be gone
        if (!xfer_txn_(zeros, rx, kReplyRead)) return spi_ = SpiStatus::BUS_XFER_FAIL;
    }
    // 2. DIAG exchange: W(DIAG request), wait the gap, read RDY+11 within the staging window.
    uint8_t f[8]; const size_t n = frame_build_diag_request(f, 0xFFFE);
    if (!xfer_txn_(f, nullptr, n)) return spi_ = SpiStatus::BUS_XFER_FAIL;
    ++st_.w_count;
    const uint64_t t_end = bus_->now_us(), limit = t_end + AF_SPI_STAGE_WINDOW_US;
    bus_->delay_us(kReplyGapUs);
    Diag d; bool got = false, all00 = true; SpiStatus last = SpiStatus::NO_READY;
    for (uint8_t i = 0; i < kMaxReads; ++i) {
        if (!xfer_txn_(zeros, rx, kDiagRead)) return spi_ = SpiStatus::BUS_XFER_FAIL;
        ++st_.r_count;
        if (all_eq(rx, kDiagRead, 0xFF)) return spi_ = SpiStatus::MISO_ALL_FF;
        if (rx[0] == 0x01) { got = true; last = frame_parse_diag(rx + 1, AF_DIAG_REPLY_LEN, d) ? SpiStatus::OK : SpiStatus::BAD_REPLY; break; }
        if (rx[0] != 0x00) { last = SpiStatus::BAD_REPLY; break; }          // RDY must be 0 or 1
        all00 = all00 && all_eq(rx, kDiagRead, 0x00);
        if (bus_->now_us() >= limit) break;
        bus_->delay_us(kReadGapUs);
    }
    if (last == SpiStatus::BAD_REPLY) return spi_ = last;
    if (!got) return spi_ = all00 ? SpiStatus::MISO_ALL_00 : SpiStatus::NO_READY;   // never ready: stuck-low MISO or silent slave
    if (last != SpiStatus::OK) return spi_ = last;
    pf_boot_ = d.boot;
    // 3. NC-07 stale clearing: a second read must report nothing staged.
    if (!xfer_txn_(zeros, rx, kReplyRead)) return spi_ = SpiStatus::BUS_XFER_FAIL;
    ++st_.r_count;
    if (rx[0] != 0x00) return spi_ = SpiStatus::STALE_NOT_CLEARED;
    preflight_ok_ = true; return spi_ = SpiStatus::OK;
}

Status SpiTransport::write_(const uint8_t* b, size_t n, uint64_t now_us, bool diag) {
    if (!bus_) return Status::NOT_IMPLEMENTED;
    if (!begun_ || !preflight_ok_) { spi_ = SpiStatus::NOT_BEGUN; return err_ = Status::NOT_BEGUN; }
    if (b == nullptr || n == 0 || n > AF_FRAME_BUF) return fail_(SpiStatus::BAD_ARG);
    pending_ = false;
    if (!xfer_txn_(b, nullptr, n)) return fail_(SpiStatus::BUS_XFER_FAIL);
    ++st_.w_count;
    // CS rising edge = setup + wire time + hold after `now_us` (computed, so the timeout origin is deterministic)
    const uint64_t wire = ((uint64_t)n * 8u * 1000000u + hz_ - 1u) / hz_;
    tx_end_us_ = now_us + AF_SPI_CS_SETUP_US + wire + AF_SPI_CS_HOLD_US;
    pending_ = true; pending_diag_ = diag; reads_ = 0;
    next_read_us_ = tx_end_us_ + kReplyGapUs; window_end_us_ = tx_end_us_ + AF_SPI_STAGE_WINDOW_US;
    spi_ = SpiStatus::OK; return err_ = Status::OK;
}
Status SpiTransport::send(const uint8_t* b, size_t n, uint64_t now_us) { return write_(b, n, now_us, false); }
Status SpiTransport::send_diag(uint16_t seq, uint64_t now_us) {
    uint8_t f[8]; const size_t n = frame_build_diag_request(f, seq); return write_(f, n, now_us, true);
}

PollKind SpiTransport::poll(uint64_t now_us, Reply& r, Diag& d) {
    if (!bus_ || !pending_ || now_us < next_read_us_) return PollKind::NONE;
    const size_t want = pending_diag_ ? kDiagRead : kReplyRead;
    uint8_t zeros[kDiagRead]; memset(zeros, 0, sizeof(zeros)); uint8_t rx[kDiagRead];
    if (!xfer_txn_(zeros, rx, want)) { pending_ = false; fail_(SpiStatus::BUS_XFER_FAIL); return PollKind::ERROR; }
    ++st_.r_count; ++reads_;
    if (all_eq(rx, want, 0xFF)) {          // preflight passed earlier, so this is a slave that vanished: transport error, not a DUT outcome
        pending_ = false; ++st_.absent_count; fail_(SpiStatus::MISO_ALL_FF); return PollKind::ERROR;
    }
    if (rx[0] == 0x00) {                   // nothing staged (yet). Re-read inside the bounded staging window, then conclude "no reply".
        if (now_us >= window_end_us_ || reads_ >= kMaxReads) pending_ = false;
        else next_read_us_ = now_us + kReadGapUs;
        return PollKind::NONE;
    }
    pending_ = false;
    if (pending_diag_) {
        d.valid = false;
        if (rx[0] == 0x01 && frame_parse_diag(rx + 1, AF_DIAG_REPLY_LEN, d)) return PollKind::DIAG;
        ++st_.malformed_count; return PollKind::MALFORMED;
    }
    r.valid = false;
    if (spi_interpret_reply(rx, want, r) == ReadKind::REPLY) { r.t_rx_us = now_us; return PollKind::REPLY; }
    ++st_.malformed_count; return PollKind::MALFORMED;
}
}  // namespace transport
