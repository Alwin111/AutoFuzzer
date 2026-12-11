"""Deterministic PRNG, spec 9.6.1 / 19.2.

Version ``xorshift32-reject-v2`` (normative): xorshift32 (13,17,5) with
rejection-sampled bounded range. ``xorshift32-modulo-v1`` is the inherited
v2.1 modulo range and exists only so old vectors can be compared; the two
versions must never be mixed inside one campaign.
"""
from __future__ import annotations

U32 = 0xFFFFFFFF
VERSION_V2 = "xorshift32-reject-v2"
VERSION_V1 = "xorshift32-modulo-v1"
VERSIONS = (VERSION_V2, VERSION_V1)


class SeedError(ValueError):
    """Raised for seed 0 or an out-of-range seed (no silent remap, 19.2)."""


def xorshift32_step(x: int) -> int:
    x &= U32
    x ^= (x << 13) & U32
    x ^= x >> 17
    x ^= (x << 5) & U32
    return x & U32


class Prng:
    def __init__(self, seed: int, version: str = VERSION_V2):
        if version not in VERSIONS:
            raise ValueError("unknown PRNG version %r" % (version,))
        if not isinstance(seed, int) or isinstance(seed, bool) or not (0 < seed <= U32):
            raise SeedError("seed must be an integer in 1..0xFFFFFFFF (seed 0 is rejected): %r" % (seed,))
        self.version = version
        self.seed = seed
        self.state = seed

    def next(self) -> int:
        self.state = xorshift32_step(self.state)
        return self.state

    def byte(self) -> int:
        return self.next() & 0xFF

    def range(self, n: int) -> int:
        """Uniform value in [0, n). n == 0 -> 0 (no draw)."""
        if n == 0:
            return 0
        if n < 0 or n > U32:
            raise ValueError("range n out of u32")
        if self.version == VERSION_V1:
            return self.next() % n
        limit = U32 - (U32 % n)          # spec 19.2 formula, taken literally
        while True:
            x = self.next()
            if x < limit:
                return x % n

    def clone(self) -> "Prng":
        p = Prng(self.state, self.version)
        p.seed = self.seed
        return p
