# SPI: why packets are accepted or rejected

Written from the campaign data in `reports/final/complete_campaign_results.csv` and the DUT source. Counts cover the SPI tests (spi).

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
| MAX_LEN | well-formed frame with LEN = 32 (the maximum), correct XOR | ACK | PASS |
| OVERLENGTH | LEN field = 45 (more than the maximum of 32) followed by 51 bytes | NAK-length (status 02) immediately | REJECTED |
| TRUNCATED | header says LEN = 12 but only 9 bytes are sent in total | silently dropped, no reply | REJECTED |

## Results
| Class | PASS | REJECTED |
|---|---|---|
| VALID | 525 | 0 |
| EMPTY | 91 | 0 |
| RANDOM | 80 | 0 |
| MAX_LEN | 46 | 0 |
| OVERLENGTH | 0 | 6 |
| TRUNCATED | 0 | 12 |
| **Total** | **742** | **18** |

## How the transport affects accept/reject (SPI, ESP32 master, mode 0, 100 kHz)
- One frame = one chip-select (CS) transaction. The controller shifts the frame out with CS low; **CS rising is the end of the frame**. The DUT model feeds the received bytes to the same parser on CS rise.
- **Max payload 32 bytes.** OVERLENGTH frames use LEN = 45; the DUT stages a NAK-length reply.
- **TRUNCATED:** because CS rising ends the frame, a cut-off frame is resolved immediately (the parser clock is advanced past the 30 ms inter-byte timeout) instead of waiting in real time. The partial frame is dropped and no reply is staged; the next read returns a "not ready" byte (RDY = 00), which the controller expects as silence and counts as REJECTED.
- **Reply path differs from UART:** the SPI slave cannot answer in the same transaction. The reply is staged after CS rises and returned on the *next* read, starting with a ready byte (RDY = 01 for a valid reply). A staged reply that is not read within 20 ms is discarded as stale. This is why SPI results are judged on the next-read reply, not on bytes received during the write.
- The earlier "silent gap" failures on SPI were a DUT timing bug (clock stepping back), fixed before the campaign (see the debugging notes).
- Note: SPI results are from the earlier bench wiring; chip-select continuity was not confirmed in the last wire check.

## Important scope note
- The fault-free runs only reached the BASELINE and BOUNDARY phases of the controller (runs of 4-10 s). Later mutation classes (BAD_CHECKSUM, BAD_HEADER, BAD_LEN, SEQ_JUMP) appear only in the longer seeded-fault UART runs.
- Every frame in the fault-free campaigns carries a correct XOR. **No bad-checksum (NAK-CRC) frame was sent**, so that rejection path is not covered by these counts. It was only exercised indirectly in the seeded-fault runs (fault F2).
- "PASS" means the DUT's reply matched what the test expected for that class. "REJECTED" means invalid input was refused or ignored exactly as expected. Neither word means the DUT is correct beyond these classes.
