"""UT-10 (replay verbatim), UT-11 (ddmin), UT-13 (pacing)."""
import pytest
from af_model import *
from af_model.frame import MutClass, verify_frame_xor
from af_model.replay import replay, classify_replay, ddmin, original_payload, rebuild_candidate
from af_model.profiles import uart_wire_time_ms

P = PROFILES["uno_uart"]


def test_classify():
    assert classify_replay(5, 5) == "DETERMINISTIC" and classify_replay(2, 5) == "INTERMITTENT" and classify_replay(0, 5) == "NOT_REPRODUCED"
    with pytest.raises(ValueError):
        classify_replay(6, 5)


def test_replay_sends_stored_bytes_ut10():
    tc = mutation_build(Prng(8), MutClass.BAD_CHECKSUM, 3, P)
    orig = bytes(tc.bytes)
    sent, resets = [], []
    res = replay(tc.bytes, "cold", 5, sent.append, reset=lambda: resets.append(1), failed=lambda: True)
    assert sent == [orig] * 5 and len(resets) == 5 and res["class"] == "DETERMINISTIC" and tc.bytes == orig
    sent.clear(); resets.clear()
    it = iter([True, False, True, False, False])
    res = replay(orig, "warm", 5, sent.append, reset=lambda: resets.append(1), failed=lambda: next(it))
    assert resets == [] and res["k"] == 2 and res["class"] == "INTERMITTENT"
    with pytest.raises(ValueError):
        replay(b"", "cold", 3, sent.append, failed=lambda: True)


def test_ddmin_7e_ut11():
    for _ in range(1):
        for pos in (0, 5, 17, 31):
            tc = mutation_build(Prng(9), MutClass.MAX_LEN, 3, P)
            pl = bytearray(original_payload(tc.bytes)); pl[pos] = 0x7E
            orig = rebuild_candidate(tc.bytes, MutClass.MAX_LEN, bytes(pl))
            keep = bytes(orig)
            r = ddmin(orig, MutClass.MAX_LEN, lambda c: 0x7E in original_payload(c))
            assert r["min_len"] == 1 and r["payload"] == b"\x7E" and r["probes"] <= 64 and not r["budget_exhausted"]
            assert orig == keep and verify_frame_xor(r["bytes"]) and r["bytes"][2] == 1
            assert r["orig_len"] == 32 and abs(r["ratio"] - 7 / 38) < 1e-9


def test_ddmin_preserves_class_property_and_budget():
    tc = mutation_build(Prng(2), MutClass.BAD_CHECKSUM, 3, P)
    r = ddmin(tc.bytes, MutClass.BAD_CHECKSUM, lambda c: True)
    assert r["min_len"] == 1 and not verify_frame_xor(r["bytes"])     # still a bad checksum
    tc = mutation_build(Prng(2), MutClass.BAD_HEADER, 3, P)
    r = ddmin(tc.bytes, MutClass.BAD_HEADER, lambda c: True)
    assert r["bytes"][0] == tc.bytes[0] != 0xA5
    tc = mutation_build(Prng(2), MutClass.BAD_LEN, 3, P)
    r = ddmin(tc.bytes, MutClass.BAD_LEN, lambda c: True)
    assert r["bytes"][2] == 0xFF
    # budget: never reproduces -> stops at <= 64 probes
    tc = mutation_build(Prng(2), MutClass.OVERLENGTH, 3, P)
    r = ddmin(tc.bytes, MutClass.OVERLENGTH, lambda c: False, budget=64)
    assert r["probes"] <= 64 and r["min_len"] == 45
    r = ddmin(tc.bytes, MutClass.OVERLENGTH, lambda c: False, budget=5)
    assert r["probes"] == 5 and r["budget_exhausted"]


def test_pacing_ut13():
    assert abs(uart_wire_time_ms(51, 9600) - 53.1) < 0.1 and abs(uart_wire_time_ms(4, 9600) - 4.2) < 0.1
    assert abs(uart_wire_time_ms(51, 115200) - 4.4) < 0.1 and abs(uart_wire_time_ms(4, 115200) - 0.35) < 0.1


def test_profiles_and_unknown():
    assert profile_get("nope") is None
    assert (PROFILES["uno_i2c"].max_payload, PROFILES["uno_i2c"].overlength_len) == (16, 24)
    assert all(p.overlength_len > p.max_payload and p.t_hb_ms == 350 for p in PROFILES.values())
