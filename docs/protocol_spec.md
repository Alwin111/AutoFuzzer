# Protocol specification (derived from MASTER_SPECIFICATION §19 and §9.6; §9.4.1 for DIAG)

Status: DESIGNED only. This file is the reference for UT-03 (code expected-reply table must equal this file). Where §9.6 and §19 disagree, §19 governs (spec preamble: Sections 19-25 override inherited material). Conflicts are listed in section 11 and in `docs/decision_log.md` DL-003. Nothing here is hardware-validated.

## 1. Application frame (all transports)

| Field | Bytes | Value / meaning |
|---|---|---|
| SYNC | 1 | 0xA5 |
| CMD | 1 | 0x01 normal test; 0x02 diagnostic. Unknown CMD with valid XOR -> NAK_LENGTH 0x02 (§9.4.1) |
| LEN | 1 | declared payload byte count |
| SEQ_L, SEQ_H | 2 | 16-bit sequence, little-endian; starts at 0 each run, +1 per frame, wraps |
| PAYLOAD | LEN | bytes |
| XOR | 1 | CMD ^ LEN ^ SEQ_L ^ SEQ_H ^ payload[0..LEN-1]; SYNC excluded |

Total frame bytes = 6 + LEN. Fixed DUT buffer >= `maxFrameBytes = 1+1+1+2+maxPayload+1`.

Reply (4 bytes): `0x5A, SEQ_L, SEQ_H, STATUS`. STATUS: 0x00 ACK, 0x02 NAK_LENGTH, 0x03 NAK_CHECKSUM. A transport NACK (I²C address/data NACK) is not an application reply. No reply is a valid expected outcome for incomplete frames/malformed headers.

DIAG request: `A5 02 00 SEQ_L SEQ_H XOR` (CMD 0x02, LEN 0).
DIAG reply (11 bytes, §9.4.1): `5B SEQ_L SEQ_H 00 BOOT_L BOOT_H FLAGS FCOUNT FSEQ_L FSEQ_H XOR`, XOR over bytes 1..9. FLAGS bit0 = fault build active, bit1 = hardware watchdog enabled. Note header 0x5B differs from the normal reply header 0x5A (spec as written; see section 11, item D).

## 2. Profiles

| Profile | maxPayload | overlengthLen | Source |
|---|---|---|---|
| UART (Uno 9600, Nucleo 115200/9600) | 32 | 45 | derived from UT-02 sizes (MAX_LEN 38 B, OVERLENGTH 51 B); `profiles.cpp` is authoritative once written |
| I²C | 16 | 24 | §19.4 (buffer to be verified on the exact core, U-10/U-11; HW-11) |
| SPI | as UART profile unless Stage 2 evidence changes it | | UNKNOWN until Nucleo evidence |

Uno UART: SoftwareSerial D2/D3, 9600 8N1 only (NC-04).

## 3. Test-case classes and expected outcomes (UT-03 table)

Names per §19.3 (normative). Legacy aliases in brackets.

| Class | Construction | Expected |
|---|---|---|
| VALID | LEN=8, PRNG payload, valid XOR | ACK |
| EMPTY | LEN=0, valid XOR (6-byte frame) | ACK |
| MAX_LEN | LEN=maxPayload | ACK |
| OVERLENGTH | LEN=overlengthLen > maxPayload; payload drawn once; XOR for declared LEN | NAK_LENGTH or documented bounded rejection |
| BAD_CHECKSUM [BAD_CRC] | valid frame with XOR bit-flipped (`XOR <- ~XOR` in §9.6.1) | NAK_CHECKSUM |
| TRUNCATED | valid LEN=12 frame (18 B), transmit first 9 B only, then STOP/CS high | NONE (no application reply) |
| RANDOM | LEN = 1 + range(maxPayload) (uniform 1..maxPayload), valid XOR | ACK |
| BAD_HEADER | SYNC uniform in 1..255 excluding 0xA5; payload/header bytes equal to 0xA5 redrawn in place | NONE |
| BAD_LEN | LEN=0xFF, fixed short body, XOR over transmitted bytes (§9.6.1: 8 payload bytes + XOR) | parser-specific bounded rejection (NC-12): NAK_LENGTH if the parser reaches semantic validation, else timeout/close recorded as an implementation outcome. NOT a universal NAK |
| SEQ_JUMP | valid frame, SEQ = seq + 0x0100 + range(0xFF00) mod 2^16, XOR recomputed | ACK, SEQ echoed |

Wait after TRUNCATED: next frame only after the parser inter-byte timeout (30 ms) plus guard. A new SYNC inside a payload is ordinary data.
I²C TRUNCATED: write of the first 9 bytes only, then STOP. SPI TRUNCATED: CS-framed transfer of 9 bytes.

