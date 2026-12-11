# I2C: why packets are accepted or rejected

Written from the campaign data in `reports/final/complete_campaign_results.csv` and the DUT source. Counts cover the I2C tests (i2c + integration(i2c)).

## Frame format (all three protocols)
`A5 | CMD | LEN | SEQ_L | SEQ_H | PAYLOAD[LEN] | XOR`
- `A5` sync byte; `CMD` = 01 (data) or 02 (diagnostic); `LEN` = payload length; `SEQ` = 16-bit sequence number; `XOR` = XOR of CMD, LEN, SEQ and payload bytes.
- The DUT answers with `5A | SEQ_L | SEQ_H | STATUS`. STATUS: `00` = ACK, `02` = NAK-length, `03` = NAK-CRC (checksum).
- Parser rules (shared code `firmware/dut/common/af_dut_protocol.h`, used by UART, SPI and I2C): (1) LEN larger than the interface's maximum payload is rejected immediately with NAK-length, before any payload is read; (2) a frame that is cut off is silently dropped after a 30 ms inter-byte timeout (no reply); (3) a complete frame with a wrong XOR is answered with NAK-CRC; (4) an unknown CMD with a correct XOR is answered with NAK-length; (5) otherwise ACK.

## Test classes and outcomes
| Test class | What the controller sends | What the DUT does | Counted as |
|---|---|---|---|
| VALID | well-formed data frame, 8-byte payload, correct XOR | ACK (status 00) | PASS |
| EMPTY | well-formed frame with LEN = 0, correct XOR | ACK | PASS |
| RANDOM | well-formed frame with a random payload length, correct XOR | ACK | PASS |
| MAX_LEN | well-formed frame with LEN = 16 (the maximum), correct XOR | ACK | PASS |
| OVERLENGTH | LEN field = 24 (more than the maximum of 16) followed by 30 bytes | NAK-length (status 02) immediately | REJECTED |
| TRUNCATED | header says LEN = 12 but only 9 bytes are sent in total | silently dropped, no reply | REJECTED |

## Results
| Class | PASS | REJECTED |
|---|---|---|
| VALID | 737 | 0 |
| EMPTY | 148 | 0 |
| RANDOM | 80 | 0 |
| MAX_LEN | 68 | 0 |
| OVERLENGTH | 0 | 16 |
| TRUNCATED | 0 | 11 |
| **Total** | **1033** | **27** |

## How the transport affects accept/reject (I2C, address 0x10, 100 kHz)
- **The hardware ACK is not the application result.** The I2C peripheral acknowledges the address and every byte written to it, even for an invalid frame. Rejection happens afterwards, in the DUT's application layer, and is reported in the reply status.
- One frame = one write transaction. The DUT hands the received bytes to the shared parser when the STOP condition arrives. The controller then reads the reply in a separate read transaction (the reply is held until read, one read only; if the next write arrives first, the unread reply is dropped as stale).
- **Max payload 16 bytes** (smaller than UART/SPI, so the same classes use different sizes): MAX_LEN uses LEN = 16 (22-byte frame) and OVERLENGTH uses LEN = 24 (30-byte frame). The DUT answers OVERLENGTH with NAK-length (status 02).
- **TRUNCATED:** the frame is only 9 bytes while the header claims 12 payload bytes. At STOP the parser is left waiting, the inter-byte timeout drops the partial frame, and no reply is staged. The next read returns all `FF` bytes (no reply available), which the controller expects as silence and counts as REJECTED.
- If the DUT's main loop were hung, writes would be ignored and reads would return `FF`; that is a hang signature, not a rejection (it did not occur in the fault-free runs).
- Bench note: the ESP32 SDA/SCL pin assignment was swapped in `pins.h` to match the physical wiring; 4.7 kΩ pull-ups to 3V3 are required.

## Important scope note
- The fault-free runs only reached the BASELINE and BOUNDARY phases of the controller (runs of 4-10 s). Later mutation classes (BAD_CHECKSUM, BAD_HEADER, BAD_LEN, SEQ_JUMP) appear only in the longer seeded-fault UART runs.
- Every frame in the fault-free campaigns carries a correct XOR. **No bad-checksum (NAK-CRC) frame was sent**, so that rejection path is not covered by these counts. It was only exercised indirectly in the seeded-fault runs (fault F2).
- "PASS" means the DUT's reply matched what the test expected for that class. "REJECTED" means invalid input was refused or ignored exactly as expected. Neither word means the DUT is correct beyond these classes.
