"""Frame build/parse, XOR_CHECKSUM (spec 19.1, 9.6.1). Not a CRC."""
from __future__ import annotations
from enum import IntEnum

SYNC = 0xA5
CMD_DATA = 0x01
CMD_DIAG = 0x02
REPLY_SYNC = 0x5A
DIAG_SYNC = 0x5B
ST_ACK, ST_NAK_LENGTH, ST_NAK_CHECKSUM = 0x00, 0x02, 0x03


class MutClass(IntEnum):
    VALID = 0
    EMPTY = 1
    MAX_LEN = 2
    OVERLENGTH = 3
    BAD_CHECKSUM = 4
    BAD_CRC = 4      # compat alias (spec 9.2 name); canonical name is BAD_CHECKSUM (19.3)
    TRUNCATED = 5
    RANDOM = 6
    BAD_HEADER = 7
    BAD_LEN = 8
    SEQ_JUMP = 9


NUM_CLASSES = 10
CLASS_NAMES = [c.name for c in MutClass]


class Expect(IntEnum):
    ACK = 0
    NAK_LENGTH = 1
    NAK_CHECKSUM = 2
    NONE = 3


EXPECTED = {
    MutClass.VALID: Expect.ACK, MutClass.EMPTY: Expect.ACK, MutClass.MAX_LEN: Expect.ACK,
    MutClass.OVERLENGTH: Expect.NAK_LENGTH, MutClass.BAD_CHECKSUM: Expect.NAK_CHECKSUM,
    MutClass.TRUNCATED: Expect.NONE, MutClass.RANDOM: Expect.ACK,
    MutClass.BAD_HEADER: Expect.NONE, MutClass.BAD_LEN: Expect.NAK_LENGTH,
    MutClass.SEQ_JUMP: Expect.ACK,
}
EXPECT_STATUS = {Expect.ACK: ST_ACK, Expect.NAK_LENGTH: ST_NAK_LENGTH, Expect.NAK_CHECKSUM: ST_NAK_CHECKSUM}


def frame_expected(c: MutClass) -> Expect:
    return EXPECTED[MutClass(c)]


def frame_xor(f, length: int | None = None) -> int:
    """XOR over bytes[1:1+4+LEN] = CMD^LEN^SEQ_L^SEQ_H^payload; SYNC excluded.

    ``f`` is a frame beginning at SYNC. If ``length`` is given it is the number
    of leading bytes of ``f`` to consider (C++ signature frame_xor(f,len) where
    len is the total number of bytes covered starting at f[0], checksum excluded).
    """
    b = bytes(f)
    if length is not None:
        b = b[:length]
    x = 0
    for v in b[1:]:
        x ^= v
    return x


def frame_build_valid(cmd: int, seq: int, payload: bytes) -> bytes:
    if len(payload) > 255:
        raise ValueError("payload too long")
    body = bytes([cmd, len(payload), seq & 0xFF, (seq >> 8) & 0xFF]) + bytes(payload)
    x = 0
    for v in body:
        x ^= v
    return bytes([SYNC]) + body + bytes([x])


def frame_raw(sync: int, cmd: int, length: int, seq: int, payload: bytes, xor: int | None = None) -> bytes:
    """Build with an arbitrary declared LEN/sync; xor defaults to XOR over transmitted fields."""
    body = bytes([cmd, length & 0xFF, seq & 0xFF, (seq >> 8) & 0xFF]) + bytes(payload)
    if xor is None:
        xor = 0
        for v in body:
            xor ^= v
    return bytes([sync]) + body + bytes([xor & 0xFF])


def verify_frame_xor(frame: bytes) -> bool:
    return len(frame) >= 6 and frame_xor(frame[:-1]) == frame[-1]


def max_frame_bytes(max_payload: int) -> int:
    return 1 + 1 + 1 + 2 + max_payload + 1


# ---- reply parsing (9.3 frame_parse_reply / frame_parse_diag) ----
def parse_reply(b: bytes):
    """Exactly 4 bytes 5A SEQ_L SEQ_H STATUS. Returns dict or None (MALFORMED)."""
    if len(b) != 4 or b[0] != REPLY_SYNC:
        return None
    return {"seq": b[1] | (b[2] << 8), "status": b[3]}


def parse_diag(b: bytes):
    """11 bytes 5B SEQ_L SEQ_H 00 BOOT_L BOOT_H FLAGS FCOUNT FSEQ_L FSEQ_H XOR, XOR over bytes[1..9]."""
    if len(b) != 11 or b[0] != DIAG_SYNC:
        return None
    x = 0
    for v in b[1:10]:
        x ^= v
    if x != b[10]:
        return None
    return {"seq": b[1] | (b[2] << 8), "boot": b[4] | (b[5] << 8), "flags": b[6],
            "fcount": b[7], "fseq": b[8] | (b[9] << 8)}


def build_diag_request(seq: int) -> bytes:
    return frame_build_valid(CMD_DIAG, seq, b"")


def build_diag_reply(seq: int, boot: int, flags: int, fcount: int, fseq: int) -> bytes:
    body = bytes([seq & 0xFF, seq >> 8 & 0xFF, 0, boot & 0xFF, boot >> 8 & 0xFF, flags, fcount, fseq & 0xFF, fseq >> 8 & 0xFF])
    x = 0
    for v in body:
        x ^= v
    return bytes([DIAG_SYNC]) + body + bytes([x])


def stream_extract(buf: bytes):
    """Sync-hunt over a byte stream (noise tolerant). Returns list of ('reply'|'diag'|'malformed', obj).

    Hunts for 0x5A (4 bytes) / 0x5B (11 bytes, XOR checked). A DIAG candidate with bad XOR
    is reported MALFORMED and hunting resumes one byte later. Truncated tail is ignored.
    """
    out, i, n = [], 0, len(buf)
    while i < n:
        s = buf[i]
        if s == REPLY_SYNC and i + 4 <= n:
            out.append(("reply", parse_reply(buf[i:i + 4])))
            i += 4
        elif s == DIAG_SYNC and i + 11 <= n:
            d = parse_diag(buf[i:i + 11])
            if d is None:
                out.append(("malformed", bytes(buf[i:i + 11])))
                i += 1
            else:
                out.append(("diag", d))
                i += 11
        else:
            i += 1
    return out

# SPI DIAG read (coordinator ruling, DL-004): DIAG reply is 11 bytes (0x5B header) -> RDY + 11 = 12 bytes clocked.
DIAG_REPLY_BYTES = 11
SPI_REPLY_READ_BYTES = 5           # RDY + 4 reply bytes
SPI_DIAG_READ_BYTES = 1 + DIAG_REPLY_BYTES
