// af_spi_slave_model.h -- register-free SPI-slave transaction / response-ready model (spec 9.6.3, 19.4, NC-07).
// SCOPE: Uno-SPI is an approved scope EXTENSION (decision_log DL-SPI01); NC-13 puts SPI on the Stage 2 Nucleo.
// Arduino-free C++11, no heap, host-testable (firmware/dut/avr/test/test_uno_spi_model.cpp). The AVR glue
// (main.cpp, AF_DUT_IF=SPI) only moves bytes between SPDR / the CS pin and these methods.
//
// Bus model (controller = master, DUT = slave, mode 0, MSB first, CS active low):
//   W transaction : CS fall, N bytes of frame (first byte normally 0xA5), CS rise.
//   R transaction : CS fall, clock K bytes of 0x00, CS rise.  MISO = RDY, reply bytes..., then 0x00 padding.
//                   K = 5 for a data reply (RDY 5A SEQ_L SEQ_H STATUS); K = 12 for DIAG (RDY + 11, DL-004).
//   Classification at CS rise (documented DEVIATION from the Nucleo text "first byte 0xA5 => W"): a transaction
//   is R iff it clocked >= 1 byte and EVERY byte received was 0x00; anything else is W. Reason: a BAD_HEADER
//   mutation can corrupt the sync byte, which must still be fed to the parser, not mistaken for a read.
//   The all-zero rule cannot misfire on a valid frame (CMD is 0x01/0x02) and an R is always all-zero.
//   Response-ready (NC-07): the reply is STAGED at the CS rise that ends the W transaction (not before), exposed
//   on the NEXT R transaction, then cleared. It is also cleared (stale) when a later W starts to be processed,
//   or when older than stale_us at tick(). RDY=0x01 + reply, or RDY=0x00 and zeros if nothing is staged.
//   One-byte-lag: the byte clocked out in transfer i+1 is chosen when transfer i completes (SPDR is a single
//   buffer); byte 0 is preloaded while CS is high (preload()).
#ifndef AF_SPI_SLAVE_MODEL_H
#define AF_SPI_SLAVE_MODEL_H
#include <stdint.h>
#include "af_dut_protocol.h"

#if defined(__GNUC__)
#define AF_SPI_INLINE inline __attribute__((always_inline))
#else
#define AF_SPI_INLINE inline
#endif
namespace af_spi {
static const uint8_t  RX_CAP        = 64;      // bytes stored per transaction (overflow counted, not stored)
static const uint8_t  RDY_NONE      = 0x00;
static const uint8_t  RDY_VALID     = 0x01;
static const uint8_t  TX_LEN        = 1 + af_dut::MAX_REPLY_BYTES;   // 12 = RDY + DIAG 11
static const uint8_t  READ_LEN_DATA = 5;       // RDY + 5A SEQ_L SEQ_H STATUS
static const uint8_t  READ_LEN_DIAG = 12;      // RDY + 11 (coordinator ruling, DL-004)
#ifndef AF_SPI_STALE_US
#define AF_SPI_STALE_US 20000UL                // = profile reply timeout 20 ms (spec 8 profile table)
#endif
static const uint32_t STALE_US      = AF_SPI_STALE_US;
}  // namespace af_spi

template <uint8_t MaxPayload>
class AfSpiSlaveModel {
public:
    AfSpiSlaveModel(AfState* st, uint8_t fault)
        : parser_(st, fault, 0) { reset_(); }

    // ---- bus events -------------------------------------------------------------------------------------
    // CS fell. Called with the reply that will be shifted already preloaded.
    void cs_fall() { in_txn_ = true; rx_n_ = 0; rx_total_ = 0; nonzero_ = false; refresh_(); }

