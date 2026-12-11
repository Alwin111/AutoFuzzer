# UART: why packets are accepted or rejected

Written from the campaign data in `reports/final/complete_campaign_results.csv` and the DUT source. Counts cover the UART tests (uart + integration(uart+spi)).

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
| VALID | 576 | 0 |
| EMPTY | 128 | 0 |
| RANDOM | 60 | 0 |
| MAX_LEN | 117 | 0 |
| OVERLENGTH | 0 | 25 |
| TRUNCATED | 0 | 24 |
| **Total** | **881** | **49** |

## How the transport affects accept/reject (UART, 9600 8N1)
- The DUT reads a continuous byte stream; the sync byte `A5` starts a frame and the LEN field says how many payload bytes follow. There is no chip-select or STOP condition, so frame boundaries come only from the length field and from timing.
- **Max payload 32 bytes.** OVERLENGTH frames use LEN = 45. The DUT sends NAK-length as soon as it has read the header, then discards the remaining bytes until the line has been idle for at least 3 ms (so the leftover bytes of the over-long frame are not misread as a new frame).
- **TRUNCATED:** the DUT waits for the missing bytes; when no byte arrives for 30 ms it silently returns to waiting for the next `A5`. No reply is sent. The controller treats this as the expected outcome (EXPECTED_SILENCE) and counts it as REJECTED.
- Replies are sent as plain bytes straight after the frame is complete.
- Controller profile used: `nucleo_uart_9600` (the default `nucleo_uart` profile is 115200 and does not match the DUT).

## Important scope note
- The fault-free runs only reached the BASELINE and BOUNDARY phases of the controller (runs of 4-10 s). Later mutation classes (BAD_CHECKSUM, BAD_HEADER, BAD_LEN, SEQ_JUMP) appear only in the longer seeded-fault UART runs.
- Every frame in the fault-free campaigns carries a correct XOR. **No bad-checksum (NAK-CRC) frame was sent**, so that rejection path is not covered by these counts. It was only exercised indirectly in the seeded-fault runs (fault F2).
- "PASS" means the DUT's reply matched what the test expected for that class. "REJECTED" means invalid input was refused or ignored exactly as expected. Neither word means the DUT is correct beyond these classes.
