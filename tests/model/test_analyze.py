"""tools/analyze.py skeleton with SYNTHETIC fixtures (not data)."""
import csv, json, os
import pytest
import analyze as an
import fixtures as fx
from scipy.stats import beta


def test_wilson_known():
    lo, hi = an.wilson(0, 10); assert lo == 0.0 and abs(hi - 0.2775) < 1e-3
    lo, hi = an.wilson(10, 10); assert abs(hi - 1.0) < 1e-12 and abs(lo - 0.7225) < 1e-3
    lo, hi = an.wilson(50, 100); assert abs(lo - 0.4038) < 1e-3 and abs(hi - 0.5962) < 1e-3


def test_na_for_undefined():
    assert an.wilson(0, 0) == ("NA", "NA") and an.ratio(0, 0) == "NA" and an.clopper_pearson(0, 0) == ("NA", "NA")
    assert an.precision_recall(0, 0, 0) == {"precision": "NA", "recall": "NA"}
    p = an.proportion("x", 0, 0); assert p["value"] == "NA" and p["denominator"] == 0
    assert an.precision_recall(3, 1, 0) == {"precision": 0.75, "recall": 1.0}


def test_clopper_pearson():
    lo, hi = an.clopper_pearson(0, 10); assert lo == 0.0 and abs(hi - 0.3085) < 1e-3
    lo, hi = an.clopper_pearson(5, 10); assert abs(lo - 0.1871) < 1e-3 and abs(hi - 0.8129) < 1e-3
    with pytest.raises(ValueError):
        an.wilson(5, 3)


def test_summarise_counts_only_required_response():
    ev = [fx.run_start(1)]
    n = 2
    for seq, (expect, out) in enumerate([("ACK", "CONFORMS"), ("ACK", "SILENT_GAP"), ("NONE", "EXPECTED_SILENCE"), ("ACK", "TRANSPORT_ERROR")]):
        t = fx.tx(n, seq); t["expect"] = expect
        ev += [t, fx.outcome(n + 1, seq, out)]; n += 2
    ev.append(fx.run_end(n, 4))
    s = an.summarise_run(ev)
    rc = s["reply_conformance"]
    assert (rc["numerator"], rc["denominator"]) == (1, 2) and rc["value"] == 0.5 and rc["ci_method"] == "wilson95" and s["packets"] == 4


def test_cli_writes_only_to_processed_and_excludes_invalid(tmp_path):
    raw = tmp_path / "raw"; (raw / "r1").mkdir(parents=True); (raw / "r2").mkdir(parents=True)
    for d in ("r1", "r2"):
        ev = fx.good_run(5); ev[0]["flags"] = "MEASUREMENT"   # synthetic fixture; flags must be MEASUREMENT or the run is invalid (spec 12)
        with open(raw / d / "run.jsonl", "w") as f:
            f.writelines(fx.lines(ev))
    before = (raw / "r1" / "run.jsonl").read_bytes()
    man = raw / "MANIFEST.csv"
    with open(man, "w", newline="") as f:
        w = csv.writer(f); w.writerow(["run_dir", "validity"]); w.writerow(["r1", "valid"]); w.writerow(["r2", "invalid"])
    with pytest.raises(SystemExit):
        an.main(["--manifest", str(man), "--out", str(tmp_path / "elsewhere")])
    out = tmp_path / "processed"
    assert an.main(["--manifest", str(man), "--out", str(out)]) == 0
    rows = list(csv.DictReader(open(out / "run_summary.csv")))
    assert len(rows) == 1 and rows[0]["run_dir"] == "r1" and rows[0]["denominator"] == "2"  # 5 frames - 3 warm-up (spec 12)
    assert "r2" in open(out / "excluded_runs.txt").read()
    assert (raw / "r1" / "run.jsonl").read_bytes() == before
