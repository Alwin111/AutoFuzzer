"""Reference model of the DUT parser contract (9.4.1) used only to cross-check the expected-reply
table. Not a DUT firmware substitute; faults F1-F5 are not modelled."""
from __future__ import annotations
from .frame import SYNC, CMD_DATA, CMD_DIAG, ST_ACK, ST_NAK_LENGTH, ST_NAK_CHECKSUM


def dut_replies(data: bytes, max_payload: int):
    """Feed a transmitted byte string (inter-byte timeout assumed at end of data = silent discard).
    Returns list of (seq, status) replies in order."""
    out, i, n = [], 0, len(data)
    while i < n:
        if data[i] != SYNC:
            i += 1
            continue
        if i + 5 > n:
            break                       # truncated header: timeout -> silent
        cmd, ln = data[i + 1], data[i + 2]
        seq = data[i + 3] | (data[i + 4] << 8)
        if ln > max_payload:
            out.append((seq, ST_NAK_LENGTH))
            break                       # DISCARD until idle gap: rest of this transmission dropped
        if i + 5 + ln + 1 > n:
            break                       # truncated body: timeout -> silent
        x = cmd ^ ln ^ (seq & 0xFF) ^ (seq >> 8)
        for v in data[i + 5:i + 5 + ln]:
            x ^= v
        if x != data[i + 5 + ln]:
            out.append((seq, ST_NAK_CHECKSUM))
        elif cmd not in (CMD_DATA, CMD_DIAG):
            out.append((seq, ST_NAK_LENGTH))
        elif cmd == CMD_DATA:
            out.append((seq, ST_ACK))
        i += 5 + ln + 1
    return out
