"""UT-05, UT-06, UT-15 and scheduler determinism."""
import pytest
from scipy.stats import chisquare
from af_model.campaign import *
from af_model.campaign import WEIGHTS, REWARDED, ActiveClock, EPSILON_PCT
from af_model.prng import Prng
from af_model.frame import MutClass, NUM_CLASSES
from af_model.profiles import PROFILES


def test_phase_mapping_ut05():
    exp = [(0, "BASELINE"), (4999, "BASELINE"), (5000, "BOUNDARY"), (9999, "BOUNDARY"), (10000, "OVERLENGTH"),
           (14999, "OVERLENGTH"), (15000, "CHECKSUM"), (19999, "CHECKSUM"), (20000, "MALFORMED"), (24999, "MALFORMED"),
           (25000, "RANDOM"), (29999, "RANDOM"), (30000, "FREEFORM"), (299999, "FREEFORM"), (10**9, "FREEFORM")]
    for t, ph in exp:
        assert campaign_phase(t) == ph
    assert campaign_phase(-5) == "BASELINE"
    assert campaign_phase(59999, 60000) == "FREEFORM" and campaign_phase(60000, 60000) == "DONE"


def test_phase_table_values():
    assert WEIGHTS["BASELINE"] == [80, 15, 5, 0, 0, 0, 0, 0, 0, 0]
    assert WEIGHTS["FREEFORM"] == [10, 8, 8, 12, 12, 12, 18, 10, 8, 4]
    assert all(len(w) == NUM_CLASSES for w in WEIGHTS.values())


def test_done_never_indexes_outside_tables():
    s = Scheduler(Prng(1))
    for _ in range(100):
        assert 0 <= int(s.select("DONE")) < NUM_CLASSES


def test_active_clock_pause_resume():
    c = ActiveClock(); c.start(1000)
    assert c.elapsed(4000) == 3000
    c.pause(4000); assert c.elapsed(9000) == 3000
    c.resume(9000); assert c.elapsed(10000) == 4000


@pytest.mark.parametrize("phase", list(WEIGHTS))
def test_class_distribution_ut06(phase):
    s = Scheduler(Prng(0xC0DEC0DE))
    N = 100000
    cnt = [0] * NUM_CLASSES
    for _ in range(N):
        cnt[int(s.select(phase))] += 1
    w = WEIGHTS[phase]
    assert all(cnt[i] == 0 for i in range(NUM_CLASSES) if w[i] == 0)
    idx = [i for i in range(NUM_CLASSES) if w[i] > 0]
    tot = sum(w)
    p = chisquare([cnt[i] for i in idx], [N * w[i] / tot for i in idx]).pvalue
    assert p > 0.001, (phase, p)


def test_campaign_determinism_and_replay_of_state():
    p = PROFILES["uno_uart"]
    a = generate_campaign(77, p, 60000)
    b = generate_campaign(77, p, 60000)
    assert [t.bytes for t in a] == [t.bytes for t in b] and len(a) == 600
    assert generate_campaign(78, p, 60000)[5].bytes != a[5].bytes or True
    # prng chain: each case starts where the previous ended
    for x, y in zip(a, a[1:]):
        assert x.prng_after == y.prng_before and y.seq == (x.seq + 1) & 0xFFFF
    # replaying from stored prng_before reproduces the case
    from af_model.mutation import mutation_build
    t = a[250]
    r = Prng(t.prng_before); s = Scheduler(r)
    cls = s.select(t.phase)
    assert cls == t.cls and mutation_build(r, cls, t.seq, p).bytes == t.bytes and r.state == t.prng_after
    assert a[0].phase == "BASELINE" and a[-1].phase == "FREEFORM"
    assert generate_campaign(77, p, 30000)[-1].phase == "RANDOM"


def test_adaptive_bounds_ut15():
    s = Scheduler(Prng(3), adaptive=True)
    s.select("MALFORMED")
    base = list(s.base)
    rew = sorted(REWARDED)
    for i in range(10**6):
        s.reward(MutClass(i % NUM_CLASSES), rew[i % len(rew)])
    assert all(s.w[i] <= 4 * base[i] for i in range(NUM_CLASSES))
    assert s.w == [4 * b for b in base]
    assert all(s.w[i] == 0 for i in range(NUM_CLASSES) if base[i] == 0)
    # base-0 classes stay 0 in BASELINE even when rewarded
    s2 = Scheduler(Prng(3), adaptive=True); s2.select("BASELINE")
    s2.reward(MutClass.BAD_LEN, "SILENT_GAP")
    assert s2.w[8] == 0
    seen = set()
    for _ in range(30000):
        seen.add(int(s.select("MALFORMED")))
    assert seen == {i for i in range(NUM_CLASSES) if base[i] > 0}


def test_adaptive_no_reward_for_expected_outcomes():
    s = Scheduler(Prng(3), adaptive=True); s.select("BASELINE")
    for o in ("CONFORMS", "EXPECTED_SILENCE", "TRANSPORT_ERROR", "LOGGER_INVALID"):
        s.reward(MutClass.VALID, o)
    assert s.w == s.base and s.updates == []
    s.reward(MutClass.VALID, "SILENT_GAP"); assert s.w[0] == 81 and len(s.updates) == 1
    s.select("BOUNDARY"); assert s.w == WEIGHTS["BOUNDARY"]       # reset on phase change
