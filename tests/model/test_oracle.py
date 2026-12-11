"""UT-08, UT-09, NC-11, NC-12."""
import pytest
from af_model import *
from af_model.frame import MutClass, Expect, EXPECT_STATUS
from af_model.oracle import Reply, oracle_classify, oracle_classify_ex, ambiguity_reason, NOT_COUNTED, Heartbeat, Correlator, diag_update, OUTCOMES, CONFORMING

P = PROFILES["uno_uart"]


def case(cls):
    return mutation_build(Prng(5), cls, 77, P)


def rep(status, tc, seq_off=0, match="MATCHED"):
    return Reply(valid=True, status=status, seq=(tc.wire_seq + seq_off) & 0xFFFF, match=match)


@pytest.mark.parametrize("cls", list(MutClass))
def test_matrix_ut08(cls):
    tc = case(cls)
    none = Reply()
    for status in (0, 2, 3):
        r = rep(status, tc)
        got = oracle_classify(tc, r, False)
        if tc.expect == Expect.NONE:
            assert got == "UNEXPECTED_REPLY"
        elif EXPECT_STATUS[tc.expect] == status:
            assert got == "CONFORMS"
        else:
            assert got == "WRONG_STATUS"
    assert oracle_classify(tc, none, True) == ("EXPECTED_SILENCE" if tc.expect == Expect.NONE else "SILENT_GAP")
    mal = Reply(valid=True, status=0, seq=tc.wire_seq, match="MALFORMED")
    assert oracle_classify(tc, mal, False) == "UNEXPECTED_REPLY"
    if tc.expect != Expect.NONE:
        r = rep(EXPECT_STATUS[tc.expect], tc, seq_off=1)
        assert oracle_classify(tc, r, False) == "WRONG_SEQUENCE"
    # NC-11: transport fault never becomes a DUT outcome
    assert oracle_classify(tc, none, True, transport_ok=False) == "TRANSPORT_ERROR"


def test_seq_jump_correlates_on_wire_seq():
    tc = case(MutClass.SEQ_JUMP)
    assert oracle_classify(tc, rep(0, tc), False) == "CONFORMS"
    r = Reply(True, 0, tc.seq, 0, "MATCHED")
    assert oracle_classify(tc, r, False) == "WRONG_SEQUENCE"


def test_bad_len_contract_nc12():
    tc = case(MutClass.BAD_LEN)
    assert oracle_classify(tc, Reply(), True) == "SILENT_GAP"
    assert oracle_classify(tc, Reply(), True, bad_len_contract="silent") == "EXPECTED_SILENCE"
    assert oracle_classify(tc, rep(2, tc), False, bad_len_contract="silent") == "UNEXPECTED_REPLY"
    assert {"CONFORMS", "EXPECTED_SILENCE"} == CONFORMING


def test_outcome_vocabulary():
    assert "BAD_CRC" not in OUTCOMES and len(OUTCOMES) == 11 and "AMBIGUOUS" in OUTCOMES and "SILENT_GAP" in OUTCOMES


def test_correlator_labels():
    c = Correlator(); c.tx(5)
    assert c.rx(5) == "MATCHED" and c.rx(5) == "DUPLICATE"
    c.tx(6)
    assert c.rx(5) == "DUPLICATE" and c.rx(99) == "UNSOLICITED" and c.rx(6, well_formed=False) == "MALFORMED"
    c2 = Correlator(); c2.tx(1); c2.tx(2)
    assert c2.rx(1) == "LATE"


def test_diag_update():
    assert diag_update(1, 2, 0, 0)["reset"] and not diag_update(1, 1, 0, 3)["reset"]
    assert diag_update(1, 1, 0, 3)["fault_delta"] == 3


