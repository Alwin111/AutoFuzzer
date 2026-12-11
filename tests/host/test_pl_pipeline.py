"""PL-01..PL-05 pipeline tests and analyze.py behaviour on SYNTHETIC fixtures (tests/host/synth.py). Host only; not data.

Evidence: these prove the code path reported == recorded for constructed inputs. They are NOT the hardware PL-01 / PL-04 tests
(spec 11.5 marks those HW); those need a real 60 s run and real analyzer captures.
"""
import csv, hashlib, json, os, shutil
import pytest
import analyze as an
import logger
import make_figures
import synth
import recompute_independent as ri


@pytest.fixture
def ds(tmp_path):
    mp = synth.build_dataset(str(tmp_path), synth.standard_specs())
    return tmp_path, mp


def run_an(tmp_path, mp, out="processed", extra=()):
    o = tmp_path / out / "processed"
    assert an.main(["--manifest", mp, "--out", str(o), *extra]) == 0
    return o


def table(o, name):
    return list(csv.DictReader(open(o / name)))


# ------------------------------------------------------------------------------------------------------- PL-01 (host smoke)
def test_pl01_host_smoke_logger_manifest_analyze_table_and_figure(tmp_path):
    """Synthetic stand-in for PL-01: bytes -> logger.capture -> manifest row -> analyze -> table + figure, no manual edits."""
    class Stream:
        def __init__(self, lines): self.l, self.eof = list(lines), False
        def readline(self):
            if not self.l: self.eof = True; return b""
            return self.l.pop(0).encode()
    raw = tmp_path / "data" / "raw"; raw.mkdir(parents=True)
    rows = []
    for fault, trig in ((1, 20), (1, 30), (1, None)):
        ev = synth.events(profile="uno_uart", fault=fault, seed=500 + len(rows), trigger_at=trig)
        rd = logger.make_run_dir(str(raw), "U1", "F%d" % fault, "uno_uart", ev[0]["seed"])
        assert logger.capture(Stream(json.dumps(e) + "\n" for e in ev), rd, 5.0) == 0
        rows.append(synth.manifest_row(os.path.basename(rd), ev, str(raw)))
    mp = tmp_path / "data" / "MANIFEST.csv"
    with open(mp, "w", newline="") as f:
        w = csv.DictWriter(f, fieldnames=synth.MANIFEST_COLS, lineterminator="\n"); w.writeheader(); w.writerows(rows)
    o = run_an(tmp_path, str(mp), "p")
    assert (o / "confusion_U1_F1.csv").exists() and (o / "metrics.csv").exists()
    figs = tmp_path / "figs"
    assert make_figures.main(["--processed", str(o), "--out", str(figs)]) == 0
    assert (figs / "detection_sensitivity.png").stat().st_size > 1000


# ------------------------------------------------------------------------------------------------------------------- PL-02
def test_pl02_independent_recompute_equals_run_end_and_analyze(ds):
    tmp_path, mp = ds
    raw = tmp_path / "data" / "raw"
    runs, inv, started = an.load_manifest_runs(mp)
    assert not inv and len(runs) == 9
    for r in runs:
        rec = ri.recompute(str(raw / r["run_id"] / "run.jsonl"))
        end = [e for e in an.read_events(str(raw / r["run_id"] / "run.jsonl")) if e["ev"] == "run_end"][0]
        assert rec["outcomes"] == end["counts"] == r["all_counts"]          # controller run_end == independent == analyze
        assert rec["packets"] == end["packets"] == r["packets"]
        assert rec["per_class_tx"] == {"VALID": r["packets"]}
        evs = an.read_events(str(raw / r["run_id"] / "run.jsonl"))
        assert rec["events"]["tx"] == sum(1 for e in evs if e["ev"] == "tx") == r["packets"] and sum(rec["events"].values()) == len(evs)
        assert r["run_end_consistent"] is True
        s = an.summarise_run(an.read_events(str(raw / r["run_id"] / "run.jsonl")), warmup=0)
        assert s["outcomes"] == {k: v for k, v in rec["outcomes"].items() if k not in an.FRAME_LEVEL_EXCLUDED}


