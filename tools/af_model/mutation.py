"""Mutation / test-case construction (spec 9.6.1, 19.3, NC-12).

Draw order inside one case (after the class was selected by the scheduler):
  (1) header draws: BAD_HEADER sync byte, SEQ_JUMP offset
  (2) RANDOM length
  (3) payload bytes in index order (low 8 bits of next()); a forbidden 0xA5
      (BAD_HEADER / TRUNCATED only) is replaced in place by further byte draws
  (4) BAD_HEADER only: if the final XOR byte equals 0xA5 the LAST payload byte
      is redrawn (until payload byte != 0xA5 and XOR != 0xA5)
  (5) checksum calculation / deliberate corruption (no draws)
"""
from __future__ import annotations
from dataclasses import dataclass, field
from .frame import (MutClass, Expect, frame_expected, frame_raw, SYNC, CMD_DATA, max_frame_bytes)
from .prng import Prng

VALID_LEN = 8
TRUNC_FULL_PAYLOAD = 12
TRUNC_TX_BYTES = 9          # floor(18/2)
BAD_LEN_VALUE = 0xFF
BAD_LEN_BODY = 8


@dataclass
class TestCase:
    __test__ = False  # not a pytest class
    idx: int = 0
    seq: int = 0              # campaign sequence counter
    wire_seq: int = 0         # SEQ field actually in the frame (differs for SEQ_JUMP)
    cls: MutClass = MutClass.VALID
    phase: str = "BASELINE"
    expect: Expect = Expect.ACK
    prng_before: int = 0
    prng_after: int = 0
    len_tx: int = 0
    len_full: int = 0
    bytes: bytes = b""        # full constructed frame (len_full bytes)
    mutation: dict = field(default_factory=dict)   # operator + parameters (19.3)

    @property
    def tx_bytes(self) -> bytes:
        return self.bytes[:self.len_tx]


def _draw_payload(rng: Prng, n: int, avoid_a5: bool) -> bytearray:
    out = bytearray()
    for _ in range(n):
        v = rng.byte()
        while avoid_a5 and v == SYNC:
            v = rng.byte()
        out.append(v)
    return out


def _xor_of(cmd, ln, seq, payload) -> int:
    x = cmd ^ (ln & 0xFF) ^ (seq & 0xFF) ^ ((seq >> 8) & 0xFF)
    for v in payload:
        x ^= v
    return x


def mutation_build(rng: Prng, cls: MutClass, seq: int, profile, idx: int = 0, phase: str = "BASELINE") -> TestCase:
    """Build one case, consuming PRNG draws in the fixed order. ``rng`` state is advanced."""
    cls = MutClass(cls)
    seq &= 0xFFFF
    tc = TestCase(idx=idx, seq=seq, wire_seq=seq, cls=cls, phase=phase, expect=frame_expected(cls),
                  prng_before=rng.state)
    P_max, P_over = profile.max_payload, profile.overlength_len
    assert P_over > P_max
    wire_seq, sync, ln, xor_override = seq, SYNC, VALID_LEN, None
    op = {"op": cls.name}

    if cls == MutClass.EMPTY:
        ln = 0
    elif cls == MutClass.MAX_LEN:
        ln = P_max
    elif cls == MutClass.OVERLENGTH:
        ln = P_over
    elif cls == MutClass.TRUNCATED:
        ln = TRUNC_FULL_PAYLOAD
    elif cls == MutClass.RANDOM:
        ln = 1 + rng.range(P_max)
    elif cls == MutClass.BAD_HEADER:
        # one draw, uniform over the 254 values {1..255} \ {0xA5}
        v = rng.range(254) + 1
        sync = v + 1 if v >= SYNC else v
        op.update(sync=sync)
    elif cls == MutClass.SEQ_JUMP:
        off = 0x0100 + rng.range(0xFF00)
        wire_seq = (seq + off) & 0xFFFF
        op.update(offset=off)
    # BAD_LEN: declared LEN is 0xFF, body is a fixed 8 payload bytes
    avoid = cls in (MutClass.BAD_HEADER, MutClass.TRUNCATED)
    body_len = BAD_LEN_BODY if cls == MutClass.BAD_LEN else ln
    payload = _draw_payload(rng, body_len, avoid)
    declared = BAD_LEN_VALUE if cls == MutClass.BAD_LEN else ln

    if cls == MutClass.BAD_HEADER:
        while _xor_of(CMD_DATA, declared, wire_seq, payload) == SYNC:
            v = rng.byte()
            while v == SYNC:
                v = rng.byte()
            payload[-1] = v
    x = _xor_of(CMD_DATA, declared, wire_seq, payload)
    if cls == MutClass.BAD_CHECKSUM:
        x = (~x) & 0xFF
        op.update(xor_inverted=True)
    frame = frame_raw(sync, CMD_DATA, declared, wire_seq, bytes(payload), x)
    tc.wire_seq = wire_seq
    tc.bytes = frame
    tc.len_full = len(frame)
    tc.len_tx = TRUNC_TX_BYTES if cls == MutClass.TRUNCATED else len(frame)
    tc.prng_after = rng.state
    tc.mutation = op
    assert tc.len_full <= 64 and tc.len_full <= max(max_frame_bytes(P_max), 1 + 4 + P_over + 1)
    return tc


def a5_violations(tc: TestCase) -> int:
    """UT-04 scan. Counts 0xA5 in the transmitted bytes excluding the SYNC position and the
    two SEQ bytes (SEQ is a counter and cannot be redrawn).
    BAD_HEADER: whole frame (sync is never 0xA5). TRUNCATED: transmitted bytes only."""
    b = tc.tx_bytes
    return sum(1 for i, v in enumerate(b) if i not in (0, 3, 4) and v == SYNC) + (1 if (tc.cls == MutClass.BAD_HEADER and b[0] == SYNC) else 0)


def a5_scan(cases) -> dict:
    """UT-04 scan with explicit accounting (DL-C02.1). Returns {"scanned", "violations", "ambiguous_seq_sync"}.
    ``violations`` = stray 0xA5 (as in a5_violations). ``ambiguous_seq_sync`` counts BAD_HEADER cases whose SEQ_L/SEQ_H is
    0xA5 (classified AMBIGUOUS / SEQ_CONTAINS_SYNC); they are counted, not silently skipped, and still scanned for
    violations at the non-SEQ positions."""
    n = v = amb = 0
    for tc in cases:
        n += 1
        v += a5_violations(tc)
        if tc.cls == MutClass.BAD_HEADER and (tc.wire_seq & 0xFF == SYNC or tc.wire_seq >> 8 == SYNC):
            amb += 1
    return {"scanned": n, "violations": v, "ambiguous_seq_sync": amb}
