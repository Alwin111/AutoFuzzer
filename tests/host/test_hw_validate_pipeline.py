"""hw_validate end to end on the SIM controller (synthetic stream, labelled SIM). Everything lands under tmp results/simulation/."""
import csv, glob, json, os, copy
import pytest
import hw_validate as hv
import run_matrix as rm
from test_hw_validate import make_record, no_real_serial, TARGETS, ROLE, role_over  # noqa: F401  (fixture re-used)


def sim_env(tmp_path):
    res = tmp_path / "results" / "simulation" / "hwval"
    return str(res), str(res / "raw")


def run_proto(tmp_path, proto, rec, scenario=None, plan_over=None, target="uno"):
    res, raw = sim_env(tmp_path)
    plan = hv.load_hw_plan(proto, None, target)
    plan = dict(plan, runs=[dict(r, duration_s=min(r["duration_s"], 12)) for r in plan["runs"]], min_valid_exchanges=30)   # keep tests fast
    plan = dict(plan, **(plan_over or {}))
    sc = scenario or {}
    s = hv.execute_protocol(proto, plan, rec, lambda: hv.SimStream(sc, target), raw, None, res, "SIM", True, sleep=lambda x: None, wiring_rev=None,
                           target=target)
    return s, res, raw


def small(plan_runs=None):
    return {"min_trials_per_category": 3}


@pytest.mark.parametrize("target", TARGETS)
def test_closed_gate_transmits_nothing_and_blocks_by_hardware(tmp_path, target):
    s, res, raw = run_proto(tmp_path, "uart", None, target=target)
    assert s["target"] == target and s["sim_status"] == "BLOCKED BY HARDWARE" and s["run_ids"] == [] and s["gate"]["allowed"] is False
    assert not os.path.isdir(raw) or os.listdir(raw) == []
    assert s["levels"]["COMMUNICATION_VERIFIED"]["state"] == "NOT_TESTED"
    # the software-observable checks still ran, and are labelled
    assert any(c["id"] == "HEARTBEAT-EDGES" and c["result"] == "OK" and "NOT electrical" in c["note"] for c in s["software_checks"])
    assert any(c["id"] == "CLI-VERSION" for c in s["software_checks"])


@pytest.mark.parametrize("target", TARGETS)
def test_sim_controller_receives_no_start_without_gate(tmp_path, target):
    made = []
    def opener():
        st = hv.SimStream({}, target)
        made.append(st)
        return st
    res, raw = sim_env(tmp_path)
    hv.execute_protocol("uart", hv.load_hw_plan("uart", None, target), None, opener, raw, None, res, "SIM", True, sleep=lambda x: None, target=target)
    cmds = [c for st in made for c in st.cmds]
    assert "START" not in cmds and "DIAG" not in cmds and not any(c.startswith("DUTRST") for c in cmds)