# ------------------------------------------------------------------------------------------------------------------- PL-03
def test_pl03_analysis_is_hash_identical_on_rerun(ds):
    tmp_path, mp = ds
    a, b = run_an(tmp_path, mp, "a"), run_an(tmp_path, mp, "b")
    na, nb = sorted(os.listdir(a)), sorted(os.listdir(b))
    assert na == nb and len(na) > 15
    for n in na:
        assert hashlib.sha256((a / n).read_bytes()).hexdigest() == hashlib.sha256((b / n).read_bytes()).hexdigest(), n
    listed = [l.split("  ")[1].strip() for l in open(a / "output_sha256.txt")]
    assert "metrics.csv" in listed and "provenance.json" in listed


# ------------------------------------------------------------------------------------------------------------------- PL-05
def test_pl05_manifest_integrity_detects_tamper_missing_and_hash_mismatch(ds):
    tmp_path, mp = ds
    raw = tmp_path / "data" / "raw"
    assert all(r["ok"] == "yes" for r in an.verify_manifest(mp))
    victim = sorted(os.listdir(raw))[0]
    (raw / victim / "run.jsonl").write_text((raw / victim / "run.jsonl").read_text() + " ")          # altered file
    victim2 = sorted(os.listdir(raw))[1]
    os.remove(raw / victim2 / "console.txt") if (raw / victim2 / "console.txt").exists() else os.remove(raw / victim2 / "notes.md")  # missing file
    shutil.rmtree(raw / sorted(os.listdir(raw))[2])                                                    # missing folder
    bad = {r["run_id"]: r["problems"] for r in an.verify_manifest(mp) if r["ok"] != "yes"}
    assert "HASH_MISMATCH(run.jsonl)" in bad[victim] and "MANIFEST_HASH_MISMATCH" in bad[victim]
    assert "MISSING_FILE" in bad[victim2]
    assert any(v == "MISSING_RUN_FOLDER" for v in bad.values())
    out = tmp_path / "x" / "processed"
    assert an.main(["--manifest", mp, "--out", str(out), "--verify-only"]) == 1
    assert len(table(out, "manifest_integrity.csv")) == 9


# --------------------------------------------------------------------------------------------- analyze.py: validity filter
def test_invalid_runs_are_refused_with_reasons_and_counted_in_invalid_rate(tmp_path):
    specs = [("r_ok", dict(seed=1, fault=0), {}),
             ("r_flags", dict(seed=2, fault=0, flags="TEST"), {}),
             ("r_gap", dict(seed=3, fault=0, bad_n=20), {}),
             ("r_hb", dict(seed=4, fault=0, hb_overflow=2), {}),
             ("r_man", dict(seed=5, fault=0), {"validity": "invalid", "validity_reason": "WIRING_CHECK failed"}),
             ("r_fault", dict(seed=6, fault=0), {"fault_build": "F3"})]
    mp = synth.build_dataset(str(tmp_path), specs)
    runs, inv, started = an.load_manifest_runs(mp)
    why = {i["run_id"]: i["reasons"] for i in inv}
    assert [r["run_id"] for r in runs] == ["r_ok"] and started == 6
    assert "FLAGS_NOT_MEASUREMENT(TEST)" in why["r_flags"] and "LOG_GAP_OR_NON_MONOTONIC" in why["r_gap"]
    assert "HEARTBEAT_ISR_OVERFLOW(2)" in why["r_hb"] and why["r_man"] == "WIRING_CHECK failed" and "FAULT_BUILD_MISMATCH" in why["r_fault"]
    o = run_an(tmp_path, mp)
    m = {(r["scope"], r["metric"]): r for r in table(o, "metrics.csv")}[("all", "invalid_run_rate")]
    assert (m["numerator"], m["denominator"]) == ("5", "6") and m["run_ids"].count(";") == 4
    assert "r_flags" in open(o / "excluded_runs.txt").read()


def test_invalid_marker_and_capture_status_invalidate_run(tmp_path):
    mp = synth.build_dataset(str(tmp_path), [("r1", dict(seed=1), {}), ("r2", dict(seed=2), {})])
    raw = tmp_path / "data" / "raw"
    (raw / "r1" / "INVALID").write_text("exit_code=3\nreason=serial disconnect\n")
    st = json.load(open(raw / "r2" / "capture_status.json")); st["valid"] = False
    json.dump(st, open(raw / "r2" / "capture_status.json", "w"))
    runs, inv, _ = an.load_manifest_runs(mp)
    assert not runs and "INVALID_MARKER" in inv[0]["reasons"] and "CAPTURE_STATUS_INVALID" in inv[1]["reasons"]


