// af_stm32_logic.h -- register-free, Arduino-free logic shared by the Nucleo DUT glue (host-testable).
//   * AfI2cSlaveLogic : I2C slave write/read staging model (spec 9.4.3, 9.6.4, 19.4; mirrors the AVR DUT semantics)
//   * AfSpiPipe       : STM32 SPI-slave byte pipeline bookkeeping on top of AfSpiSlaveModel (NC-07)
//   * AfHbGate        : heartbeat toggle policy for the timer-ISR heartbeat (spec 9.4.1/9.4.2/19.6)
// C++11, no heap, no exceptions. Host test: firmware/dut/stm32/test/test_stm32_logic.cpp.
// Evidence level: HOST_TESTED (logic only). Registers, ISR timing and bus behaviour are NOT tested.
#ifndef AF_STM32_LOGIC_H
#define AF_STM32_LOGIC_H
#include <stdint.h>
#include "af_dut_protocol.h"
#include "af_spi_slave_model.h"      // from firmware/dut/avr/src (register-free; -I../avr/src), unmodified

// ---------------------------------------------------------------------------------------------------------------
// I2C slave logic. The glue calls on_write() at STOP (or repeated START) with the bytes of ONE write transaction,
// on_read_start() at the address match of a read, tick() from the main loop, effect_done() after a fault effect.
// All calls must be mutually exclusive (ISR context or interrupts masked).
template <uint8_t MaxPayload>
class AfI2cSlaveLogic {
public:
    static const uint8_t TX_LEN = 32;                 // bytes handed to the read ISR; longer reads repeat the last byte
    typedef void (*PatchFn)(uint8_t* reply, uint8_t len);

    AfI2cSlaveLogic(AfState* st, uint8_t fault, uint32_t gap_us)
        : parser_(st, fault, gap_us), busy_(false), fx_(AF_FX_NONE), def_len_(0), rlen_(0), patch_(0),
          writes_(0), reads_(0), reads_none_(0), ignored_busy_(0), stale_cleared_(0) {
        for (uint8_t i = 0; i < af_dut::MAX_REPLY_BYTES; ++i) rep_[i] = def_[i] = 0;
        for (uint8_t i = 0; i < TX_LEN; ++i) tx_[i] = 0xFF;
    }
    void set_patch(PatchFn f) { patch_ = f; }

    // One complete write transaction. All bytes share one timestamp (a write is atomic on the bus).
    void on_write(const uint8_t* b, uint8_t n, uint32_t now_us) {
        ++writes_;
        if (busy_) { ++ignored_busy_; return; }            // hung/stalled main loop: nothing is processed
        if (rlen_) { rlen_ = 0; ++stale_cleared_; }          // an unread reply from an older frame is stale
        for (uint8_t i = 0; i < n && !busy_; ++i) absorb_(parser_.feed(b[i], now_us));
    }
    // Inter-byte timeout / F3 (main loop, interrupts masked).
    void tick(uint32_t now_us) { if (!busy_) absorb_(parser_.tick(now_us)); }

    // Address match, master reads. Returns TX_LEN bytes: staged reply then 0x00 padding, or all 0xFF if none/busy.
    // The staged reply is consumed (one read only).
    const uint8_t* on_read_start() {
        ++reads_;
        uint8_t i = 0;
        if (!busy_ && rlen_) {
            for (; i < rlen_; ++i) tx_[i] = rep_[i];
            for (; i < TX_LEN; ++i) tx_[i] = 0x00;
            rlen_ = 0;
        } else {
            ++reads_none_;
            for (; i < TX_LEN; ++i) tx_[i] = 0xFF;
        }
        return tx_;
    }

