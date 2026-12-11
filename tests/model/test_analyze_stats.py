"""Statistics helpers of tools/analyze.py. Inputs are hand-computed toy cases (SYNTHETIC, not data)."""
import math
import pytest
import analyze as an


def test_poisson_exact_interval_known():
    # k=0 events in 1000 units: upper bound = -ln(0.025) = 3.688879 per 1000
    v, lo, hi = an.poisson_rate_ci(0, 1000)
    assert v == 0 and lo == 0 and abs(hi - 3.688879) < 1e-4
    v, lo, hi = an.poisson_rate_ci(10, 1000)       # Garwood: 4.7954 .. 18.3904
    assert abs(lo - 4.7954) < 1e-3 and abs(hi - 18.3904) < 1e-3
    assert an.poisson_rate_ci(3, 0) == ("NA", "NA", "NA")


def test_mcnemar_exact_and_holm():
    assert an.mcnemar_exact(0, 0) == "NA"
    assert abs(an.mcnemar_exact(0, 5) - 0.0625) < 1e-12        # 2 * 0.5^5
    assert abs(an.mcnemar_exact(3, 3) - 1.0) < 1e-12
    adj = an.holm([0.01, "NA", 0.04, 0.03])
    assert adj[1] == "NA" and abs(adj[0] - 0.03) < 1e-12 and abs(adj[3] - 0.06) < 1e-12 and abs(adj[2] - 0.06) < 1e-12


def test_km_toy_with_censoring():
    c = an.km_curve([1, 2, 3, 4], [True, False, True, True])   # S(1)=3/4, S(3)=3/4*1/2, S(4)=0
    s = {t: x for t, _, _, _, x in c}
    assert s[1] == 0.75 and s[2] == 0.75 and abs(s[3] - 0.375) < 1e-12 and s[4] == 0.0
    assert an.km_median(c) == 3
    assert an.km_median(an.km_curve([5, 5], [False, False])) == "NA"       # median not reached
    assert an.km_curve([2, 2, 2], [True, True, True])[0][4] == 0.0         # ties


def test_logrank_toy_hand_computed():
    # A events at 1,2 ; B events at 3,4. O_A=2, E_A=0.5+1/3, V=0.25+2/9
    chi, p = an.logrank([1, 2], [True, True], [3, 4], [True, True])
    exp = (2 - (0.5 + 1 / 3)) ** 2 / (0.25 + 2 / 9)
    assert abs(chi - exp) < 1e-9 and abs(chi - 2.8824) < 1e-3 and 0.08 < p < 0.10
    assert an.logrank([], [], [1], [True]) == ("NA", "NA")
    assert an.logrank([1, 1], [False, False], [1], [False]) == ("NA", "NA")   # no events -> variance 0


def test_bootstrap_is_deterministic_and_brackets_median():
    xs = [10, 12, 11, 15, 9, 14, 13, 12, 10, 16]
    a, b = an.bootstrap_median_ci(xs), an.bootstrap_median_ci(xs)
    assert a == b and a[1] <= a[0] <= a[2] and a[0] == 12
    assert an.bootstrap_median_ci([]) == ("NA", "NA", "NA")
    d = an.bootstrap_paired_diff_ci([1, 1, 0, 1], [0, 1, 0, 0], "mean")
    assert d[0] == 0.5 and d[1] <= 0.5 <= d[2] and an.bootstrap_paired_diff_ci([], []) == ("NA", "NA", "NA")


def test_na_not_zero_for_empty_quartiles_and_median():
    assert an.median([]) == "NA" and an.quartiles([]) == ("NA", "NA")
    assert an.median([1, 2, 3, 4]) == 2.5


def test_proportion_methods_and_invalid_k():
    p = an.proportion("x", 0, 10, "clopper_pearson95")
    assert p["ci_method"] == "clopper_pearson95" and abs(p["ci_hi"] - 0.3085) < 1e-3
    with pytest.raises(ValueError):
        an.clopper_pearson(11, 10)