def test_never_reads_or_writes_simulation_or_outside_processed(tmp_path):
    mp = synth.build_dataset(str(tmp_path), [("r1", dict(seed=1), {})])
    with pytest.raises(SystemExit):
        an.main(["--manifest", mp, "--out", str(tmp_path / "elsewhere")])
    sim = tmp_path / "results" / "simulation" / "x"; sim.mkdir(parents=True)
    shutil.copy(mp, sim / "MANIFEST.csv")
    with pytest.raises(SystemExit) as e:
        an.main(["--manifest", str(sim / "MANIFEST.csv"), "--out", str(tmp_path / "p" / "processed")])
    assert "simulation" in str(e.value)
    with pytest.raises(SystemExit):
        an.load_manifest_runs(mp, raw_dir=str(sim))


def test_prints_commit(ds, capsys):
    tmp_path, mp = ds
    run_an(tmp_path, mp)
    assert "analyze.py commit:" in capsys.readouterr().out


# ------------------------------------------------------------------------------------------ analyze.py: metrics on known inputs
def test_confusion_table_trigger_miss_untriggered_unknown(ds):
    tmp_path, mp = ds
    o = run_an(tmp_path, mp)
    c = {(r["cell"], r["fault"]): r for r in table(o, "confusion_summary.csv")}[("U1", "F1")]
    assert (c["trigger_yes_event_yes"], c["trigger_yes_event_no_MISS"], c["trigger_no_event_yes"], c["trigger_no_event_no"], c["trigger_unknown"]) == ("1", "1", "0", "1", "1")
    m = table(o, "misses.csv")
    assert len(m) == 1 and m[0]["seed"] == "201" and m[0]["root_cause"] == "UNTRIAGED"       # never guessed
    met = {(r["scope"], r["metric"]): r for r in table(o, "metrics.csv")}
    tr = met[("cell=U1,fault=F1", "trigger_rate")]
    assert (tr["numerator"], tr["denominator"], tr["ci_method"]) == ("2", "3", "clopper_pearson95") and "UNKNOWN" in tr["exclusions"]
    de = met[("cell=U1,fault=F1", "detection_sensitivity")]
    assert (de["numerator"], de["denominator"]) == ("1", "2") and "untriggered" in de["exclusions"]
    lat = met[("cell=U1,fault=F1", "detection_latency_ms_median(t_us same clock; resolution = tx event time)")]
    assert float(lat["value"]) == 400.0 and lat["n"] == "1"
    assert (o / "confusion_U1_F1.csv").exists() and (o / "confusion_S1b_F1.csv").exists()


def test_root_cause_file_is_used_not_guessed(ds):
    tmp_path, mp = ds
    rc = tmp_path / "rc.csv"; rc.write_text("run_id,root_cause\n20260101-000011_U1_F1_uno_uart_201,HEARTBEAT_ONLY_BLIND_SPOT\n")
    o = run_an(tmp_path, mp, extra=("--root-causes", str(rc)))
    assert table(o, "misses.csv")[0]["root_cause"] == "HEARTBEAT_ONLY_BLIND_SPOT"


def test_na_for_undefined_denominators(tmp_path):
    mp = synth.build_dataset(str(tmp_path), [("r1", dict(seed=1, fault=1, with_diag=False), {})])
    o = run_an(tmp_path, mp)
    met = {(r["scope"], r["metric"]): r for r in table(o, "metrics.csv")}
    r = met[("cell=U1,fault=F1", "trigger_rate")]
    assert r["denominator"] == "0" and r["value"] == "NA" and r["ci_lo"] == "NA"
    assert met[("cell=U1,fault=F1", "detection_sensitivity")]["value"] == "NA"
    assert table(o, "confusion_summary.csv")[0]["precision"] == "NA"


def test_warmup_excludes_first_three_valid_frames(tmp_path):
    ev = synth.events(seed=9, frames=10)
    p = an.parse_run(ev)
    assert p["n_warm"] == 3 and len(p["frame_out"]) == 7
    assert an.parse_run(ev, warmup=0)["n_warm"] == 0


