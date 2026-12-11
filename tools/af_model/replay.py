"""Replay classification and ddmin (spec 9.6.5, 19.8). Pure logic; probes injected by caller."""
from __future__ import annotations
from .frame import MutClass, frame_raw, SYNC, CMD_DATA

PROBE_BUDGET = 64


def classify_replay(k: int, R: int) -> str:
    if R <= 0 or not (0 <= k <= R):
        raise ValueError("invalid k/R")
    return "DETERMINISTIC" if k == R else ("INTERMITTENT" if k > 0 else "NOT_REPRODUCED")


def replay(rec_bytes: bytes, mode: str, R: int, transmit, reset=None, failed=None):
    """transmit(bytes) sends verbatim; failed() -> bool after the observation window.
    Cold mode calls reset() first. The stored bytes are never modified."""
    if not rec_bytes:
        raise ValueError("missing bytes = reject replay")
    if mode not in ("cold", "warm"):
        raise ValueError(mode)
    k = 0
    for _ in range(R):
        if mode == "cold" and reset is not None:
            reset()
        transmit(bytes(rec_bytes))
        if failed():
            k += 1
    return {"mode": mode, "R": R, "k": k, "class": classify_replay(k, R)}


def rebuild_candidate(orig: bytes, cls, payload: bytes) -> bytes:
    """Rebuild LEN/XOR for a reduced payload preserving the class property (19.8)."""
    sync, cmd, seq = orig[0], orig[1], orig[3] | (orig[4] << 8)
    cls = MutClass(cls)
    if cls == MutClass.BAD_LEN:
        return frame_raw(sync, cmd, 0xFF, seq, payload)            # defining LEN=0xFF kept
    f = frame_raw(sync, cmd, len(payload), seq, payload)
    if cls == MutClass.BAD_CHECKSUM:
        f = f[:-1] + bytes([(~f[-1]) & 0xFF])
    return f                                                       # BAD_HEADER keeps corrupt sync (orig[0])


def original_payload(orig: bytes) -> bytes:
    """Payload bytes between the 5-byte header and the final XOR byte."""
    return bytes(orig[5:-1])


def ddmin(orig: bytes, cls, probe, budget: int = PROBE_BUDGET):
    """probe(candidate_frame_bytes) -> True if the SAME failure signature reproduces.
    Never mutates ``orig``. Returns dict with original/derived records."""
    P = original_payload(orig)
    n, probes = 2, 0
    best = P
    while len(P) >= 2:
        chunks = _split(P, n)
        found = False
        for i in range(len(chunks)):
            cand = b"".join(c for j, c in enumerate(chunks) if j != i)
            if probes >= budget:
                return _out(orig, cls, best, probes, True)
            probes += 1
            if probe(rebuild_candidate(orig, cls, cand)):
                P, best = cand, cand
                n = max(n - 1, 2)
                found = True
                break
        if not found:
            if n >= len(P):
                break
            n = min(2 * n, len(P))
    return _out(orig, cls, best, probes, False)


def _split(P: bytes, n: int):
    n = min(n, len(P))
    q, r = divmod(len(P), n)
    out, pos = [], 0
    for i in range(n):
        sz = q + (1 if i < r else 0)
        out.append(P[pos:pos + sz])
        pos += sz
    return out


def _out(orig, cls, P, probes, exhausted):
    cand = rebuild_candidate(orig, cls, P)
    return {"orig_len": len(original_payload(orig)), "min_len": len(P), "probes": probes,
            "bytes": cand, "payload": P, "budget_exhausted": exhausted,
            "ratio": (len(cand) / len(orig))}
