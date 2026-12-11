"""Oracle, reply correlation, heartbeat (spec 9.6.2, 19.5, 19.6, NC-11, NC-12)."""
from __future__ import annotations
from dataclasses import dataclass
from .frame import Expect, EXPECT_STATUS, MutClass

OUTCOMES = ["CONFORMS", "EXPECTED_SILENCE", "UNEXPECTED_REPLY", "WRONG_STATUS", "WRONG_SEQUENCE", "SILENT_GAP",
            "TRANSPORT_ERROR", "HEARTBEAT_LOSS", "RESET_DETECTED", "LOGGER_INVALID", "AMBIGUOUS"]
CONFORMING = {"CONFORMS", "EXPECTED_SILENCE"}
# DL-C02.1: AMBIGUOUS is neither a DUT failure nor conformance; it is recorded with a reason code and excluded
# from both numerator and denominator of conformance ratios and from adaptive rewards.
NOT_COUNTED = {"AMBIGUOUS", "TRANSPORT_ERROR", "LOGGER_INVALID"}
REASON_SEQ_CONTAINS_SYNC = "SEQ_CONTAINS_SYNC"
AMBIGUITY_REASONS = [REASON_SEQ_CONTAINS_SYNC]
MATCH_KINDS = ["MATCHED", "LATE", "DUPLICATE", "UNSOLICITED", "MALFORMED", "NO_REPLY"]


@dataclass
class Reply:
    valid: bool = False
    status: int = 0
    seq: int = 0
    t_rx_us: int = 0
    match: str = "NO_REPLY"


def effective_expect(tc, bad_len_contract: str = "nak") -> Expect:
    """NC-12: BAD_LEN expectation is a per-DUT parser contract.
    'nak'    -> NAK_LENGTH (default, spec table)
    'silent' -> NONE (DUT discards/closes without replying; recorded as measured contract outcome)"""
    if tc.cls == MutClass.BAD_LEN and bad_len_contract == "silent":
        return Expect.NONE
    return tc.expect


def ambiguity_reason(tc):
    """DL-C02.1. A BAD_HEADER frame whose SEQ_L or SEQ_H is 0xA5 can start a spurious frame in a hunting DUT parser
    (the SEQ byte is read as SYNC). SEQ is a counter and cannot be redrawn, so the case is AMBIGUOUS, reason
    SEQ_CONTAINS_SYNC. Returns the reason code or None."""
    if tc.cls == MutClass.BAD_HEADER and ((tc.wire_seq & 0xFF) == 0xA5 or ((tc.wire_seq >> 8) & 0xFF) == 0xA5):
        return REASON_SEQ_CONTAINS_SYNC
    return None


def oracle_classify_ex(tc, reply: Reply, timeout: bool, transport_ok: bool = True, bad_len_contract: str = "nak"):
    """Returns (outcome, reason). reason is None except for AMBIGUOUS."""
    if not transport_ok:
        return "TRANSPORT_ERROR", None     # NC-11: transport fault is never a DUT outcome
    why = ambiguity_reason(tc)
    if why is not None:
        return "AMBIGUOUS", why            # DL-C02.1: not a DUT failure, not conformance, whatever the DUT did
    return oracle_classify(tc, reply, timeout, transport_ok, bad_len_contract), None


def oracle_classify(tc, reply: Reply, timeout: bool, transport_ok: bool = True,
                    bad_len_contract: str = "nak") -> str:
    """Application-conformance channel only. Heartbeat/reset are separate channels."""
    if not transport_ok:
        return "TRANSPORT_ERROR"           # NC-11: transport fault is never a DUT outcome
    if ambiguity_reason(tc) is not None:
        return "AMBIGUOUS"                 # DL-C02.1
    exp = effective_expect(tc, bad_len_contract)
    # DL-C02.3: bytes that arrived but failed the reply parser (valid=False, match=MALFORMED) are a reply, not silence
    got = reply is not None and (reply.valid or reply.match == "MALFORMED")
    if exp == Expect.NONE:
        return "UNEXPECTED_REPLY" if got else "EXPECTED_SILENCE"
    if not got:
        return "SILENT_GAP"                 # reply required, transport healthy
    if reply.match == "MALFORMED":
        return "UNEXPECTED_REPLY"
    if reply.match != "MATCHED" or reply.seq != tc.wire_seq:
        return "WRONG_SEQUENCE"
    if reply.status != EXPECT_STATUS[exp]:
        return "WRONG_STATUS"
    return "CONFORMS"


def diag_update(prev_boot, boot, prev_fcount, fcount):
    """Ground-truth channel: boot change => RESET_DETECTED; fcount delta recorded."""
    return {"reset": prev_boot is not None and boot != prev_boot,
            "fault_delta": (fcount - prev_fcount) if prev_fcount is not None else 0}


class Correlator:
    """Reply correlation labels (19.5): an unmatched reply is never assigned to the latest frame."""
    def __init__(self):
        self.outstanding = None
        self.done = set()
        self.history = []

    def tx(self, wire_seq):
        self.outstanding = wire_seq
        self.history.append(wire_seq)

    def rx(self, seq, well_formed=True):
        if not well_formed:
            return "MALFORMED"
        if seq == self.outstanding and seq not in self.done:
            self.done.add(seq)
            return "MATCHED"
        if seq in self.done:
            return "DUPLICATE"
        if seq in self.history:
            return "LATE"
        return "UNSOLICITED"


class Heartbeat:
    """9.6.2/19.6. Times in microseconds. Edges closer than 10 ms to the last accepted edge are ignored."""
    DEBOUNCE_US = 10000
    GRACE_US = 2000000

    def __init__(self, t_hb_ms=350):
        self.t_hb_us = t_hb_ms * 1000
        self.last_edge = None
        self.edge_seen = False
        self.ever_seen = False          # a heartbeat edge was observed earlier in this run (survives reset pulses)
        self.overflow = 0
        self.grace_until = None

    def edge(self, t_us):
        if self.last_edge is not None and t_us - self.last_edge < self.DEBOUNCE_US:
            return False
        self.last_edge = t_us
        self.edge_seen = True
        self.ever_seen = True
        return True

    def reset_pulse(self, t_us):
        self.edge_seen = False
        self.last_edge = None
        self.grace_until = t_us + self.GRACE_US

    def in_grace(self, now_us):
        return self.grace_until is not None and now_us < self.grace_until

    def alive(self, now_us):
        return self.edge_seen and (now_us - self.last_edge) <= self.t_hb_us

    def loss(self, now_us):
        """HEARTBEAT_LOSS requires a heartbeat previously observed in this run, no overflow, outside grace.
        DL-C02.2: after a reset pulse the 2 s grace ends; if no new edge arrived, loss is reported (alive() is False
        because edge_seen was cleared), matching C++ heartbeat_loss()."""
        if self.overflow or self.in_grace(now_us) or not self.ever_seen:
            return False
        return not self.alive(now_us)

    def valid_for_liveness(self):
        return self.overflow == 0