def test_ambiguous_is_reported_separately_and_not_a_dut_event_or_conformance(tmp_path):
    mp = synth.build_dataset(str(tmp_path), [("r1", dict(seed=1, fault=0, frames=40, ambiguous_at=(10, 11, 12)), {})])
    o = run_an(tmp_path, mp)
    a = table(o, "ambiguous.csv")
    assert len(a) == 1 and a[0]["reason"] == "SEQ_CONTAINS_SYNC" and a[0]["count"] == "3"
    rs = table(o, "run_summary.csv")[0]
    assert rs["ambiguous"] == "3" and rs["oracle_events"] == "0"                 # not a DUT event
    assert (rs["numerator"], rs["denominator"]) == ("34", "34")                  # 40 frames - 3 warm-up - 3 ambiguous
    assert table(o, "false_events.csv") == []
    cls = {r["cls"]: r for r in table(o, "conformance_by_class.csv")}
    assert cls["BAD_HEADER"]["ambiguous"] == "3" and cls["BAD_HEADER"]["required"] == "0" and cls["BAD_HEADER"]["conformance"] == "NA"


def test_false_event_baseline_from_f0(tmp_path):
    specs = [("a%d" % i, dict(seed=10 + i, fault=0, frames=100), {}) for i in range(4)]
    # one F0 run with a spurious SILENT_GAP (a false event)
    ev = synth.events(seed=99, fault=0, frames=100)
    for e in ev:
        if e["ev"] == "outcome" and e["seq"] == 50:
            e["outcome"] = "SILENT_GAP"
    ev[-1]["counts"] = {"CONFORMS": 99, "SILENT_GAP": 1}
    raw = tmp_path / "data" / "raw"
    mp = synth.build_dataset(str(tmp_path), specs)
    synth.write_run(str(raw), "bad", ev)
    with open(mp, "a", newline="") as f:
        csv.DictWriter(f, fieldnames=synth.MANIFEST_COLS, lineterminator="\n").writerow(synth.manifest_row("bad", ev, str(raw)))
    o = run_an(tmp_path, mp)
    met = {(r["scope"], r["metric"]): r for r in table(o, "metrics.csv")}
    r = met[("cell=U1,fault=F0", "false_events_per_1000_frames")]
    assert (r["numerator"], r["denominator"]) == ("1", str(5 * 97)) and r["ci_method"].startswith("exact_poisson95")
    assert abs(float(r["value"]) - 1000 / 485) < 1e-6
    fe = table(o, "false_events.csv")
    assert len(fe) == 1 and fe[0]["root_cause"] == "UNTRIAGED" and fe[0]["outcome"] == "SILENT_GAP"
    assert met[("cell=U1,fault=F0", "false_event_run_rate(runs with >=1 false event / F0 runs)")]["numerator"] == "1"


def test_determinism_table_identical_streams_and_different_seed(tmp_path):
    specs = [("rep%d" % i, dict(seed=1234, fault=0, frames=20), {}) for i in range(4)] + [("other", dict(seed=1235, fault=0, frames=20), {})]
    mp = synth.build_dataset(str(tmp_path), specs)
    o = run_an(tmp_path, mp)
    d = {r["seed"]: r for r in table(o, "determinism.csv")}
    assert d["1234"]["runs"] == "4" and d["1234"]["identical"] == "yes" and d["1235"]["identical"] == "yes"
    assert d["1234"]["tx_sha256"] != d["1235"]["tx_sha256"] and d["1234"]["seed_collision"] == "no"
    # a run with a different stream under the same seed is flagged
    ev = synth.events(seed=1234, fault=0, frames=20, tx_bytes_fn=lambda i: "A50104%02X00DEADBEEF" % i)
    raw = tmp_path / "data" / "raw"; synth.write_run(str(raw), "diff", ev)
    with open(mp, "a", newline="") as f:
        csv.DictWriter(f, fieldnames=synth.MANIFEST_COLS, lineterminator="\n").writerow(synth.manifest_row("diff", ev, str(raw)))
    o2 = run_an(tmp_path, mp, "again")
    assert {r["seed"]: r for r in table(o2, "determinism.csv")}["1234"]["identical"] == "NO"


