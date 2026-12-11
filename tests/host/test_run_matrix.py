"""tools/run_matrix.py: plan expansion, prompts, resume, manifest rows, SIM mock mode. No hardware, no real serial port.
Fake controller below is a SYNTHETIC test double (flags MEASUREMENT only so the validity logic can be exercised)."""
import csv, json, os
import pytest
import run_matrix as rm
import synth


class FakeController:
    """Pretends to be the ESP32 CLI + event stream. Records commands. eof after the stream is drained."""
    instances = []

    def __init__(self, port=None, baud=None, flags="MEASUREMENT", fault_override=None):
        self.cfg, self.out, self.eof, self.cmds, self.flags, self.fault_override = {}, [], False, [], flags, fault_override
        FakeController.instances.append(self)

    def write(self, b):
        c = b.decode().strip()
        self.cmds.append(c)
        k, _, v = c.partition(" ")
        if c == "START":
            seed, fault = int(self.cfg["SEED"]), int(self.cfg.get("fault", 0))
            ev = synth.events(profile=self.cfg["PROFILE"], fault=self.fault_override if self.fault_override is not None else self.cfg.get("F", 0), seed=seed, frames=8,
                              flags=self.flags, mode=self.cfg["MODE"], adaptive=int(self.cfg["ADAPTIVE"]))
            self.out = [(json.dumps(e) + "\n").encode() for e in ev]
        else:
            self.cfg[k] = v
            self.out.append(b'{"ok":true,"cmd":"%s"}\n' % k.encode())

    def readline(self):
        if self.out:
            return self.out.pop(0)
        self.eof = True
        return b""

    def close(self):
        pass


class Scripted:
    def __init__(self, answers): self.a, self.shown = list(answers), []
    def __call__(self, prompt=""):
        if not self.a: raise EOFError
        return self.a.pop(0)


def small_plan(name="ev01"):
    return rm.load_plan(name)


# ------------------------------------------------------------------------------------------------------ plans
def test_all_required_plans_exist_and_load():
    assert {"ev00", "ev01", "ev02", "ev03", "ev04"} <= set(rm.list_plans())
    for n in rm.list_plans():
        assert rm.expand(rm.load_plan(n))


def test_seed_formula_and_default_seed_not_duplicated():
    assert rm.seed_value(0xC0DEC0DE, 977, 0) == 0xC0DEC0DE and rm.seed_value(0xC0DEC0DE, 977, 1) == 0xC0DEC0DE + 977
    assert rm.seed_value(0xFFFFFF00, 977, 1) == (0xFFFFFF00 + 977) & 0xFFFFFFFF
    sl = rm.seed_list({"count": 30, "include_default": True, "default_seed": 0xC0DEC0DE})
    assert len(sl) == 30 and len({s[3] for s in sl}) == 30                        # default == seed_0, so it is not run twice
    assert len(rm.seed_list({"count": 3, "include_default": True, "default_seed": 5})) == 4
    with pytest.raises(rm.PlanError):
        rm.seed_value(0, 0, 0)


def test_ev01_matrix_size_matches_spec_budget():
    runs = rm.expand(small_plan("ev01"))
    assert len(runs) == 5 * 5 * 30
    assert len(rm.expand(small_plan("ev01"), stage=1)) == 2 * 5 * 30 and len(rm.expand(small_plan("ev01"), stage=2)) == 3 * 5 * 30
    assert abs(rm.estimate_seconds(rm.expand(small_plan("ev01"), stage=1)) / 3600 - 2 * 5 * 30 * 72 / 3600) < 0.01   # spec: ~72 s/run, ~6 h
    cap = [r for r in runs if r["analyzer_capture"]]
    assert len(cap) == 5 * 5 and all(r["seed"] == 0xC0DEC0DE for r in cap)         # k=0 of every cell x fault


def test_ev02_baselines_and_stage2_override():
    p = rm.load_plan("ev02")
    s1 = rm.expand(p, stage=1)
    assert len(s1) == 1 * 2 * 4 * 30 and {r["baseline"] for r in s1} == {"B0", "B1", "B2", "B3"}
    assert {(r["baseline"], r["mode"], r["adaptive"]) for r in s1} == {("B0", "valid_only", 0), ("B1", "random_bytes", 0), ("B2", "fuzz", 0), ("B3", "fuzz", 1)}
    s2 = rm.expand(p, stage=2)
    assert {r["baseline"] for r in s2} == {"B0", "B2"} and {r["fault"] for r in s2} == {1, 4}


