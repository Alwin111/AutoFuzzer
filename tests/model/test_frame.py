"""UT-02, UT-03, UT-04, UT-07 (model side), plus DUT-contract cross-check of the expected table."""
import pytest
from af_model import *
from af_model.frame import (MutClass, Expect, frame_xor, verify_frame_xor, parse_reply, parse_diag, build_diag_reply,
                            stream_extract, EXPECTED, max_frame_bytes)
from af_model.mutation import a5_violations, a5_scan
from af_model.dut_model import dut_replies

PROFS = [PROFILES["uno_uart"], PROFILES["uno_i2c"]]


def indep_xor(frame_prefix):
    x = 0
    for v in frame_prefix[1:]:
        x ^= v
    return x


def test_xor_eq1_known():
    f = frame_build_valid(1, 0x0201, bytes([0x10, 0x20]))
    assert f == bytes([0xA5, 1, 2, 0x01, 0x02, 0x10, 0x20, 1 ^ 2 ^ 1 ^ 2 ^ 0x10 ^ 0x20])
    assert frame_xor(f[:-1]) == f[-1] and frame_xor(f, len(f) - 1) == f[-1]


def test_expected_table_ut03():
    exp = {"VALID": "ACK", "EMPTY": "ACK", "MAX_LEN": "ACK", "OVERLENGTH": "NAK_LENGTH", "BAD_CHECKSUM": "NAK_CHECKSUM",
           "TRUNCATED": "NONE", "RANDOM": "ACK", "BAD_HEADER": "NONE", "BAD_LEN": "NAK_LENGTH", "SEQ_JUMP": "ACK"}
    assert {c.name: frame_expected(c).name for c in MutClass} == exp
    assert MutClass.BAD_CRC is MutClass.BAD_CHECKSUM and MutClass.BAD_CRC.name == "BAD_CHECKSUM"


@pytest.mark.parametrize("prof", PROFS, ids=lambda p: p.id)
def test_frames_ut02(prof):
    n_seeds = 1000
    sizes = {}
    for cls in MutClass:
        for seed in range(1, n_seeds + 1):
            tc = mutation_build(Prng(seed), cls, seed & 0xFFFF, prof)
            b = tc.bytes
            assert b == mutation_build(Prng(seed), cls, seed & 0xFFFF, prof).bytes      # determinism
            assert len(b) == tc.len_full and tc.len_tx <= tc.len_full <= 64
            assert b[1] == 1                                                          # CMD
            declared = b[2]
            if cls == MutClass.BAD_CHECKSUM:
                assert b[-1] == (~indep_xor(b[:-1])) & 0xFF
            elif cls != MutClass.TRUNCATED or True:
                assert b[-1] == indep_xor(b[:-1])
            if cls not in (MutClass.BAD_LEN,):
                assert len(b) == 6 + declared
            assert (b[0] == 0xA5) == (cls != MutClass.BAD_HEADER)
            assert tc.expect == EXPECTED[cls] and tc.prng_before == seed
            sizes[cls] = (tc.len_full, tc.len_tx)
    if prof.id == "uno_uart":
        assert sizes[MutClass.VALID][0] == 14 and sizes[MutClass.EMPTY][0] == 6 and sizes[MutClass.MAX_LEN][0] == 38
        assert sizes[MutClass.OVERLENGTH][0] == 51 and sizes[MutClass.TRUNCATED] == (18, 9)
    else:
        assert sizes[MutClass.MAX_LEN][0] == 22 and sizes[MutClass.OVERLENGTH][0] == 30
    assert sizes[MutClass.BAD_LEN][0] == 14 and sizes[MutClass.EMPTY][0] == 6


def test_class_specifics():
    p = PROFILES["uno_uart"]
    tc = mutation_build(Prng(4), MutClass.SEQ_JUMP, 10, p)
    assert tc.wire_seq != tc.seq and (tc.wire_seq - 10) & 0xFFFF >= 0x100 and verify_frame_xor(tc.bytes)
    tc = mutation_build(Prng(4), MutClass.BAD_LEN, 10, p)
    assert tc.bytes[2] == 0xFF and len(tc.bytes) == 14
    tc = mutation_build(Prng(4), MutClass.RANDOM, 10, p)
    assert 1 <= tc.bytes[2] <= p.max_payload
    tc = mutation_build(Prng(4), MutClass.TRUNCATED, 10, p)
    assert tc.bytes[2] == 12 and tc.len_full == 18 and tc.len_tx == 9 and tc.tx_bytes == tc.bytes[:9]
    # overlength payload drawn once: PRNG advanced exactly 45 draws (no rejection sampling for bytes)
    r = Prng(4); tc = mutation_build(r, MutClass.OVERLENGTH, 0, p)
    ref = Prng(4)
    for _ in range(45):
        ref.next()
    assert r.state == ref.state