## 4. DUT parser contract (§19.1, §9.4.1, NC-08)
State machine: WAIT_SYNC -> READ_FIXED (4 bytes after sync) -> VALIDATE_LENGTH -> READ_PAYLOAD_AND_CHECKSUM -> VALIDATE_CHECKSUM -> DISPATCH -> REPLY. Inter-byte timeout 30 ms discards the partial frame to WAIT_SYNC. `LEN > maxPayload`: reject immediately (do not wait for LEN bytes), NAK_LENGTH, then discard until an idle gap >= max(3 ms, 5 character times). XOR mismatch: NAK_CHECKSUM. Heartbeat: toggle one GPIO every 100 ms from the main loop (initial LOW).

## 5. PRNG and seed contract (§19.2)
xorshift32 with `uint32_t` only: `x ^= x << 13; x ^= x >> 17; x ^= x << 5`. Seed 0 is REJECTED (CLI must not silently remap it). Stored per run: requested seed, effective seed, PRNG algorithm/version, firmware git hash, configuration hash. Per test case: `prng_before`, `prng_after`. Range selection `range(r)`, r>0: `limit = UINT32_MAX - (UINT32_MAX % r)`; redraw while `x >= limit`; return `x % r`. Version id `xorshift32-reject-v2`. The old modulo version is `xorshift32-modulo-v1` and must never be mixed in one campaign.
Draw order per case (§19.3): (1) phase/class selection; (2) sequence mutation if selected; (3) length selection if needed; (4) payload bytes left to right; (5) rejection-sampling redraws; (6) checksum calculation or deliberate corruption. (§9.6.1 lists a different order - see section 11, item A.) Store the final exact `tx_bytes`.
Campaign seeds: `seed_k = 0xC0DEC0DE + 977*k mod 2^32`, k = 0..29, plus the default seed once (§12).

## 6. Phase schedule (static, §9.6.1; elapsed ms excluding paused time)
Weights order `[VALID, EMPTY, MAX_LEN, OVERLENGTH, BAD_CHECKSUM, TRUNCATED, RANDOM, BAD_HEADER, BAD_LEN, SEQ_JUMP]`:

| Phase | Window | Weights |
|---|---|---|
| BASELINE | 0-5 s | 80,15,5,0,0,0,0,0,0,0 |
| BOUNDARY | 5-10 s | 10,30,40,10,0,10,0,0,0,0 |
| OVERLENGTH | 10-15 s | 5,5,10,60,5,10,5,0,0,0 |
| CHECKSUM | 15-20 s | 5,5,5,10,60,5,10,0,0,0 |
| MALFORMED | 20-25 s | 5,5,5,10,10,20,15,15,10,5 |
| RANDOM | 25-30 s | 5,5,5,10,10,10,30,10,10,5 |
| FREEFORM | >= 30 s | 10,8,8,12,12,12,18,10,8,4 |

Selection: `total = sum(w); roll = range(total)`; cumulative walk. These weights are the "current code" values [V] in the spec (legacy, unverified as hardware behaviour).

## 7. Transport algorithms (§19.4, §9.6.3, §9.6.4)
- UART: 8N1; transmit exact bytes; reply timeout starts after the final stop bit; 9600 8N1 wire time ~ `10 x bytes / 9600`.
- SPI (Stage 2): ESP32 master, DUT slave, mode 0 (CPOL=0, CPHA=0), MSB first. W: CS low, frame bytes, CS high. Wait `reply_gap_us` (start 1000). R: CS low, clock `RDY + 4` bytes (5 total) of 0x00, CS high; MISO returns `RDY, 0x5A, SEQ_L, SEQ_H, STATUS`. RDY=0x01 valid reply, 0x00 none, all 0xFF likely absent slave/pulled-up MISO (transport-not-present only after wiring preflight). DUT clears the staged reply after one read or expiry. DIAG: W with DIAG frame, then R with an explicit read length (see section 11, item D).
- I²C (100 kHz initially): DUT address 0x10 (7-bit). W: START, addr+W, frame (<= 30 B), STOP; record `endTransmission()` code separately (success / address NACK / data NACK / other). Only after a successful write: request exactly 4 reply bytes; validate 0x5A, SEQ, STATUS. `FF FF FF FF` = no reply, not an application reply. Address NACK at 0x10 = DUT-absent/transport event, 5 consecutive -> `ABORTED_NO_DUT`. Optional ADDR_SCAN (default off) excludes 0x10 and OLED address 0x3C/0x3D(UNKNOWN which).

