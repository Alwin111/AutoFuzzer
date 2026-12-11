// core/types.h -- Arduino-free shared definitions (spec 9.2). Units are in identifier names (_us, _ms).
#ifndef AF_CORE_TYPES_H
#define AF_CORE_TYPES_H
#include <stdint.h>
#include <stddef.h>

// Coordinator ruling: section 19 names govern -> BAD_CHECKSUM canonical, BAD_CRC retained as compat alias (same value).
enum class MutClass : uint8_t { VALID, EMPTY, MAX_LEN, OVERLENGTH, BAD_CHECKSUM, TRUNCATED, RANDOM, BAD_HEADER, BAD_LEN, SEQ_JUMP, COUNT,
                                BAD_CRC = BAD_CHECKSUM };
enum class Expect   : uint8_t { ACK, NAK_LEN, NAK_CHECKSUM, NONE, NAK_CRC = NAK_CHECKSUM };
enum class Outcome  : uint8_t { CONFORMS, UNEXPECTED_REPLY, SILENT_GAP, LIVENESS_LOSS, RESET_DETECTED };
enum class MatchKind: uint8_t { MATCHED, LATE, DUPLICATE, UNSOLICITED, MALFORMED, NONE };
enum class Phase    : uint8_t { BASELINE, BOUNDARY, OVERLENGTH, CHECKSUM, MALFORMED, RANDOM, FREEFORM, DONE };

static const uint8_t AF_NUM_CLASSES = static_cast<uint8_t>(MutClass::COUNT);  // 10
static const uint8_t AF_NUM_PHASES  = 7;                                      // phases that own a weight row (DONE excluded)

struct Profile {
    const char* id;
    uint32_t    rate;             // baud, SPI Hz or I2C Hz
    uint16_t    interval_ms, reply_timeout_ms, t_hb_ms;
    uint8_t     max_payload, overlength_len;
    uint8_t     i2c_addr;         // 0 when not an I2C profile
};

struct TestCase {
    uint32_t idx;
    uint16_t seq;                 // campaign sequence counter
    uint16_t wire_seq;            // SEQ field actually in the frame (differs from seq only for SEQ_JUMP); oracle correlates on this
    MutClass cls;
    Phase    phase;
    Expect   expect;
    uint32_t prng_before, prng_after;
    uint8_t  len_tx;              // bytes actually transmitted
    uint8_t  len_full;            // bytes of the complete frame
    uint8_t  bytes[64];
    uint64_t t_tx_us;
};

struct Reply { bool valid; uint8_t status; uint16_t seq; uint64_t t_rx_us; MatchKind match; };
struct Diag  { bool valid; uint16_t boot; uint8_t flags, fault_count; uint16_t fault_seq; };

// Protocol constants (spec 9.6.1, 19.1)
static const uint8_t AF_SYNC            = 0xA5;
static const uint8_t AF_REPLY_SYNC      = 0x5A;
static const uint8_t AF_DIAG_SYNC       = 0x5B;
static const uint8_t AF_CMD_DATA        = 0x01;
static const uint8_t AF_CMD_DIAG        = 0x02;
static const uint8_t AF_STATUS_ACK      = 0x00;
static const uint8_t AF_STATUS_NAK_LEN  = 0x02;
static const uint8_t AF_STATUS_NAK_CRC  = 0x03;
static const uint8_t AF_FRAME_OVERHEAD  = 6;     // SYNC CMD LEN SEQ_L SEQ_H ... XOR
static const uint8_t AF_FRAME_BUF       = 64;    // sizeof(TestCase::bytes)
static const uint8_t AF_PAYLOAD_LIMIT   = 58;    // AF_FRAME_BUF - AF_FRAME_OVERHEAD
static const uint8_t AF_REPLY_LEN       = 4;
static const uint8_t AF_DIAG_REPLY_LEN  = 11;
static const uint8_t AF_SPI_DIAG_READ_LEN = 12;  // RDY + 11-byte DIAG reply (coordinator ruling; spec 9.6.3 text says 11)
#endif