    // Byte-completion split in two so the AVR ISR can load SPDR FIRST (lookahead byte precomputed by the
    // previous call), then do the bookkeeping: `uint8_t rx = SPDR; SPDR = next_tx(); byte_rx(rx);`
    AF_SPI_INLINE uint8_t next_tx() const { return next_tx_; }
    AF_SPI_INLINE void byte_rx(uint8_t rx) {
        const uint8_t n = rx_n_;
        if (n < af_spi::RX_CAP) { rx_[n] = rx; rx_n_ = (uint8_t)(n + 1); } else ++rx_overflow_;
        if (rx_total_ != 0xFF) ++rx_total_;
        if (rx != 0) nonzero_ = true;
        next_tx_ = tx_at_((uint16_t)(rx_total_ + 1));          // byte for the completion AFTER this one
    }
    // Convenience (host tests): returns the byte that was loaded for the next transfer.
    uint8_t byte_xfer(uint8_t rx) { const uint8_t t = next_tx_; byte_rx(rx); return t; }

    // Byte to keep in SPDR while CS is high (first byte of the next transaction).
    uint8_t preload() const { return tx_at_(0); }   // valid with CS high; next_tx() is then tx[1]

    // CS rose. Classify, parse a W, stage the reply, consume on an R. Returns the pending effect (AfEffect) or
    // AF_FX_NONE. now_us = real time of the rising edge (used only for stale expiry).
    uint8_t cs_rise(uint32_t now_us) {
        in_txn_ = false;
        const uint8_t total = rx_total_;
        rx_total_ = 0;                                                  // CS high: next tx byte is tx[0]
        uint8_t fx = AF_FX_NONE;
        if (total == 0) { ++empty_txn_; }                               // CS pulse without clocks: no state change
        else if (!nonzero_) { ++reads_; read_len_last_ = total; clear_staged_(); }   // R: consume (one read only)
        else {
            ++writes_;
            clear_staged_();                                            // stale-response clearing at a new W
            if (busy_) ++ignored_busy_; else fx = parse_write_(now_us);
        }
        refresh_();
        return fx;
    }

    // Main-loop service: drop a staged reply that outlived stale_us. No-op during a transaction (SPDR/tx
    // must not change under the hardware). Returns true if a staged reply was dropped.
    bool tick(uint32_t now_us) {
        if (in_txn_ || !staged_) return false;
        if ((int32_t)(now_us - staged_us_) > (int32_t)af_spi::STALE_US)   /* signed: a clock that steps back must not look like ~4e9 us (DBG-003) */ { clear_staged_(); refresh_(); ++stale_dropped_; return true; }
        return false;
    }

    // Board glue finished a fault effect (STALL returned). Stages the deferred reply (if any).
    void effect_done(uint32_t now_us) {
        busy_ = false; fx_ = AF_FX_NONE;
        if (def_len_) { stage_(def_, def_len_, now_us); def_len_ = 0; }
        refresh_();
    }

    // Manual-trigger / test hook: feed a whole frame as if it had arrived in one W transaction.
    uint8_t inject_write(const uint8_t* f, uint8_t n, uint32_t now_us) {
        cs_fall(); for (uint8_t i = 0; i < n; ++i) (void)byte_xfer(f[i]); return cs_rise(now_us);
    }

    // DUT_WDT flag patch hook: the glue may rewrite a reply (e.g. DIAG flags bit1) as it is staged.
    typedef void (*PatchFn)(uint8_t* reply, uint8_t len);
    void set_patch(PatchFn f) { patch_ = f; }

    // ---- inspection -------------------------------------------------------------------------------------
    bool     staged() const { return staged_; }
    bool     busy() const { return busy_; }
    uint8_t  pending_effect() const { return fx_; }
    uint8_t  tx_byte(uint8_t i) const { return tx_at_(i); }
    uint8_t  rx_count() const { return rx_n_; }
    uint32_t reads() const { return reads_; }
    uint32_t writes() const { return writes_; }
    uint32_t stale_dropped() const { return stale_dropped_; }
    uint32_t rx_overflow() const { return rx_overflow_; }
    uint32_t empty_txn() const { return empty_txn_; }
    uint32_t ignored_busy() const { return ignored_busy_; }
    uint8_t  last_read_len() const { return read_len_last_; }
    const AfDutParser<MaxPayload>& parser() const { return parser_; }

private:
    AfDutParser<MaxPayload> parser_;
    uint8_t  rx_[af_spi::RX_CAP];
    uint8_t  rx_n_, rx_total_;
    bool     nonzero_, in_txn_, staged_, busy_;
    uint8_t  tx_[af_spi::TX_LEN];                   // tx_[0] = RDY, tx_[1..] = reply, rest 0
    uint8_t  def_[af_dut::MAX_REPLY_BYTES], def_len_, fx_, next_tx_;
    uint32_t staged_us_, pclk_;
    uint32_t reads_, writes_, stale_dropped_, rx_overflow_, empty_txn_, ignored_busy_;
    uint8_t  read_len_last_;
    PatchFn  patch_;