def test_ev03_ev04_ev00_shapes():
    e3 = rm.expand(rm.load_plan("ev03"), stage=1)
    assert len(e3) == 2 * (30 + 3) and sum(1 for r in e3 if r["duration_s"] == 300) == 6 and all(r["fault"] == 0 for r in e3)
    e4 = rm.expand(rm.load_plan("ev04"), stage=1)
    assert len(e4) == 11 and len({r["seed"] for r in e4}) == 2 and sum(1 for r in e4 if r["analyzer_capture"]) == 3 and all(r["duration_s"] == 30 for r in e4)
    assert len({r["experiment_id"] for r in e4}) == 11 or len({run for run in map(rm.run_key, e4)}) >= 2
    e0 = rm.expand(rm.load_plan("ev00"))
    assert len(e0) == 6 * 2 * 3 and all(r["fault"] == 0 for r in e0)


def test_run_keys_are_unique_within_each_plan():
    for n in rm.list_plans():
        keys = [rm.run_key(r) for r in rm.expand(rm.load_plan(n))]
        assert len(keys) == len(set(keys)), n


def test_order_is_randomised_but_reproducible_and_never_interleaves_cells():
    a, b = rm.expand(small_plan("ev01")), rm.expand(small_plan("ev01"))
    assert [rm.run_key(x) for x in a] == [rm.run_key(x) for x in b]
    ks = [x["seed"] for x in a[:30]]
    assert ks != sorted(ks)
    cells = [x["cell"] for x in a]
    changes = sum(1 for i in range(1, len(cells)) if cells[i] != cells[i - 1])
    assert changes == 4                                                     # one block per cell: wiring changes only at cell boundaries


def test_plan_errors():
    with pytest.raises(rm.PlanError):
        rm.load_plan("does_not_exist")
    assert rm.main(["nope", "--dry-run"]) == 2
    assert rm.main(["ev01", "--dry-run", "--cells", "ZZ"]) == 2


# --------------------------------------------------------------------------------------------------------- dry run
def test_dry_run_prints_prompts_and_touches_nothing(tmp_path, capsys, monkeypatch):
    monkeypatch.chdir(tmp_path)
    assert rm.main(["ev01", "--dry-run", "--stage", "1"]) == 0
    out = capsys.readouterr().out
    assert "DRY RUN" in out and "PROMPT (HI-4)" in out and "CONFIRM U1" in out and "CONFIRM U2" in out and "300 runs" in out.replace("runs: 300", "300 runs")
    assert os.listdir(tmp_path) == []


# ------------------------------------------------------------------------------------------------------------ prompts
def test_cell_change_prompt_is_clear_and_waits_for_exact_token():
    p = rm.load_plan("ev01")
    runs = rm.expand(p, stage=1, faults=[1])[:1] + [r for r in rm.expand(p, stage=1, faults=[1]) if r["cell"] == "U2"][:1]
    outs, inp = [], Scripted(["yes", "confirm U1", "CONFIRM U1", "CONFIRM U2"])
    pr = rm.Prompter(input_fn=inp, out=outs.append)
    pr.cell_change(None, "U1", p["_cells"]["U1"], 5)
    text = "\n".join(outs)
    assert "HUMAN ACTION REQUIRED (HI-4)" in text and "CELL CHANGE" in text and "Power off the DUT" in text and "CONFIRM U1" in text and "resumable" in text
    assert "not understood" in text and inp.a == ["CONFIRM U2"]                 # 'yes' and wrong-case token rejected
    with pytest.raises(rm.OperatorAbort):
        rm.Prompter(input_fn=Scripted(["ABORT"]), out=lambda *_: None).cell_change("U1", "U2", p["_cells"]["U2"], 1)
    with pytest.raises(rm.OperatorAbort):
        rm.Prompter(input_fn=Scripted([]), out=lambda *_: None).cell_change("U1", "U2", p["_cells"]["U2"], 1)    # EOF is an abort, never a confirm


def test_auto_confirm_refused_without_mock(tmp_path, capsys):
    assert rm.main(["ev00", "--auto-confirm", "--port", "x", "--operator", "o"]) == 2
    assert "only allowed with --mock-serial" in capsys.readouterr().err
    assert rm.main(["ev00"]) == 2                                              # real run without port/operator


# --------------------------------------------------------------------------------- real path with a fake controller
def one_cell_plan():
    p = rm.load_plan("ev01")
    return p


def run_real(tmp_path, runs, answers, **kw):
    FakeController.instances = []
    raw, man = str(tmp_path / "data" / "raw"), str(tmp_path / "data" / "MANIFEST.csv")
    outs = []
    pr = rm.Prompter(input_fn=Scripted(answers), out=outs.append)
    p = rm.load_plan("ev01")
    code, summ = rm.execute(p, runs, raw, man, "tester", "FAKE", 115200, False, pr, opener=lambda port, baud: FakeController(), flash=False,
                            sleep=lambda s: None, log=lambda *_: None, analyzer_prompts=kw.pop("analyzer_prompts", False), **kw)
    return code, summ, outs, man, raw