def test_ev06_paired_mcnemar_by_seed(tmp_path):
    specs = []
    for k in range(6):                # U1 triggers on all 6; S1b triggers on 3 of them -> b=3 (only U1), c=0
        specs.append(("u%d" % k, dict(profile="uno_uart", fault=1, seed=700 + k, trigger_at=20), {}))
        specs.append(("s%d" % k, dict(profile="nucleo_uart_9600", fault=1, seed=700 + k, trigger_at=20 if k < 3 else None), {}))
    mp = synth.build_dataset(str(tmp_path), specs)
    o = run_an(tmp_path, mp)
    r = [x for x in table(o, "ev06_paired.csv") if x["metric"] == "trigger" and x["cell_a"] == "U1" and x["cell_b"] == "S1b"][0]
    assert (r["pairs"], r["only_a"], r["only_b"]) == ("6", "3", "0") and abs(float(r["mcnemar_exact_p"]) - 0.25) < 1e-12
    assert float(r["holm_adjusted_p"]) >= float(r["mcnemar_exact_p"]) and abs(float(r["diff_a_minus_b"]) - 0.5) < 1e-12


def test_throughput_vs_derived_ceiling(ds):
    tmp_path, mp = ds
    o = run_an(tmp_path, mp)
    t = table(o, "throughput.csv")[0]
    assert float(t["ceiling_fps_interval"]) == 10.0 and t["exceeds_ceiling"] == "no" and t["paused_s"] == "NA"
    assert 0 < float(t["attained"]) <= 1.0


def test_km_curve_output_and_untriggered_censored(ds):
    tmp_path, mp = ds
    o = run_an(tmp_path, mp)
    rows_ = [r for r in table(o, "km_curves.csv") if r["group"] == "cell=U1,fault=F1"]
    assert rows_ and any(r["censored"] != "0" for r in rows_) and any(r["events"] != "0" for r in rows_)
    km = {(r["scope"], r["metric"]): r for r in table(o, "metrics.csv")}[("cell=U1,fault=F1", "time_to_first_trigger_s_KM_median")]
    assert km["n"] == "3"          # 2 triggered + 1 untriggered censored; the UNKNOWN run excluded


def test_replay_minimise_recovery_reported(tmp_path):
    ev = synth.events(seed=5, fault=1, trigger_at=20)
    end = ev.pop()
    n = ev[-1]["n"]
    extra = [{"ev": "recovery", "ms": 900, "boot": 2}, {"ev": "replay", "mode": "cold", "R": 5, "k": 5, "class": "DETERMINISTIC", "rec": 1},
             {"ev": "replay", "mode": "warm", "R": 5, "k": 2, "class": "INTERMITTENT", "rec": 1},
             {"ev": "minimise", "rec": 1, "orig": 40, "min": 8, "probes": 20, "bytes": "A5"}]
    for i, e in enumerate(extra):
        ev.append(dict(e, n=n + 1 + i))
    end["n"] = n + 1 + len(extra); ev.append(end)
    raw = tmp_path / "data" / "raw"; raw.mkdir(parents=True); synth.write_run(str(raw), "r1", ev)
    mp = tmp_path / "data" / "MANIFEST.csv"
    with open(mp, "w", newline="") as f:
        w = csv.DictWriter(f, fieldnames=synth.MANIFEST_COLS, lineterminator="\n"); w.writeheader(); w.writerow(synth.manifest_row("r1", ev, str(raw)))
    o = run_an(tmp_path, str(mp))
    met = {(r["scope"], r["metric"]): r for r in table(o, "metrics.csv")}
    c = met[("cell=U1,mode=cold", "replay_reproducibility(reproductions/attempts)")]
    w_ = met[("cell=U1,mode=warm", "replay_reproducibility(reproductions/attempts)")]
    assert (c["numerator"], c["denominator"]) == ("5", "5") and (w_["numerator"], w_["denominator"]) == ("2", "5")
    assert float(met[("cell=U1", "minimisation_ratio_median(min_bytes/orig_bytes)")]["value"]) == 0.2
    assert float(met[("cell=U1", "recovery_time_ms_median(recovered only)")]["value"]) == 900


def test_oracle_quality_matrix_and_diagpoll_from_experiment_id(tmp_path):
    specs = [("a", dict(seed=1, fault=5, trigger_at=20), {"experiment_id": "EV-05c_DP1"}),
             ("b", dict(seed=2, fault=5, trigger_at=20, detect=False), {"experiment_id": "EV-05c_DP0"})]
    mp = synth.build_dataset(str(tmp_path), specs)
    o = run_an(tmp_path, mp)
    q = {r["diagpoll"]: r for r in table(o, "oracle_quality.csv")}
    assert q["1"]["detected_any"] == "1" and q["1"]["first_detector=liveness_loss"] == "1" and q["0"]["not_detected(MISS)"] == "1"
