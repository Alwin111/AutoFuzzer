#ifndef AF_TRANSPORT_UART_TRANSPORT_H
#define AF_TRANSPORT_UART_TRANSPORT_H
#include "transport.h"
#include "core/frame.h"
namespace transport {
// UART transport over an injected ByteIO (Serial2 adaptor in main, mock in host tests). TX never blocks: if the TX buffer
// cannot take the whole frame, send() returns BUSY and writes nothing. RX is parsed incrementally (sync-hunt 0x5A/0x5B,
// 20 ms idle clears a partial frame, spec 19.4) with the core ReplyAssembler.
class UartTransport : public Transport {
 public:
    explicit UartTransport(ByteIO& io) : io_(io), begun_(false), baud_(0), tx_end_us_(0), rx_total_(0), err_(Status::OK) { reply_asm_init(asm_); }
    const char* name() const override { return "uart"; }
    Status begin(const Profile& p) override;
    void   end() override { if (begun_) io_.close(); begun_ = false; }
    Status send(const uint8_t* b, size_t n, uint64_t now_us) override;
    Status send_diag(uint16_t seq, uint64_t now_us) override;
    PollKind poll(uint64_t now_us, Reply& r, Diag& d) override;
    Status last_error() const override { return err_; }
    uint64_t tx_end_us() const override { return tx_end_us_; }
    uint32_t rx_bytes_total() const override { return rx_total_; }
    uint32_t discarded_noise_bytes() const { return asm_.discarded_bytes; }
 private:
    ByteIO& io_; bool begun_; uint32_t baud_; uint64_t tx_end_us_; uint32_t rx_total_; Status err_; ReplyAssembler asm_;
};
}
#endif