    bool    busy() const { return busy_; }
    uint8_t pending_effect() const { return fx_; }
    bool    staged() const { return rlen_ != 0; }
    uint8_t staged_len() const { return rlen_; }
    void effect_done() {                                   // glue finished the effect (STALL returns)
        if (def_len_) stage_(def_, def_len_);
        def_len_ = 0; fx_ = AF_FX_NONE; busy_ = false;
    }
    uint32_t writes() const { return writes_; }
    uint32_t reads() const { return reads_; }
    uint32_t reads_none() const { return reads_none_; }
    uint32_t ignored_busy() const { return ignored_busy_; }
    uint32_t stale_cleared() const { return stale_cleared_; }
    const AfDutParser<MaxPayload>& parser() const { return parser_; }

private:
    AfDutParser<MaxPayload> parser_;
    bool    busy_; uint8_t fx_;
    uint8_t def_[af_dut::MAX_REPLY_BYTES], def_len_;
    uint8_t rep_[af_dut::MAX_REPLY_BYTES], rlen_;
    uint8_t tx_[TX_LEN];
    PatchFn patch_;
    uint32_t writes_, reads_, reads_none_, ignored_busy_, stale_cleared_;

    void stage_(const uint8_t* r, uint8_t n) {
        for (uint8_t i = 0; i < n; ++i) rep_[i] = r[i];
        if (patch_) patch_(rep_, n);
        rlen_ = n;
    }
    void absorb_(const AfResult& r) {
        if (r.effect != AF_FX_NONE) {                      // effect runs in the main loop; reply (F2 NAK) follows it
            busy_ = true; fx_ = r.effect; def_len_ = r.reply_len;
            for (uint8_t i = 0; i < r.reply_len; ++i) def_[i] = r.reply[i];
        } else if (r.reply_len) {
            stage_(r.reply, r.reply_len);
        }
    }
};

// ---------------------------------------------------------------------------------------------------------------
// STM32 SPI slave byte pipeline. Hardware model assumed (STM32F4 SPI, slave, 8-bit; from memory, verify with RM0390):
// DR write -> TX buffer (TXE=0); at the START of each byte the TX buffer moves to the shift register and TXE=1;
// at the END of each byte the received byte is in DR (RXNE=1). The glue therefore:
//   CS fall : dr = cs_fall()            (load tx[0] BEFORE enabling SPE)
//   TXE     : dr = txe()                (load tx[k+1] while byte k is shifting: a whole byte time of margin)
//   RXNE    : rxne(rx)
//   CS rise : drain pending RXNE, disable SPE, cs_rise(now)  (classify, parse, stage, consume)
template <uint8_t MaxPayload>
class AfSpiPipe {
public:
    AfSpiPipe(AfState* st, uint8_t fault) : model_(st, fault), idx_(0) {}
    AfSpiSlaveModel<MaxPayload>& model() { return model_; }
    uint8_t cs_fall() { const uint8_t b = model_.preload(); model_.cs_fall(); idx_ = 1; return b; }
    uint8_t txe()     { const uint8_t b = model_.tx_byte(idx_); if (idx_ != 0xFF) ++idx_; return b; }
    void    rxne(uint8_t rx) { model_.byte_rx(rx); }
    uint8_t cs_rise(uint32_t now_us) { return model_.cs_rise(now_us); }
    uint8_t tx_index() const { return idx_; }
private:
    AfSpiSlaveModel<MaxPayload> model_;
    uint8_t idx_;
};

// ---------------------------------------------------------------------------------------------------------------
// Heartbeat policy for a timer-ISR heartbeat. tick() is called every 100 ms from the timer ISR with a counter that
// the MAIN LOOP increments once per iteration. gated=true: the level only toggles if the main loop made progress
// since the previous tick, so a hung/stalled main loop (F1,F2,F3,F4) stops the heartbeat exactly as the
// main-loop heartbeat of spec 9.4.1 would, while the 100 ms timing no longer depends on loop latency.
// gated=false: pure timer toggle (heartbeat survives a hung main loop; faults F1-F4 are then NOT visible on it).
struct AfHbGate {
    uint32_t last; bool level; bool gated; uint32_t skipped;
    explicit AfHbGate(bool g) : last(0), level(false), gated(g), skipped(0) {}
    bool tick(uint32_t progress) {                          // returns true if the level changed
        const bool alive = !gated || (progress != last);
        last = progress;
        if (alive) { level = !level; return true; }
        ++skipped; return false;
    }
};
#endif