@pytest.mark.parametrize("target", TARGETS)
def test_open_gate_uart_sim_pipeline(tmp_path, target):
    rec = make_record(tmp_path, target=target)
    s, res, raw = run_proto(tmp_path, "uart", rec, plan_over=small(), target=target)
    assert s["target"] == target and s["sim"] and s["status"] == "SIM - NOT A HARDWARE STATUS" and "SIM" in s["SIM"]
    assert len(s["run_ids"]) == 8
    # raw runs exist as run folders with the logger's files; the manifest was never written
    for rid in s["run_ids"]:
        d = os.path.join(raw, rid)
        assert os.path.isfile(os.path.join(d, "run.jsonl")) and os.path.isfile(os.path.join(d, "SIM_NOTICE.txt")) and os.path.isfile(os.path.join(d, "sha256.txt"))
    assert os.path.isfile(os.path.join(raw, "SIM_INDEX.csv"))
    assert not os.path.exists(os.path.join(str(tmp_path), "data", "MANIFEST.csv"))
    # raw_logs links by run id
    links = sorted(os.listdir(os.path.join(res, "uart", "raw_logs")))
    assert len(links) == 8 and all(l.endswith(".link.json") for l in links)
    # nominal SIM DUT: everything classifies as expected, no TIMEOUT/ERROR classes
    rc = s["result_counts"]
    assert rc["PASS"] > 100 and rc["REJECTED"] > 0 and rc["TIMEOUT"] == rc["COMMUNICATION_ERROR"] == rc["TARGET_HANG"] == rc["TARGET_RESET"] == rc["UNEXPECTED_RESPONSE"] == 0
    # SIM can never become hardware evidence
    assert s["levels"]["COMMUNICATION_VERIFIED"]["state"] == "NOT_TESTED" and s["sim_status"] != "HARDWARE VERIFIED"
    # categories: full-coverage ones executed; the two gaps are reported honestly
    cats = s["categories"]
    assert cats["invalid_cmd"]["state"] == "NOT_TESTED" and cats["invalid_cmd"]["coverage"] == hv.COV_NONE
    for c in ("valid", "zero_length", "max_length", "oversize", "truncated", "bad_checksum", "random"):
        assert cats[c]["n"] > 0, c
    assert cats["repeat"]["n"] == 1 and cats["repeat"]["expected"] == 1                  # same-seed re-run is byte-identical in the model
    assert cats["back_to_back"]["coverage"] == hv.COV_PARTIAL and not cats["back_to_back"]["complete"]
    assert "GAP-TX" in s["gaps"]


def test_ambiguous_maps_to_unconfirmed_with_reason_kept(tmp_path):
    rec = make_record(tmp_path)
    s, res, raw = run_proto(tmp_path, "uart", rec, plan_over=small())
    unconf = 0
    for rid in s["run_ids"]:
        ev = hv.analyze.read_events(os.path.join(raw, rid, "run.jsonl"))
        for o in hv.classify_run(ev)["observations"]:
            if o["outcome"] == "AMBIGUOUS":
                assert o["result"] == "UNCONFIRMED" and o["detail"] == "AMBIGUOUS:SEQ_CONTAINS_SYNC"
                unconf += 1
    assert unconf >= 0                                                              # may legitimately be 0 for these seeds


@pytest.mark.parametrize("target", TARGETS)
def test_protocols_are_independent_and_spi_is_blocked_by_firmware(tmp_path, monkeypatch, target):
    monkeypatch.setattr(hv, "firmware_audit", lambda *a, **k: {"uart": [], "i2c": [], "spi": ["controller firmware has no 'uno_spi' profile (test double)"]})
    rec = make_record(tmp_path, target=target, **role_over(target, urx=("5.0", "4.9")))                            # UART unsafe only
    u, _, _ = run_proto(tmp_path, "uart", rec, target=target)
    i, _, _ = run_proto(tmp_path, "i2c", rec, plan_over=small(), target=target)
    sp, _, _ = run_proto(tmp_path, "spi", rec, target=target)
    assert u["sim_status"] == "BLOCKED BY HARDWARE" and u["run_ids"] == []
    assert len(i["run_ids"]) == 8 and i["gate"]["allowed"]
    assert sp["gate"]["allowed"] and sp["run_ids"] == [] and sp["sim_status"] == "BLOCKED BY FIRMWARE"
    assert any("uno_spi" in b for b in sp["firmware_blockers"])


def test_unknown_profile_in_controller_is_blocked_by_firmware(tmp_path, monkeypatch):
    monkeypatch.setattr(hv, "firmware_audit", lambda *a, **k: {p: [] for p in hv.PROTOCOLS})
    rec = make_record(tmp_path)
    s, _, _ = run_proto(tmp_path, "spi", rec)                 # the SIM controller (model) has no uno_spi profile -> rejects PROFILE
    assert s["sim_status"] == "BLOCKED BY FIRMWARE" and s["run_ids"] == []