## 8. Oracle (§19.5) — three channels
Application conformance (status + SEQ); liveness (heartbeat edge recency, reset/boot evidence); ground truth (DUT DIAG counters).
Correlation labels: MATCHED, LATE, DUPLICATE, UNSOLICITED, MALFORMED, NO_REPLY. A mismatched/malformed reply is recorded, never assigned silently to the latest frame.
Outcome labels: CONFORMS, EXPECTED_SILENCE, UNEXPECTED_REPLY, WRONG_STATUS, WRONG_SEQUENCE, SILENT_GAP, TRANSPORT_ERROR, HEARTBEAT_LOSS, RESET_DETECTED, LOGGER_INVALID.
Rules: expected NONE and a valid reply -> UNEXPECTED_REPLY; expected NONE and no reply -> EXPECTED_SILENCE (§9.6.2 folds this into CONFORMS; see item C). Required reply missing and transport preflight healthy -> SILENT_GAP. Status mismatch -> WRONG_STATUS; SEQ mismatch -> WRONG_SEQUENCE. TRANSPORT_ERROR invalidates the observation; 5 consecutive -> abort. HEARTBEAT_LOSS only if a heartbeat was previously seen in the current run and no ISR overflow. A timeout is not automatically a DUT failure (NC-11).

## 9. Heartbeat and recovery (§19.6, NC-09, NC-10)
`T_hb = 350 ms`; `T_grace = 2000 ms`; `T_rec = 3000 ms`; DUT toggles every 100 ms. Alive = at least one valid edge in the current run AND `now - last_edge <= T_hb` outside grace. ISR: timestamp / atomic latest-edge or bounded ring only; no print/alloc; overflow increments `hb_overflow_count` and invalidates liveness claims for the run. On loss: stop new TX, freeze preceding and current case metadata, request DIAG if the transport responds, assert reset only if wiring passed HW-06, wait up to `T_rec`, record recovery time and boot counter. Default policy continue-after-recovery; stop-on-first selectable. Reset pulse: start from a conservative 10 ms low only if compatible (§20.5), never drive reset high, release by default.

## 10. Seeded faults and failure record (§19.7, §19.8, §9.4.2)
Faults (DUT test builds only, synthetic): F0 none; F1 length check missing (`LEN > maxPayload` -> hang); F2 checksum handling (XOR mismatch -> block 2000 ms); F3 truncation handling (inter-byte timeout with >= 8 bytes -> hang); F4 data-dependent (`LEN >= 16` and `payload[0] == 0x7E` -> hang); F5 fast reset (`LEN == maxPayload` and `payload[0] == 0xFF` -> reset in <~50 ms). §19.7 describes the F-numbers abstractly (F1 stall, F2 heartbeat stall, F3 controlled reset, F4 response suppression, F5 counter-only) - this differs from §9.4.2 (section 11, item E). A fault records itself before acting: `fault_count++; fault_seq = SEQ`. An untriggered trial is not a missed detection.
Failure record fields: run ID, failure ID, profile, interface, board identity, firmware hash, seed, PRNG version/state, sequence, class, phase, expected outcome, exact TX bytes, observed RX bytes, timestamps, heartbeat snapshot, diagnostic snapshot, reset/recovery result, analyzer capture reference, classification confidence.
Exact replay: transmit stored `tx_bytes` unchanged. Cold replay: validated DUT reset + baseline DIAG first; warm: none. R default 3 (UI) / 5 (research). k = failures: DETERMINISTIC if k=R, INTERMITTENT if 0<k<R, NOT_REPRODUCED if k=0. Report cold and warm separately.
Minimisation: only after deterministic cold replay; ddmin over payload; reset before every candidate; rebuild LEN/XOR per original class (BAD_CHECKSUM keeps inverted XOR, BAD_HEADER keeps corrupt sync); stop at 64 probes or wall budget; retain only candidates reproducing the SAME failure signature; output original/candidate bytes, removed ranges, probes, reproduction count, ratio `min/orig`.

## 11. Conflicts in the source spec (details in DL-003)
- A. PRNG: §9.6.1 draw order and modulo `prng_range` vs §19.2/§19.3 (rejection sampling, order above). UT-01 "seed 0 -> 0xC0DEC0DE" contradicts §19.2 (seed 0 rejected). This file follows §19.
- B. Class names BAD_CRC vs BAD_CHECKSUM; BAD_LEN expected NAK 0x02 (§9.6.1) vs parser-specific (§19.3/NC-12). This file follows §19.3.
- C. Outcome sets: §9.6.2 (3 labels) vs §19.5 (10 labels). This file follows §19.5.
- D. DIAG reply is 11 B with header 0x5B (§9.4.1) but the SPI DIAG read is described as `RDY` + 10 bytes = 11 B total (§9.6.3); consistent reading is 1 + 11 = 12 bytes. NOT resolved; needs lead decision before UT-03/UT-18.
- E. F-number semantics differ between §9.4.2 (concrete triggers) and §19.7 (abstract list). §9.4.2 is used for implementation since it defines triggers; §19.7's descriptions are not implemented.
- F. Heartbeat ISR 10 ms edge filter (§9.6.2) vs NC-09.
