"""Phase table, class selection, adaptive layer, deterministic campaign (9.6.1, 9.6.6, 19.9)."""
from __future__ import annotations
from .frame import MutClass, NUM_CLASSES, CLASS_NAMES
from .prng import Prng
from .mutation import mutation_build, TestCase

PHASES = ["BASELINE", "BOUNDARY", "OVERLENGTH", "CHECKSUM", "MALFORMED", "RANDOM", "FREEFORM", "DONE"]
# weights order [VALID, EMPTY, MAX, OVER, CRC, TRUNC, RAND, HDR, LEN, SEQ]
PHASE_TABLE = [
    ("BASELINE", 0, 5000, [80, 15, 5, 0, 0, 0, 0, 0, 0, 0]),
    ("BOUNDARY", 5000, 10000, [10, 30, 40, 10, 0, 10, 0, 0, 0, 0]),
    ("OVERLENGTH", 10000, 15000, [5, 5, 10, 60, 5, 10, 5, 0, 0, 0]),
    ("CHECKSUM", 15000, 20000, [5, 5, 5, 10, 60, 5, 10, 0, 0, 0]),
    ("MALFORMED", 20000, 25000, [5, 5, 5, 10, 10, 20, 15, 15, 10, 5]),
    ("RANDOM", 25000, 30000, [5, 5, 5, 10, 10, 10, 30, 10, 10, 5]),
    ("FREEFORM", 30000, None, [10, 8, 8, 12, 12, 12, 18, 10, 8, 4]),
]
WEIGHTS = {name: w for name, _, _, w in PHASE_TABLE}
EPSILON_PCT = 10
WMAX_FACTOR = 4
# 19.9: never reward expected NAKs, expected silence, or transport errors.
REWARDED = {"UNEXPECTED_REPLY", "WRONG_STATUS", "WRONG_SEQUENCE", "SILENT_GAP", "HEARTBEAT_LOSS",
            "LIVENESS_LOSS", "RESET_DETECTED"}


def campaign_phase(elapsed_ms: int, duration_ms: int | None = None) -> str:
    """Phase for active elapsed time. Never indexes outside tables; DONE only if duration given."""
    if elapsed_ms < 0:
        elapsed_ms = 0
    if duration_ms is not None and elapsed_ms >= duration_ms:
        return "DONE"
    for name, lo, hi, _ in PHASE_TABLE:
        if hi is None or elapsed_ms < hi:
            return name
    return "FREEFORM"


class Scheduler:
    def __init__(self, rng: Prng, adaptive: bool = False):
        self.rng = rng
        self.adaptive = adaptive
        self._phase = None
        self.w = [0] * NUM_CLASSES
        self.base = [0] * NUM_CLASSES
        self.updates = []   # logged weight updates (19.9)

    def _enter(self, phase: str):
        if phase != self._phase:
            self._phase = phase
            self.base = list(WEIGHTS[phase]) if phase in WEIGHTS else [0] * NUM_CLASSES
            self.w = list(self.base)      # weights reset at each phase change

    def select(self, phase: str) -> MutClass:
        if phase not in WEIGHTS:
            phase = "FREEFORM" if phase == "DONE" else phase
        self._enter(phase)
        if not self.adaptive:
            return self._weighted(self.base)
        # adaptive: draw 1 = ranged(100) < EPSILON -> uniform over base>0 classes (draw 2), else weighted
        pos = [i for i, v in enumerate(self.base) if v > 0]
        if self.rng.range(100) < EPSILON_PCT:
            return MutClass(pos[self.rng.range(len(pos))])
        return self._weighted(self.w)

    def _weighted(self, w) -> MutClass:
        total = sum(w)
        roll = self.rng.range(total)
        cum = 0
        for i, v in enumerate(w):
            cum += v
            if roll < cum:
                return MutClass(i)
        raise AssertionError("unreachable")

    def reward(self, cls: MutClass, outcome: str):
        if not self.adaptive or outcome not in REWARDED:
            return
        i = int(cls)
        wmax = WMAX_FACTOR * self.base[i]
        new = min(wmax, self.w[i] + 1) if self.base[i] > 0 else 0
        self.updates.append({"cls": CLASS_NAMES[i], "outcome": outcome, "old": self.w[i], "new": new})
        self.w[i] = new


def generate_campaign(seed: int, profile, duration_ms: int, interval_ms: int | None = None, adaptive: bool = False):
    """Deterministic case stream (static unless adaptive). Virtual clock: case i at i*interval."""
    itv = interval_ms if interval_ms is not None else profile.interval_ms
    rng = Prng(seed)
    sch = Scheduler(rng, adaptive)
    cases, i, seq = [], 0, 0
    while i * itv < duration_ms:
        ph = campaign_phase(i * itv, duration_ms)
        before = rng.state
        cls = sch.select(ph)
        tc = mutation_build(rng, cls, seq, profile, idx=i, phase=ph)
        tc.prng_before = before              # includes the selection draws
        cases.append(tc)
        i += 1
        seq = (seq + 1) & 0xFFFF
    return cases


class ActiveClock:
    """Elapsed time excluding paused intervals (9.6.1)."""
    def __init__(self):
        self.active = 0
        self._last = None
        self.running = False

    def start(self, now_ms): self._last, self.running = now_ms, True

    def pause(self, now_ms):
        if self.running:
            self.active += now_ms - self._last
            self.running = False

    def resume(self, now_ms):
        if not self.running:
            self._last, self.running = now_ms, True

    def elapsed(self, now_ms):
        return self.active + ((now_ms - self._last) if self.running else 0)
