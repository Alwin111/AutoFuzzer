#include "transport.h"
#include "core/frame.h"

namespace transport {
const char* status_name(Status s) {
    switch (s) {
        case Status::OK: return "ok"; case Status::BUSY: return "tx_busy"; case Status::BAD_ARG: return "bad_arg";
        case Status::NOT_BEGUN: return "not_begun"; case Status::NOT_IMPLEMENTED: return "not_implemented";
        case Status::ADDR_NACK: return "addr_nack"; case Status::DATA_NACK: return "data_nack"; case Status::BUS_ERROR: return "bus_error";
        case Status::SLAVE_ABSENT: return "slave_absent"; case Status::TX_FAIL: return "tx_fail";
    }
    return "unknown";
}
Status i2c_status_from_wire(uint8_t c) {
    switch (c) { case 0: return Status::OK; case 2: return Status::ADDR_NACK; case 3: return Status::DATA_NACK; default: return Status::BUS_ERROR; }
}
ReadKind i2c_interpret_reply(const uint8_t* b, size_t n, Reply& r) {
    if (b == nullptr || n != AF_REPLY_LEN) { r.valid = false; r.match = MatchKind::MALFORMED; return ReadKind::MALFORMED; }
    if (b[0] == 0xFF && b[1] == 0xFF && b[2] == 0xFF && b[3] == 0xFF) return ReadKind::NONE;
    return frame_parse_reply(b, n, r) ? ReadKind::REPLY : ReadKind::MALFORMED;
}
ReadKind spi_interpret_reply(const uint8_t* b, size_t n, Reply& r) {
    if (b == nullptr || n != 5) { r.valid = false; r.match = MatchKind::MALFORMED; return ReadKind::MALFORMED; }
    bool all_ff = true; for (size_t i = 0; i < n; ++i) if (b[i] != 0xFF) all_ff = false;
    if (all_ff) return ReadKind::ABSENT;
    if (b[0] == 0x00) return ReadKind::NONE;
    if (b[0] != 0x01) { r.valid = false; r.match = MatchKind::MALFORMED; return ReadKind::MALFORMED; }
    return frame_parse_reply(b + 1, 4, r) ? ReadKind::REPLY : ReadKind::MALFORMED;
}
}  // namespace transport