    void reset_() {
        rx_n_ = rx_total_ = 0; nonzero_ = in_txn_ = staged_ = busy_ = false; def_len_ = 0; fx_ = AF_FX_NONE;
        staged_us_ = 0; pclk_ = 0x1000; reads_ = writes_ = stale_dropped_ = rx_overflow_ = empty_txn_ = ignored_busy_ = 0;
        read_len_last_ = 0; patch_ = 0; next_tx_ = 0;
        for (uint8_t i = 0; i < af_spi::TX_LEN; ++i) tx_[i] = 0;
    }
    AF_SPI_INLINE uint8_t tx_at_(uint16_t i) const { return (i < af_spi::TX_LEN) ? tx_[i] : 0x00; }
    void refresh_() { next_tx_ = tx_at_((uint16_t)(rx_total_ + 1)); }
    void clear_staged_() { staged_ = false; for (uint8_t i = 0; i < af_spi::TX_LEN; ++i) tx_[i] = 0; }
    void stage_(const uint8_t* r, uint8_t n, uint32_t now_us) {
        for (uint8_t i = 0; i < af_spi::TX_LEN; ++i) tx_[i] = 0;
        uint8_t tmp[af_dut::MAX_REPLY_BYTES];
        for (uint8_t i = 0; i < n; ++i) tmp[i] = r[i];
        if (patch_) patch_(tmp, n);
        for (uint8_t i = 0; i < n; ++i) tx_[1 + i] = tmp[i];
        tx_[0] = af_spi::RDY_VALID; staged_ = true; staged_us_ = now_us;
    }
    // The parser is driven with a SYNTHETIC clock: all bytes of one CS-framed transaction arrive at the same
    // instant (no inter-byte timeout inside a transaction); CS rise is the end of frame, so a partial frame
    // is resolved immediately by advancing the clock past the 30 ms inter-byte timeout (F3 fires here for
    // >= 8 bytes) and a DISCARD burst ends. Real elapsed time is never fed to the parser.
    uint8_t parse_write_(uint32_t now_us) {
        uint8_t reply[af_dut::MAX_REPLY_BYTES]; uint8_t rlen = 0; uint8_t fx = AF_FX_NONE;
        for (uint8_t i = 0; i < rx_n_ && fx == AF_FX_NONE; ++i) {
            AfResult r = parser_.feed(rx_[i], pclk_);
            if (r.effect != AF_FX_NONE) { fx = r.effect; take_(r, reply, rlen); }
            else if (r.reply_len) take_(r, reply, rlen);
        }
        if (fx == AF_FX_NONE) {
            pclk_ += af_dut::INTERBYTE_TIMEOUT_US + 1;
            AfResult t = parser_.tick(pclk_);
            if (t.effect != AF_FX_NONE) { fx = t.effect; take_(t, reply, rlen); }
            pclk_ += 1;
        }
        if (fx != AF_FX_NONE) {                              // effect runs in the main loop; reply (STALL) after it
            busy_ = true; fx_ = fx; def_len_ = rlen;
            for (uint8_t i = 0; i < rlen; ++i) def_[i] = reply[i];
            return fx;
        }
        if (rlen) stage_(reply, rlen, now_us);
        return AF_FX_NONE;      // (caller refreshes next_tx_)
    }
    static void take_(const AfResult& r, uint8_t* reply, uint8_t& rlen) {
        if (!r.reply_len) return;
        for (uint8_t i = 0; i < r.reply_len; ++i) reply[i] = r.reply[i];
        rlen = r.reply_len;
    }
};
#endif