def test_real_path_builds_manifest_rows_prompts_per_cell_and_resumes(tmp_path):
    p = rm.load_plan("ev01")
    # fake sets fault_build from cfg -> patch: events() default fault 0, so use plan fault 0 runs via a custom run list
    runs = [dict(r, fault=0) for r in rm.expand(p, cells=["U1", "U2"], faults=[1]) if r["seed"] in (0xC0DEC0DE, 0xC0DEC0DE + 977)]
    assert len(runs) == 4
    code, summ, outs, man, raw = run_real(tmp_path, runs, ["CONFIRM U1", "CONFIRM U2"])
    assert code == 0 and summ["ran"] == 4 and summ["valid"] == 4
    rows = list(csv.DictReader(open(man)))
    assert list(rows[0].keys()) == rm.MANIFEST_COLS == synth.MANIFEST_COLS and len(rows) == 4
    r = rows[0]
    assert r["validity"] == "valid" and r["operator"] == "tester" and r["flags"] == "MEASUREMENT" and r["experiment_id"] == "EV-01" and len(r["hash_run_jsonl"]) == 64
    assert os.path.isdir(os.path.join(raw, r["run_id"])) and os.path.isfile(os.path.join(raw, r["run_id"], "sha256.txt"))
    assert sum("HI-4" in o for o in outs) == 2 and "CELL CHANGE  (start) -> U1" in "\n".join(outs).replace("  ", "  ")
    cmds = FakeController.instances[0].cmds
    assert cmds[0] == "DUTRST" and any(c.startswith("MODE wiring") for c in cmds) and cmds[-1] == "START"          # DUT reset + wiring check before the run
    assert [c for c in cmds if c.startswith("SEED")] and "PROFILE uno_uart" in cmds and "DIAGPOLL 1" in cmds
    # resume: nothing left to do, no prompt needed
    code, summ, outs, man, raw = (lambda: (rm.execute(p, runs, raw, man, "tester", "FAKE", 1, False, rm.Prompter(input_fn=Scripted([]), out=lambda *_: None),
                                                      opener=lambda *a: FakeController(), flash=False, sleep=lambda s: None, log=lambda *_: None)[0:2] + (None, man, raw)))()
    assert code == 0 and summ["ran"] == 0 and summ["skipped"] == 4 and len(list(csv.DictReader(open(man)))) == 4


def test_invalid_run_is_recorded_flagged_and_rerun_on_resume(tmp_path):
    p = rm.load_plan("ev01")
    runs = [dict(r, fault=0) for r in rm.expand(p, cells=["U1"], faults=[1])[:2]]
    FakeController.instances = []
    raw, man = str(tmp_path / "raw"), str(tmp_path / "MANIFEST.csv")
    kw = dict(sleep=lambda s: None, log=lambda *_: None, flash=False, analyzer_prompts=False)
    code, summ = rm.execute(p, runs, raw, man, "t", "F", 1, False, rm.Prompter(input_fn=Scripted(["CONFIRM U1"]), out=lambda *_: None),
                            opener=lambda *a: FakeController(flags="TEST"), **kw)
    rows = list(csv.DictReader(open(man)))
    assert code == 0 and summ["invalid"] == 2 and all(r["validity"] == "invalid" and "FLAGS_NOT_MEASUREMENT(TEST)" in r["validity_reason"] for r in rows)
    assert len(os.listdir(raw)) >= 2                                            # kept, never deleted
    code, summ = rm.execute(p, runs, raw, man, "t", "F", 1, False, rm.Prompter(input_fn=Scripted(["CONFIRM U1"]), out=lambda *_: None),
                            opener=lambda *a: FakeController(), **kw)
    assert summ["ran"] == 2 and summ["valid"] == 2 and summ["skipped"] == 0       # invalid runs are re-run


def test_fault_build_mismatch_marks_run_invalid(tmp_path):
    p = rm.load_plan("ev01")
    runs = [dict(r, fault=3) for r in rm.expand(p, cells=["U1"], faults=[3])[:1]]
    raw, man = str(tmp_path / "raw"), str(tmp_path / "MANIFEST.csv")
    rm.execute(p, runs, raw, man, "t", "F", 1, False, rm.Prompter(input_fn=Scripted(["CONFIRM U1"]), out=lambda *_: None),
               opener=lambda *a: FakeController(fault_override=1), sleep=lambda s: None, log=lambda *_: None, flash=False, analyzer_prompts=False)
    r = list(csv.DictReader(open(man)))[0]
    assert r["validity"] == "invalid" and "FAULT_BUILD_MISMATCH(plan=F3,run=F1)" in r["validity_reason"]