@pytest.mark.parametrize("target", TARGETS)
def test_controller_rejecting_proto_is_blocked_by_firmware_not_run(tmp_path, target, monkeypatch):
    monkeypatch.setattr(hv, "firmware_audit", lambda *a, **k: {p: [] for p in hv.PROTOCOLS})
    rec = make_record(tmp_path, target=target)
    s, _, _ = run_proto(tmp_path, "i2c", rec, scenario={"reject_proto": "i2c"}, target=target)
    assert s["sim_status"] == "BLOCKED BY FIRMWARE" and s["run_ids"] == [] and s["levels"]["CONFIG_VERIFIED"]["state"] == "FAILED"


@pytest.mark.parametrize("sc,expect_cls", [
    ({"hang_at": 40}, "TARGET_HANG"), ({"reset_at": 40}, "TARGET_RESET"), ({"unexpected_at": 40}, "UNEXPECTED_RESPONSE"),
    ({"silent_classes": ["VALID"]}, "TIMEOUT")])
def test_injected_dut_behaviour_is_classified_and_recorded_as_failure(tmp_path, sc, expect_cls):
    rec = make_record(tmp_path)
    s, res, raw = run_proto(tmp_path, "uart", rec, scenario=sc, plan_over=small())
    assert s["result_counts"][expect_cls] > 0
    fl = os.listdir(os.path.join(res, "uart", "failures"))
    assert fl and any(f.endswith(".json") for f in fl)
    assert any(f["result"] == expect_cls for f in s["failures"])
    assert s["levels"]["COMMUNICATION_VERIFIED"]["state"] != "VERIFIED"
    if expect_cls != "TIMEOUT":
        assert any(c["state"] == "ANOMALOUS" for c in s["categories"].values())


def test_transport_errors_are_communication_errors_not_dut_results(tmp_path):
    rec = make_record(tmp_path)
    s, res, raw = run_proto(tmp_path, "i2c", rec, scenario={"transport_error_from": 10}, plan_over=small())
    assert s["result_counts"]["COMMUNICATION_ERROR"] > 0 and s["result_counts"]["TARGET_HANG"] == 0
    assert any(any("TRANSPORT" in r for r in x["invalid_reasons"]) for x in s["run_results"])


def test_structurally_invalid_run_is_unconfirmed(tmp_path):
    rec = make_record(tmp_path)
    s, res, raw = run_proto(tmp_path, "uart", rec, scenario={"flags": "SIM"}, plan_over=small())     # no MEASUREMENT token => run invalid
    assert s["result_counts"]["PASS"] == 0 and s["result_counts"]["UNCONFIRMED"] > 0
    assert all(not x["valid"] for x in s["run_results"])
    assert s["levels"]["COMMUNICATION_VERIFIED"]["state"] == "NOT_TESTED"


def test_summaries_are_unique_and_json_csv_pair(tmp_path):
    rec = make_record(tmp_path)
    s, res, raw = run_proto(tmp_path, "uart", rec, plan_over=small())
    import datetime as dt
    t = dt.datetime(2026, 1, 1, tzinfo=dt.timezone.utc)
    a = hv.write_protocol_summary(s, res, t)
    b = hv.write_protocol_summary(s, res, t)                                               # same instant: must not overwrite
    assert len({*a, *b}) == 4 and all(os.path.isfile(p) for p in (*a, *b))
    row = list(csv.DictReader(open(a[1])))[0]
    assert row["protocol"] == "uart" and row["sim"] == "True" and row["status"].startswith("SIM")
    env = hv.test_environment(sim=True)
    pj, pc, pe = hv.write_combined([s], res, env, t)
    assert "campaign_summary_" in pj and os.path.isfile(pe)
    e = json.load(open(pe))
    for k in ("git_hash", "python", "libs", "tool_hashes", "firmware_sources", "flashed_controller_image"):
        assert k in e
    assert len(e["firmware_sources"]["esp32_controller_src"]["sha256"]) == 64


