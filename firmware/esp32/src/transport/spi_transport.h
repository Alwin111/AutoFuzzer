// transport/spi_transport.h -- SPI master transport (spec 9.6.3, 19.4, NC-07, NC-13, D-17, 10.3). Arduino-free: hardware is behind
// SpiBus so the logic is host-tested against a mock NC-07 slave. Evidence: COMPILED / HOST_TESTED only (no hardware run).
//
// Transaction model (NC-07): W = CS low, frame bytes, CS high. The slave stages its response AFTER the CS rising edge of W and
// exposes it on a LATER read transaction R = CS low, clock N zero bytes, CS high; MISO = RDY, then reply bytes.
//   normal reply : R of 5  = RDY 5A SEQ_L SEQ_H STATUS      (RDY 0x01 staged, 0x00 nothing staged)
//   DIAG reply   : R of 12 = RDY + 11 DIAG bytes (5B ... XOR)   (DL-003 item 8; spec 9.6.3 text "11 total" is superseded)
// The slave clears the staged reply after ONE RDY=1 read or on expiry, and discards any staged reply at the next W's CS falling edge.
// Hardware errors / absence are reported as transport::Status (never as DUT outcomes, NC-11); SpiStatus gives the finer SPI code.
#ifndef AF_TRANSPORT_SPI_TRANSPORT_H
#define AF_TRANSPORT_SPI_TRANSPORT_H
#include "transport.h"

// ---- build-flag configuration (all overridable with -D) --------------------------------------------------------------
#ifndef AF_SPI_CLOCK_HZ
#define AF_SPI_CLOCK_HZ 100000u            // default 100 kHz (conservative bring-up; spec D-17 default is 1 MHz, see decision log)
#endif
#ifndef AF_SPI_ANALYZER_FS_HZ
#define AF_SPI_ANALYZER_FS_HZ 0u           // HW-14 verified analyzer sample rate; 0 = not verified (then ceiling = 100 kHz)
#endif
#ifndef AF_SPI_CS_SETUP_US
#define AF_SPI_CS_SETUP_US 20u             // CS low -> first SCK
#endif
#ifndef AF_SPI_CS_HOLD_US
#define AF_SPI_CS_HOLD_US 20u              // last SCK -> CS high
#endif
#ifndef AF_SPI_CS_IDLE_US
#define AF_SPI_CS_IDLE_US 50u              // minimum CS-high time between transactions
#endif
#ifndef AF_SPI_STAGE_WINDOW_US
#define AF_SPI_STAGE_WINDOW_US 4000u       // slave must have staged its reply this long after the W CS rising edge (NC-07 bounded gap)
#endif

