#ifndef AF_TRANSPORT_I2C_TRANSPORT_H
#define AF_TRANSPORT_I2C_TRANSPORT_H
#include "transport.h"
namespace transport {
// I2C master transport (spec 9.6.4, 19.4). Address NACK (DUT absent/transport) is Status::ADDR_NACK, distinct from an
// application NAK_LENGTH reply. Write is a blocking Wire transaction (<= ~3 ms at 100 kHz for 30 B). The reply read is
// issued from poll(), at most every kReadGapUs, so the main loop is never blocked waiting for the DUT.
class I2cTransport : public Transport {
 public:
    static const uint8_t  kAddr = 0x10;
    static const uint32_t kReadGapUs = 1000;
    explicit I2cTransport(I2cBus& bus) : bus_(bus), begun_(false), pending_(false), pending_diag_(false), next_read_us_(0), tx_end_us_(0), err_(Status::OK) {}
    const char* name() const override { return "i2c"; }
    Status begin(const Profile& p) override;
    void   end() override { begun_ = false; pending_ = false; }
    Status send(const uint8_t* b, size_t n, uint64_t now_us) override;
    Status send_diag(uint16_t seq, uint64_t now_us) override;
    PollKind poll(uint64_t now_us, Reply& r, Diag& d) override;
    Status last_error() const override { return err_; }
    uint64_t tx_end_us() const override { return tx_end_us_; }
 private:
    Status write_(const uint8_t* b, size_t n, uint64_t now_us, bool diag);
    I2cBus& bus_; bool begun_, pending_, pending_diag_; uint64_t next_read_us_, tx_end_us_; Status err_;
};
}
#endif
