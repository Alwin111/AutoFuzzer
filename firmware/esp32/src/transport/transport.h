// transport/transport.h -- transport interface (spec 9.3, 19.4, 21). Arduino-free; hardware is behind small adaptor
// interfaces (ByteIO, I2cBus) so the transport logic is host-testable. A transport error is NEVER a DUT outcome (NC-11).
#ifndef AF_TRANSPORT_TRANSPORT_H
#define AF_TRANSPORT_TRANSPORT_H
#include <stdint.h>
#include <stddef.h>
#include "core/types.h"

namespace transport {
enum class Status : uint8_t { OK, BUSY, BAD_ARG, NOT_BEGUN, NOT_IMPLEMENTED, ADDR_NACK, DATA_NACK, BUS_ERROR, SLAVE_ABSENT, TX_FAIL };
const char* status_name(Status s);            // stable lowercase codes used in `transport_error` events

enum class PollKind : uint8_t { NONE, REPLY, DIAG, MALFORMED, ERROR };

class Transport {
 public:
    virtual ~Transport() {}
    virtual const char* name() const = 0;
    virtual Status begin(const Profile& p) = 0;
    virtual void   end() = 0;
    // Non-blocking for UART; SPI/I2C transactions may block briefly (<= a few ms, spec 9.3).
    virtual Status send(const uint8_t* b, size_t n, uint64_t now_us) = 0;      // exact bytes, verbatim
    virtual Status send_diag(uint16_t seq, uint64_t now_us) = 0;
    // Never blocks. REPLY fills r (valid, status, seq, t_rx_us; match=NONE: correlation is the oracle's job), DIAG fills d.
    virtual PollKind poll(uint64_t now_us, Reply& r, Diag& d) = 0;
    virtual Status last_error() const = 0;
    // Time the last frame finished leaving the controller; the reply timeout starts here (spec 19.4).
    virtual uint64_t tx_end_us() const = 0;
    virtual uint32_t rx_bytes_total() const { return 0; }                       // raw bytes received (loopback self-test)
};

// ---- adaptor interfaces implemented by Arduino glue (and by mocks in host tests) -------------------------------
struct ByteIO {
    virtual ~ByteIO() {}
    virtual void   open(uint32_t baud) = 0;
    virtual void   close() = 0;
    virtual int    rx_available() = 0;
    virtual int    rx_read() = 0;
    virtual size_t tx_free() = 0;                       // bytes writable without blocking
    virtual size_t tx_write(const uint8_t* p, size_t n) = 0;
};
struct I2cBus {
    virtual ~I2cBus() {}
    virtual bool   open(uint32_t hz) = 0;
    virtual uint8_t write(uint8_t addr, const uint8_t* p, size_t n) = 0;   // Wire.endTransmission() code
    virtual size_t read(uint8_t addr, uint8_t* out, size_t n) = 0;         // bytes actually obtained
};

// ---- pure interpretation helpers (host-tested) ----------------------------------------------------------------
Status i2c_status_from_wire(uint8_t endTransmission_code);        // 0 ok, 2 addr NACK, 3 data NACK, 1/4/5 bus error
enum class ReadKind : uint8_t { NONE, REPLY, MALFORMED, ABSENT };
// I2C read of 4 bytes: FF FF FF FF = no reply (NOT an application reply); 5A SL SH ST = reply; anything else malformed.
ReadKind i2c_interpret_reply(const uint8_t* b, size_t n, Reply& r);
// SPI R transaction of 5 bytes (RDY,5A,SL,SH,ST): RDY=0x01 reply staged, 0x00 none, all 0xFF = slave absent (Stage 2).
ReadKind spi_interpret_reply(const uint8_t* b, size_t n, Reply& r);

// Consecutive-error tracker: 5 consecutive transport errors => abort (spec 9.9, 19.5).
struct ErrorTracker {
    static const uint8_t LIMIT = 5;
    uint32_t consecutive, total;
    void init() { consecutive = total = 0; }
    void ok() { consecutive = 0; }
    void error() { ++consecutive; ++total; }
    bool abort_now() const { return consecutive >= LIMIT; }
};
}  // namespace transport
#endif