namespace transport {

// Largest SPI clock that may be used AND reported given a verified analyzer sample rate (spec 10.3, D-17):
// fs == 0 (unverified) -> 100 kHz ceiling; else q = fs/4; q >= 1 MHz -> largest of {1,2,4} MHz <= q; else q.
uint32_t spi_max_claimable_hz(uint32_t analyzer_fs_hz);
// true if 1 kHz <= hz <= spi_max_claimable_hz(fs).
bool spi_clock_permitted(uint32_t hz, uint32_t analyzer_fs_hz);
static_assert(AF_SPI_CLOCK_HZ >= 1000u, "AF_SPI_CLOCK_HZ too low");

// Hardware adaptor (Arduino glue in arduino_spi.cpp, mock in tests). Mode 0, MSB first, manual CS (active LOW).
struct SpiBus {
    virtual ~SpiBus() {}
    virtual bool     open(uint32_t hz) = 0;                       // configure SCK/MISO/MOSI, CS idle HIGH; false = failure
    virtual void     close() = 0;
    virtual void     cs(bool asserted) = 0;                       // asserted -> pin LOW
    virtual bool     xfer(const uint8_t* tx, uint8_t* rx, size_t n) = 0;   // full duplex, n <= 64; rx may be null
    virtual void     delay_us(uint32_t us) = 0;
    virtual uint64_t now_us() = 0;
};

// Fine-grained SPI transaction status, distinct from application replies (NAK/ACK are DUT replies, these are not).
enum class SpiStatus : uint8_t {
    OK, NOT_BEGUN, BAD_ARG, CLOCK_REFUSED, BUS_OPEN_FAIL, BUS_XFER_FAIL,
    MISO_ALL_FF,        // slave absent / MISO pulled up
    MISO_ALL_00,        // MISO stuck low / slave not driving (only meaningful pre-preflight)
    NO_READY,           // preflight: RDY never 1 within the staging window
    BAD_REPLY,          // preflight: RDY=1 but the DIAG payload is invalid
    STALE_NOT_CLEARED   // preflight: staged reply survived a read (NC-07 violation)
};
const char* spi_status_name(SpiStatus s);
Status spi_status_to_transport(SpiStatus s);   // SLAVE_ABSENT for FF/00/NO_READY; BUS_ERROR otherwise (BAD_ARG/NOT_BEGUN pass through)

struct SpiStats { uint32_t w_count, r_count, absent_count, malformed_count, preflight_runs; };

class SpiTransport : public Transport {
 public:
    static const uint32_t kReplyGapUs   = 1000;   // first read this long after W CS-rise (spec 9.6.3 reply_gap_us)
    static const uint32_t kReadGapUs    = 1000;   // spacing of repeated reads while RDY==0 inside the staging window
    static const uint8_t  kMaxReads     = 8;      // hard bound on R transactions per W
    static const size_t   kDiagRead     = 1 + AF_DIAG_REPLY_LEN;   // 12
    static const size_t   kReplyRead    = 1 + AF_REPLY_LEN;        // 5
    static const uint8_t  kPreflightTries = 3;

    SpiTransport() : bus_(nullptr) { reset_(); }                       // no bus: every call is NOT_IMPLEMENTED (legacy stub behaviour)
    explicit SpiTransport(SpiBus& bus) : bus_(&bus) { reset_(); }

    const char* name() const override { return "spi"; }
    Status begin(const Profile& p) override;       // opens bus, runs preflight (blocking, bounded ~ <= 3 tries x (gap+window)); SLAVE_ABSENT on failure
    void   end() override;
    Status send(const uint8_t* b, size_t n, uint64_t now_us) override;   // W transaction (blocks for setup+n*8/hz+hold)
    Status send_diag(uint16_t seq, uint64_t now_us) override;
    PollKind poll(uint64_t now_us, Reply& r, Diag& d) override;           // at most one R transaction per call; never waits for the DUT
    Status last_error() const override { return bus_ ? err_ : Status::NOT_IMPLEMENTED; }
    uint64_t tx_end_us() const override { return tx_end_us_; }            // CS rising edge of the last W (reply timeout origin)

    // Extras (not part of Transport)
    SpiStatus spi_status() const { return spi_; }
    bool     preflight_passed() const { return preflight_ok_; }
    SpiStatus preflight();                          // re-run: idle read, DIAG W+R(12), second read must be RDY=0. Requires begin()'d bus.
    uint32_t clock_hz() const { return hz_; }       // ACTUAL clock (report this, not Profile::rate)
    uint32_t last_diag_boot() const { return pf_boot_; }
    const SpiStats& stats() const { return st_; }

 private:
    void   reset_();
    Status fail_(SpiStatus s) { spi_ = s; return err_ = spi_status_to_transport(s); }
    bool   xfer_txn_(const uint8_t* tx, uint8_t* rx, size_t n);   // CS low, setup, xfer, hold, CS high, idle. false on bus failure
    Status write_(const uint8_t* b, size_t n, uint64_t now_us, bool diag);
    SpiBus* bus_; bool begun_, preflight_ok_, pending_, pending_diag_;
    uint32_t hz_, pf_boot_; uint64_t tx_end_us_, next_read_us_, window_end_us_; uint8_t reads_;
    Status err_; SpiStatus spi_; SpiStats st_;
};
}  // namespace transport
#endif