def test_heartbeat_ut09():
    hb = Heartbeat(350)
    assert not hb.alive(10**6) and not hb.loss(10**6)          # no edge seen -> not alive, no loss claim
    for i in range(1, 11):
        hb.edge(i * 100000)
    assert hb.alive(1000000 + 349000) and hb.alive(1350000) and not hb.alive(1351000)
    assert hb.loss(1351000)
    # noise edges (<10 ms) ignored: do not refresh liveness
    hb2 = Heartbeat(350); hb2.edge(1000000)
    assert not hb2.edge(1005000) and not hb2.edge(1009999) and hb2.edge(1010000)
    hb3 = Heartbeat(350); hb3.edge(1000000); hb3.edge(1003000)
    assert hb3.alive(1350000) and not hb3.alive(1351000)
    # resume after stop
    hb.edge(2000000); assert hb.alive(2100000)
    # slow 250 ms heartbeat is alive
    hb4 = Heartbeat(350)
    for i in range(1, 20):
        hb4.edge(i * 250000)
        assert hb4.alive(i * 250000 + 250000)
    # reset grace
    hb.reset_pulse(5000000)
    assert hb.in_grace(6999999) and not hb.loss(6000000) and not hb.alive(6000000)
    hb.edge(7100000); assert hb.alive(7200000) and not hb.in_grace(7100000)
    # overflow invalidates liveness evidence
    hb5 = Heartbeat(350); hb5.edge(1000000); hb5.overflow = 1
    assert not hb5.loss(9000000) and not hb5.valid_for_liveness()


# ---- DL-C02.1 AMBIGUOUS / SEQ_CONTAINS_SYNC ----
@pytest.mark.parametrize("seq,amb", [(0x08A5, True), (0xA508, True), (0xA5A5, True), (0x1234, False), (0x00A4, False)])
def test_bad_header_seq_with_sync_is_ambiguous(seq, amb):
    for cls in MutClass:
        tc = mutation_build(Prng(5), cls, seq, P)
        expect_amb = amb and cls == MutClass.BAD_HEADER
        assert (ambiguity_reason(tc) == "SEQ_CONTAINS_SYNC") == expect_amb
        for r, to in ((Reply(), True), (Reply(True, 0, tc.wire_seq, 0, "MATCHED"), False), (Reply(True, 2, 0, 0, "MATCHED"), False)):
            out, why = oracle_classify_ex(tc, r, to)
            assert (out == "AMBIGUOUS") == expect_amb and (why == "SEQ_CONTAINS_SYNC") == expect_amb
            # transport fault outranks ambiguity (NC-11)
            assert oracle_classify(tc, r, to, transport_ok=False) == "TRANSPORT_ERROR"


def test_ambiguous_is_neither_failure_nor_conformance():
    assert "AMBIGUOUS" in NOT_COUNTED and "AMBIGUOUS" not in CONFORMING
    from af_model.campaign import REWARDED
    assert "AMBIGUOUS" not in REWARDED


# ---- DL-C02.2 heartbeat loss after a reset pulse ----
def test_heartbeat_loss_after_reset_pulse_without_return():
    hb = Heartbeat(350); hb.edge(1000000); hb.reset_pulse(1200000)
    assert hb.in_grace(3199999) and not hb.loss(3199999)
    assert not hb.in_grace(3200000) and hb.loss(3200000)          # grace ends, no new edge -> loss (matches C++)
    assert hb.loss(9000000)


def test_heartbeat_reset_then_return_and_edge_cases():
    hb = Heartbeat(350); hb.edge(1000000); hb.reset_pulse(1200000); hb.edge(1500000)
    assert not hb.loss(3199999)
    hb.edge(3250000); assert not hb.loss(3500000)
    assert Heartbeat(350).loss(5000000) is False                  # never seen
    hb = Heartbeat(350); hb.reset_pulse(500000); assert not hb.loss(5000000)   # reset before any edge: no claim


# ---- DL-C02.3 malformed reply (valid=False, match=MALFORMED) ----
@pytest.mark.parametrize("cls", list(MutClass))
def test_malformed_invalid_reply_counts_as_reply(cls):
    tc = case(cls)
    assert oracle_classify(tc, Reply(valid=False, match="MALFORMED"), False) == "UNEXPECTED_REPLY"   # never SILENT_GAP/EXPECTED_SILENCE
    assert oracle_classify(tc, Reply(valid=True, match="MALFORMED", seq=tc.wire_seq), False) == "UNEXPECTED_REPLY"