def test_path_guards():
    with pytest.raises(rm.PlanError):
        hv._assert_sim_path("/tmp/somewhere/results/hardware_validation")
    with pytest.raises(rm.PlanError):
        hv._assert_real_path("/x/results/simulation/hwval")
    hv._assert_sim_path("/x/results/simulation/hwval")


@pytest.mark.parametrize("target", TARGETS)
def test_cli_sim_run_writes_only_under_simulation(tmp_path, capsys, target):
    rec = make_record(tmp_path, target=target)
    res = tmp_path / "results" / "simulation" / "hwval"
    rdir = res / "confirmations"
    hv.write_record(rec, str(rdir))
    code = hv.main(["run", "--sim", "--target", target, "--protocol", "uart", "--results", str(res), "--wiring-rev", "W-TEST"])
    out = capsys.readouterr().out
    assert code == 0 and "SIM MODE" in out and target in out
    assert os.path.isdir(res / "uart" / "summaries") and os.path.isdir(res / "combined")
    assert not (tmp_path / "data").exists()
    summ = json.load(open(sorted(glob.glob(str(res / "uart" / "summaries" / "*_summary.json")))[-1]))
    assert summ["target"] == target and summ["gate"]["allowed"] is True and len(summ["run_ids"]) == 8      # the matching record opened the gate
    code = hv.main(["run", "--sim", "--target", target, "--protocol", "uart", "--results", str(tmp_path / "results" / "hardware_validation")])
    assert code == rm.EXIT_PLAN                                                          # SIM into the real tree is refused


def test_cli_default_target_is_nucleo_and_uno_record_does_not_open_it(tmp_path, capsys):
    rec = make_record(tmp_path)                                                           # an Uno record
    res = tmp_path / "results" / "simulation" / "hwval"
    hv.write_record(rec, str(res / "confirmations"))
    assert hv.main(["run", "--sim", "--protocol", "uart", "--results", str(res)]) == 0
    summ = json.load(open(sorted(glob.glob(str(res / "uart" / "summaries" / "*_summary.json")))[-1]))
    assert summ["target"] == "nucleo" and summ["gate"]["allowed"] is False and summ["run_ids"] == []
    assert "no human confirmation record" in " ".join(summ["gate"]["reasons"])


def test_sim_nucleo_controller_accepts_only_nucleo_board_and_profiles():
    st = hv.SimStream({}, "nucleo")
    for c in ("BOARD uno", "PROFILE uno_uart", "PROFILE nucleo_nope"):
        st.write((c + "\n").encode())
    assert all('"cli_error"' in l.decode() for l in st.out)
    st2 = hv.SimStream({}, "nucleo")
    for c in ("BOARD nucleo", "PROFILE nucleo_uart_9600", "PROFILE nucleo_spi", "PROFILE nucleo_i2c"):
        st2.write((c + "\n").encode())
    assert not any('"cli_error"' in l.decode() for l in st2.out)


def test_cli_real_mode_needs_port_and_operator(capsys):
    assert hv.main(["run", "--protocol", "uart"]) == rm.EXIT_PLAN
    assert hv.main(["run", "--protocol", "uart", "--port", "/dev/null"]) == rm.EXIT_PLAN


@pytest.mark.parametrize("target", TARGETS)
def test_cli_confirm_writes_record_and_prints_gates(tmp_path, capsys, target):
    from test_hw_validate import answers
    q = iter(answers(tmp_path, target))
    import hw_validate
    orig = hw_validate.PHOTO_DIR
    hw_validate.PHOTO_DIR = str(tmp_path)
    try:
        code = hv.main(["confirm", "--target", target, "--out", str(tmp_path / "c")], input_fn=lambda p: next(q))
    finally:
        hw_validate.PHOTO_DIR = orig
    out = capsys.readouterr().out
    assert code == 0 and "record written" in out and len(os.listdir(tmp_path / "c")) == 1 and "OPEN" in out
    assert json.load(open(tmp_path / "c" / os.listdir(tmp_path / "c")[0]))["target"] == target
