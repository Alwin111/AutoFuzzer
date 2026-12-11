"""UT-01 (model side): PRNG contract, spec 19.2."""
import hashlib, struct
import pytest
from af_model.prng import Prng, SeedError, VERSION_V2, VERSION_V1, U32


def ref_xorshift(x):  # independent re-implementation
    x ^= (x << 13) & 0xFFFFFFFF
    x ^= x >> 17
    x ^= (x << 5) & 0xFFFFFFFF
    return x


def test_known_first_value_seed1():
    assert Prng(1).next() == 270369


@pytest.mark.parametrize("seed", [1, 0xC0DEC0DE, 0xFFFFFFFF])
def test_10000_outputs_match_independent_impl(seed):
    r, x = Prng(seed), seed
    for _ in range(10000):
        x = ref_xorshift(x)
        assert r.next() == x
        assert x != 0


@pytest.mark.parametrize("bad", [0, -1, 1 << 32, 1.5, True, None])
def test_seed_rejected_no_remap(bad):
    with pytest.raises(SeedError):
        Prng(bad)


def test_range_zero_no_draw():
    r = Prng(1); s = r.state
    assert r.range(0) == 0 and r.state == s


def test_range_rejection_formula_and_bounds():
    for n in (1, 2, 3, 7, 254, 255, 0xFF00, 0x80000001, 0xFFFFFFFF):
        r, ref = Prng(0xC0DEC0DE), Prng(0xC0DEC0DE)
        limit = U32 - (U32 % n)
        for _ in range(300):
            v = r.range(n)
            while True:
                x = ref.next()
                if x < limit:
                    break
            assert v == x % n < n
            assert r.state == ref.state


def test_range_redraws_on_rejected_value():
    # n = 0xC0000000: limit = 0xFFFFFFFF - 0x3FFFFFFF = 0xC0000000 -> large outputs are redrawn (state advances by >1)
    seed = next(s for s in range(0x80000000, 0x80100000) if Prng(s).next() >= 0xC0000000)   # first value is rejected
    r = Prng(seed)
    first = Prng(seed).next()
    assert first >= 0xC0000000
    v = r.range(0xC0000000)
    assert r.state != first and v < 0xC0000000


def test_v1_modulo_distinct_and_separately_named():
    assert VERSION_V2 == "xorshift32-reject-v2" and VERSION_V1 == "xorshift32-modulo-v1"
    a, b = Prng(5, VERSION_V1), Prng(5)
    assert a.range(10) == Prng(5).next() % 10
    with pytest.raises(ValueError):
        Prng(5, "other")


def test_byte_is_low_8_bits():
    a, b = Prng(9), Prng(9)
    for _ in range(50):
        assert a.byte() == b.next() & 0xFF