def test_operator_abort_stops_cleanly_and_is_resumable(tmp_path):
    p = rm.load_plan("ev01")
    runs = rm.expand(p, cells=["U1"], faults=[1])[:2]
    code, summ = rm.execute(p, runs, str(tmp_path / "raw"), str(tmp_path / "M.csv"), "t", "F", 1, False,
                            rm.Prompter(input_fn=Scripted(["ABORT"]), out=lambda *_: None), opener=lambda *a: FakeController(), flash=False, log=lambda *_: None)
    assert code == rm.EXIT_ABORT and summ["ran"] == 0 and not os.path.exists(tmp_path / "M.csv")


def test_flash_failure_stops_with_hw_exit_code(tmp_path):
    p = rm.load_plan("ev01")
    runs = rm.expand(p, cells=["U1"], faults=[1])[:1]
    class R: returncode = 3
    code, _ = rm.execute(p, runs, str(tmp_path / "raw"), str(tmp_path / "M.csv"), "t", "F", 1, False, rm.Prompter(input_fn=Scripted(["CONFIRM U1"]), out=lambda *_: None),
                         opener=lambda *a: FakeController(), flash=True, runner=lambda cmd, cwd=None: R(), log=lambda *_: None)
    assert code == rm.EXIT_HW


# ------------------------------------------------------------------------------------------------ SIM / mock-serial
def test_mock_serial_writes_only_under_results_simulation_and_never_manifest(tmp_path, monkeypatch, capsys):
    man = tmp_path / "data" / "MANIFEST.csv"
    (tmp_path / "data").mkdir(); man.write_text(",".join(rm.MANIFEST_COLS) + "\n")
    before = man.read_bytes()
    out = tmp_path / "results" / "simulation" / "ev01"
    rc = rm.main(["ev01", "--mock-serial", "--auto-confirm", "--cells", "U1", "--faults", "1", "--stage", "1", "--out", str(out), "--manifest", str(man)])
    # 30 runs would be slow-ish; filter via dry shape: assert it ran all 30 without touching the manifest
    assert rc == 0 and man.read_bytes() == before
    text = capsys.readouterr().out
    assert "SIM MODE" in text
    runs = [d for d in os.listdir(out) if os.path.isdir(out / d)]
    assert len(runs) == 30
    d = out / runs[0]
    assert (d / "SIM_NOTICE.txt").exists() and "SYNTHETIC, NOT DATA" in (d / "notes.md").read_text()
    first = json.loads(open(d / "run.jsonl").readline())
    assert first["flags"] == "SIM" and first["git"] == "SIM"
    idx = list(csv.DictReader(open(out / "SIM_INDEX.csv")))
    assert len(idx) == 30 and all(r["validity"] == "invalid" and "FLAGS_NOT_MEASUREMENT(SIM)" in r["validity_reason"] for r in idx)
    # the analysis pipeline must refuse SIM data twice over (path guard + flags)
    import analyze
    with pytest.raises(SystemExit):
        analyze.load_manifest_runs(str(out / "SIM_INDEX.csv"))


def test_mock_serial_refuses_output_outside_simulation(tmp_path, capsys):
    assert rm.main(["ev00", "--mock-serial", "--auto-confirm", "--cells", "U1", "--out", str(tmp_path / "data" / "raw")]) == 2
    assert "results/simulation" in capsys.readouterr().err


def test_real_mode_refuses_simulation_output(tmp_path):
    with pytest.raises(rm.PlanError):
        rm.execute(rm.load_plan("ev00"), rm.expand(rm.load_plan("ev00"))[:1], str(tmp_path / "results" / "simulation" / "x"), "m.csv", "o", "p", 1, False,
                   rm.Prompter(input_fn=Scripted([])), opener=lambda *a: None, flash=False)


def test_mock_stream_is_deterministic():
    spec = rm.expand(rm.load_plan("ev01"), cells=["U1"], faults=[1])[0]
    def lines():
        m = rm.MockStream(spec); m.write(b"START\n"); out = []
        while True:
            l = m.readline()
            if not l: return out
            out.append(l)
    assert lines() == lines() and len(lines()) > 50


def test_exchange_reads_hash_prefixed_idle_replies():
    class Ser:
        def __init__(self, lines): self.lines = list(lines); self.sent = []
        def write(self, b): self.sent.append(b)
        def readline(self): return self.lines.pop(0) if self.lines else b""
    s = Ser([b"AutoFuzzer fw=0 git=x flags=TEST\n", b'#{"n":1,"t_us":5,"ev":"cli_resp","cmd":"SEED","ok":true}\n'])
    assert rm.exchange(s, "SEED 5")["cmd"] == "SEED"
    s = Ser([b'#{"n":1,"ev":"cli_error","msg":"bad"}\n'])
    with pytest.raises(RuntimeError):
        rm.exchange(s, "BOGUS")