def test_bad_header_sync_distribution_and_never_a5():
    p = PROFILES["uno_uart"]
    seen = set()
    for s in range(1, 20000):
        sync = mutation_build(Prng(s), MutClass.BAD_HEADER, 0, p).bytes[0]
        assert 1 <= sync <= 255 and sync != 0xA5
        seen.add(sync)
    assert len(seen) == 254


def test_no_stray_a5_ut04():
    p = PROFILES["uno_uart"]
    bad = 0
    for cls in (MutClass.BAD_HEADER, MutClass.TRUNCATED):
        for s in range(1, 50001):
            seq = (s * 257) & 0xFFFF
            tc = mutation_build(Prng(s), cls, seq, p)
            bad += a5_violations(tc)
    assert bad == 0   # 100,000 frames total


def test_a5_scan_counts_ambiguous_bad_header_cases_explicitly():
    """DL-C02.1: BAD_HEADER with SEQ byte 0xA5 is counted (AMBIGUOUS / SEQ_CONTAINS_SYNC), not silently skipped."""
    p = PROFILES["uno_uart"]
    cases = [mutation_build(Prng(s), MutClass.BAD_HEADER, s & 0xFFFF, p) for s in range(1, 100001)]
    res = a5_scan(cases)
    indep = sum(1 for c in cases if c.bytes[3] == 0xA5 or c.bytes[4] == 0xA5)    # independent scan of the wire bytes
    assert res["scanned"] == 100000 and res["violations"] == 0
    assert res["ambiguous_seq_sync"] == indep > 0
    assert 100000 / 200 < res["ambiguous_seq_sync"] < 100000 / 80       # ~1/128
    assert a5_scan([mutation_build(Prng(1), MutClass.BAD_HEADER, 0x08A5, p)])["ambiguous_seq_sync"] == 1
    assert a5_scan([mutation_build(Prng(1), MutClass.TRUNCATED, 0x08A5, p)])["ambiguous_seq_sync"] == 0


def test_dut_contract_matches_expected_table():
    for prof in PROFS:
        for cls in MutClass:
            for s in range(1, 200):
                tc = mutation_build(Prng(s), cls, 5, prof)
                got = dut_replies(tc.tx_bytes, prof.max_payload)
                e = tc.expect
                if e == Expect.NONE:
                    assert got == [], (cls, s)
                else:
                    assert got == [(tc.wire_seq, {Expect.ACK: 0, Expect.NAK_LENGTH: 2, Expect.NAK_CHECKSUM: 3}[e])], (cls, s)


def test_reply_parser_ut07():
    assert parse_reply(bytes([0x5A, 0x34, 0x12, 3])) == {"seq": 0x1234, "status": 3}
    assert parse_reply(bytes([0x5A, 0, 0])) is None and parse_reply(bytes([0x5B, 0, 0, 0])) is None
    d = build_diag_reply(0x0102, 3, 1, 2, 0x0304)
    assert len(d) == 11 and d[0] == 0x5B
    assert parse_diag(d) == {"seq": 0x0102, "boot": 3, "flags": 1, "fcount": 2, "fseq": 0x0304}
    assert parse_diag(d[:-1] + bytes([d[-1] ^ 4])) is None       # bad XOR
    assert parse_diag(d[:10]) is None                            # truncated
    ok = bytes([0x5A, 1, 0, 0])
    # clean, noisy prefix, duplicate, split-then-joined
    assert stream_extract(ok) == [("reply", {"seq": 1, "status": 0})]
    assert stream_extract(b"\x00\xFF" + ok + ok + d) == [("reply", {"seq": 1, "status": 0})] * 2 + [("diag", parse_diag(d))]
    assert stream_extract(ok[:2]) == []                          # truncated tail ignored
    assert stream_extract(ok[:2] + ok)[0][0] in ("reply",)       # re-sync after partial
    bad = d[:-1] + bytes([d[-1] ^ 1])
    assert stream_extract(bad)[0][0] == "malformed"
    assert parse_reply(bytes([0x5A, 0xFF, 0xFF, 0])) == {"seq": 0xFFFF, "status": 0}   # 16-bit SEQ


def test_max_frame_bytes():
    assert max_frame_bytes(32) == 38 and max_frame_bytes(16) == 22
