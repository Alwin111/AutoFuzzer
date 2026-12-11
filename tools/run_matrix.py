#!/usr/bin/env python3
"""AutoFuzzer experiment driver (spec 9.5, 12, 13.1, HI-4).

Runs a plan from tools/plans/*.yaml (cells x faults x seeds x baselines) unattended, wrapping tools/logger.py, flashing DUT builds
with tools/build_dut.py, and appending one MANIFEST.csv row per run. It PAUSES with a printed wiring-change message at every cell
change (HI-4) and waits for the builder to type `CONFIRM <cell>`; analyzer-capture runs also wait for confirmation.

Modes
  --dry-run       expand and print the plan (runs, order, prompts, time estimate). Touches nothing, opens no port.
  --mock-serial   SIM: synthetic controller stream through the real logger. Output is forced under results/simulation/, a SIM_NOTICE.txt
                  is written in every run folder, flags are "SIM", and data/MANIFEST.csv is NEVER opened or written (spec 13.1, 24.3).
  (default)       real run: needs --port and --operator, writes data/raw + data/MANIFEST.csv. NOT yet exercised on hardware.
Resume: runs already in MANIFEST.csv with validity=valid (same experiment_id, profile, fault, seed, mode, adaptive) are skipped;
invalid runs are re-run (they are kept, never deleted).

Exit: 0 ok | 2 plan/usage error | 3 flash / wiring-check / hardware failure | 4 operator abort.
Evidence state: HOST_TESTED (plan expansion, manifest rows, resume, prompts, mock path). The CLI exchange with the real controller
(command echo format, WIRING_CHECK verdict) is UNVERIFIED on hardware.
"""
from __future__ import annotations

import argparse
import csv
import datetime as _dt
import json
import os
import random
import subprocess
import sys
import time

TOOLS = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(TOOLS)
sys.path.insert(0, TOOLS)
import analyze  # noqa: E402  (validity rules are shared, not duplicated)
import logger  # noqa: E402

PLANS_DIR = os.path.join(TOOLS, "plans")
MANIFEST_COLS = ["run_id", "utc_time", "operator", "git_hash", "flags", "controller_fw", "dut_fw", "board", "interface", "rate", "profile",
                 "seed", "policy", "mode", "adaptive", "fault_build", "experiment_id", "validity", "validity_reason", "hash_run_jsonl"]
OVERHEAD_S = 12.0                 # per-run estimate for DUT reset + config + grace (a design estimate, not measured)
RUN_END_GRACE_S = 20.0
EXIT_OK, EXIT_PLAN, EXIT_HW, EXIT_ABORT = 0, 2, 3, 4


class PlanError(Exception):
    pass


class OperatorAbort(Exception):
    pass


# ----------------------------------------------------------------------------------------------------------- plans
def _yaml(path):
    import yaml
    with open(path) as f:
        return yaml.safe_load(f)


def list_plans():
    return sorted(f[:-5] for f in os.listdir(PLANS_DIR) if f.endswith(".yaml") and not f.startswith("_"))


def load_plan(name_or_path):
    path = name_or_path if os.path.isfile(name_or_path) else os.path.join(PLANS_DIR, name_or_path + ".yaml")
    if not os.path.isfile(path):
        raise PlanError("plan not found: %s (available: %s)" % (name_or_path, ", ".join(list_plans())))
    plan = _yaml(path)
    cat = _yaml(os.path.join(PLANS_DIR, "_cells.yaml"))["cells"]
    for k in ("plan_id", "experiment_id", "cells", "faults", "seeds", "baselines", "run"):
        if k not in plan:
            raise PlanError("plan %s: missing key %r" % (path, k))
    plan["_cells"] = {}
    for c in plan["cells"]:
        if c not in cat:
            raise PlanError("plan %s: unknown cell %r (catalogue: %s)" % (path, c, ", ".join(cat)))
        plan["_cells"][c] = dict(cat[c], name=c)
    for f in plan["faults"]:
        if f not in range(6):
            raise PlanError("plan %s: fault %r not in 0..5" % (path, f))
    for b in plan["baselines"]:
        if b.get("mode") not in ("fuzz", "valid_only", "random_bytes"):
            raise PlanError("baseline %r: bad mode" % b)
    return plan


def seed_value(base, step, k):
    s = (int(base) + int(step) * k) & 0xFFFFFFFF
    if s == 0:
        raise PlanError("seed k=%d is 0 (rejected, spec 19.2)" % k)
    return s


def seed_list(sd, duration_override=None):
    """-> list of (label, k, repeat, seed). `repeats` repeats every k_list seed; extra_seed_k seeds run once."""
    base, step = sd.get("base", 0xC0DEC0DE), sd.get("step", 977)
    ks = sd["k_list"] if "k_list" in sd else list(range(int(sd["count"])))
    out = []
    for k in ks:
        for r in range(int(sd.get("repeats", 1))):
            out.append(("k%d" % k, k, r if sd.get("repeats") else None, seed_value(base, step, k)))
    for k in sd.get("extra_seed_k", []):
        out.append(("k%d" % k, k, None, seed_value(base, step, k)))
    if sd.get("include_default"):
        ds = int(sd.get("default_seed", 0xC0DEC0DE))
        if all(x[3] != ds for x in out):                 # the default equals seed_0 in the spec; never run the same seed twice by accident
            out.append(("default", None, None, ds))
    return out


def expand(plan, stage=None, cells=None, faults=None):
    """Flat ordered run list. Runs are shuffled (seeded by plan.order_seed) within each (cell, fault) block only,
    because wiring may change only between cells (HI-4)."""
    runs = []
    ov = (plan.get("stage_overrides") or {})
    for cell in plan["cells"]:
        c = plan["_cells"][cell]
        if stage is not None and c["stage"] != stage:
            continue
        if cells and cell not in cells:
            continue
        labels = ov.get(c["stage"], {}).get("baselines")
        bases = [b for b in plan["baselines"] if not labels or b["label"] in labels]
        for fault in plan["faults"]:
            if faults is not None and fault not in faults:
                continue
            block = []
            blocks = [("", plan["run"]["duration_s"], plan["seeds"])] + [(x.get("suffix", "_" + x["name"]), x["duration_s"], x["seeds"]) for x in plan.get("extra_blocks", [])]
            for suffix, dur, sd in blocks:
                for b in bases:
                    for label, k, rep, seed in seed_list(sd):
                        ev_id = plan["experiment_id"] + suffix + ("_r%02d" % rep if rep is not None else "")
                        ac = plan.get("analyzer_capture") or {}
                        cap = ((k in ac.get("k_list", [])) and rep in (None, 0) and not suffix) or (rep is not None and rep in ac.get("repeat_list", []))
                        block.append({"plan_id": plan["plan_id"], "experiment_id": ev_id, "cell": cell, "profile": c["profile"], "board": c["board"],
                                      "interface": c["interface"], "rate": c["rate"], "fault": fault, "baseline": b["label"], "mode": b["mode"],
                                      "adaptive": b["adaptive"], "seed": seed, "seed_label": label, "duration_s": dur, "policy": plan["run"].get("policy", "continue"),
                                      "diagpoll": plan["run"].get("diagpoll", 1), "analyzer_capture": bool(cap), "pre_steps": list(plan.get("pre_steps", []))})
            if plan.get("randomise", True):
                random.Random("%s|%s|%s|%s" % (plan.get("order_seed", 0), plan["plan_id"], cell, fault)).shuffle(block)
            runs += block
    return runs


def run_key(spec):
    return (spec["experiment_id"], spec["profile"], "F%d" % spec["fault"], str(spec["seed"]), spec["mode"], str(spec["adaptive"]))


def estimate_seconds(runs):
    return sum(r["duration_s"] + OVERHEAD_S for r in runs)


# --------------------------------------------------------------------------------------------------------- manifest
def read_done(manifest_path):
    """Keys of VALID runs already in the manifest (resume)."""
    done = set()
    if os.path.isfile(manifest_path):
        with open(manifest_path, newline="") as f:
            for r in csv.DictReader(f):
                if (r.get("validity") or "").lower() == "valid":
                    done.add((r["experiment_id"], r["profile"], r["fault_build"], str(r["seed"]), r["mode"], str(r["adaptive"])))
    return done


def append_manifest(manifest_path, row):
    new = not os.path.isfile(manifest_path) or os.path.getsize(manifest_path) == 0
    with open(manifest_path, "a", newline="") as f:
        w = csv.DictWriter(f, fieldnames=MANIFEST_COLS, lineterminator="\n", extrasaction="raise")
        if new:
            w.writeheader()
        w.writerow(row)
        f.flush()
        os.fsync(f.fileno())


def build_row(spec, run_dir, code, operator, dut_fw):
    """MANIFEST row from the finished run folder. validity is derived from the logger exit code + the shared analyze rules."""
    run_p = os.path.join(run_dir, "run.jsonl")
    events, reasons = [], []
    if code != logger.EXIT_OK:
        try:
            reasons.append("LOGGER_EXIT_%d: %s" % (code, json.load(open(os.path.join(run_dir, "capture_status.json")))["reason"]))
        except Exception:  # noqa: BLE001
            reasons.append("LOGGER_EXIT_%d" % code)
    try:
        events = analyze.read_events(run_p)
    except (OSError, ValueError):
        reasons.append("RUN_JSONL_UNREADABLE")
    reasons += analyze.validate_events(events)
    st = events[0] if events and events[0].get("ev") == "run_start" else {}
    if st:
        if st.get("seed") != spec["seed"]:
            reasons.append("SEED_MISMATCH(plan=%s,run=%s)" % (spec["seed"], st.get("seed")))
        if st.get("profile") != spec["profile"]:
            reasons.append("PROFILE_MISMATCH(plan=%s,run=%s)" % (spec["profile"], st.get("profile")))
        if st.get("mode") != spec["mode"] or st.get("adaptive") != spec["adaptive"]:
            reasons.append("MODE_MISMATCH(plan=%s/%s,run=%s/%s)" % (spec["mode"], spec["adaptive"], st.get("mode"), st.get("adaptive")))
        fb = analyze._norm_fault(st.get("fault_build"))
        if fb != analyze.NA and fb != "F%d" % spec["fault"]:
            reasons.append("FAULT_BUILD_MISMATCH(plan=F%d,run=%s)" % (spec["fault"], fb))
    status = {}
    try:
        status = json.load(open(os.path.join(run_dir, "capture_status.json")))
    except Exception:  # noqa: BLE001
        pass
    return {"run_id": os.path.basename(run_dir), "utc_time": status.get("finalised_utc", "UNKNOWN"), "operator": operator,
            "git_hash": st.get("git", "UNKNOWN"), "flags": st.get("flags", "UNKNOWN"), "controller_fw": st.get("fw", "UNKNOWN"), "dut_fw": dut_fw,
            "board": spec["board"], "interface": spec["interface"], "rate": spec["rate"], "profile": spec["profile"], "seed": spec["seed"],
            "policy": spec["policy"], "mode": spec["mode"], "adaptive": spec["adaptive"], "fault_build": "F%d" % spec["fault"],
            "experiment_id": spec["experiment_id"], "validity": "invalid" if reasons else "valid", "validity_reason": ";".join(reasons) or "",
            "hash_run_jsonl": logger.sha256_file(run_p) if os.path.isfile(run_p) else ""}


# ---------------------------------------------------------------------------------------------------------- prompts
def wiring_message(prev, cell, spec_cell, n_runs):
    bar = "=" * 78
    return "\n".join([
        bar, "HUMAN ACTION REQUIRED (HI-4): CELL CHANGE  %s -> %s" % (prev or "(start)", cell), bar,
        "The unattended run is PAUSED. Change the physical wiring for cell %s (profile %s, %s, %s):" % (cell, spec_cell["profile"], spec_cell["board"], spec_cell["interface"]),
        "  " + " ".join(str(spec_cell["wiring"]).split()),
        "Before confirming:",
        "  1. Power off the DUT and disconnect the previous cell's wiring. One DUT at a time. No 5 V into any ESP32 GPIO.",
        "  2. Wire the new cell per the spec tables above, and record a photo name + channel plan in notes.md for the next runs.",
        "  3. Check the static levels / continuity required by the verification register for this wiring.",
        "  4. Power the DUT and connect the logic analyzer ground first.",
        "Then %d run(s) will execute unattended for this cell." % n_runs,
        "Type exactly   CONFIRM %s   to continue, or   ABORT   to stop (the run list is resumable)." % cell, bar])


class Prompter:
    """Console prompts. Replaceable in tests. A confirmation can only come from the operator typing the token."""
    def __init__(self, input_fn=input, out=print, auto_confirm=False):
        self.input_fn, self.out, self.auto, self.log = input_fn, out, auto_confirm, []

    def _ask(self, msg, token):
        self.out(msg)
        self.log.append(msg)
        if self.auto:
            return
        while True:
            try:
                ans = self.input_fn("> ").strip()
            except EOFError:
                raise OperatorAbort("no operator input (EOF) while waiting for: %s" % token)
            if ans == token:
                return
            if ans.upper() == "ABORT":
                raise OperatorAbort("operator typed ABORT")
            self.out("not understood; type exactly '%s' or ABORT" % token)

    def cell_change(self, prev, cell, spec_cell, n_runs):
        self._ask(wiring_message(prev, cell, spec_cell, n_runs), "CONFIRM %s" % cell)

    def analyzer(self, spec):
        self._ask("\nANALYZER CAPTURE: start the logic analyzer now for run %s / F%d / seed %s (channel plan: spec 10.2, record it in notes.md). "
                  "Export capture_<run_id>.csv afterwards.\nType   CAPTURE READY   to start the run." % (spec["cell"], spec["fault"], spec["seed"]), "CAPTURE READY")


# ------------------------------------------------------------------------------------------------------ SIM stream
class MockStream:
    """SIM ONLY. Synthetic controller output for plumbing tests. Not data; never measured; flags = SIM."""
    eof = False

    def __init__(self, spec):
        self.spec, self.cmds, self.lines = spec, [], None

    def write(self, b):
        self.cmds.append(b.decode().strip())
        return len(b)

    def close(self):
        pass

    def _build(self):
        s = self.spec
        rnd = random.Random(s["seed"] ^ (s["fault"] << 28))
        frames = min(120, int(s["duration_s"]) * 10)
        n, ev = 1, []

        def add(e):
            nonlocal n
            e = dict(e, n=n)
            n += 1
            ev.append(e)
        add({"ev": "run_start", "t_us": 1000, "fw": "SIM-mock-0", "git": "SIM", "flags": "SIM", "profile": s["profile"], "board": s["board"],
             "if": s["interface"], "rate": s["rate"], "interval_ms": 100, "reply_timeout_ms": 40, "t_hb_ms": 350, "seed": s["seed"],
             "prng": "xorshift32-reject-v2", "policy": s["policy"], "mode": s["mode"], "adaptive": s["adaptive"], "duration_s": s["duration_s"],
             "fault_build": "F%d" % s["fault"]})
        trig = rnd.randrange(frames // 2, frames) if s["fault"] else None
        fcount, diag_t = 0, 0
        for i in range(frames):
            t = 1000 + 100000 * (i + 1)
            body = "".join("%02X" % rnd.randrange(256) for _ in range(4))
            add({"ev": "tx", "t_us": t, "seq": i, "wire_seq": i, "idx": i, "cls": "VALID", "phase": "BASELINE", "expect": "ACK", "len_tx": 10,
                 "bytes": "A50104" + "%02X%02X" % (i & 255, i >> 8) + body, "prng_before": 1, "prng_after": 2})
            if i == trig:
                fcount += 1
                add({"ev": "liveness_loss", "t_us": t + 400000, "age_ms": 400, "last_seqs": [i]})
                add({"ev": "outcome", "t_us": t + 400000, "seq": i, "outcome": "HEARTBEAT_LOSS"})
                add({"ev": "recovery", "t_us": t + 900000, "ms": 500, "boot": 2})
                add({"ev": "diag", "t_us": t + 950000, "boot": 2, "flags": 1, "fcount": fcount, "fseq": i})
                continue
            add({"ev": "rx", "t_us": t + 5000, "seq": i, "status": 0, "lat_us": 5000, "match": "MATCHED"})
            add({"ev": "outcome", "t_us": t + 5000, "seq": i, "outcome": "CONFORMS"})
            if i % 50 == 0:
                add({"ev": "diag", "t_us": t + 6000, "boot": 1, "flags": 1 if s["fault"] else 0, "fcount": fcount, "fseq": 0})
        add({"ev": "run_end", "t_us": 1000 + 100000 * (frames + 2), "packets": frames, "counts": {"CONFORMS": frames - (1 if trig is not None else 0)} if trig is None else
             {"CONFORMS": frames - 1, "HEARTBEAT_LOSS": 1}, "per_class": {"VALID": {"n": frames}}, "verdict": "COMPLETED", "log_overflow": 0})
        self.lines = [(json.dumps(e) + "\n").encode() for e in ev]

    def readline(self):
        if self.lines is None:
            if not any(c == "START" for c in self.cmds):
                return b""
            self._build()
        if not self.lines:
            self.eof = True
            return b""
        return self.lines.pop(0)


# ---------------------------------------------------------------------------------------------------------- engine
def config_commands(spec):
    return ["BOARD %s" % spec["board"], "PROTO %s" % spec["interface"], "PROFILE %s" % spec["profile"], "DURATION %d" % spec["duration_s"],
            "SEED %d" % spec["seed"], "POLICY %s" % spec["policy"], "MODE %s" % spec["mode"], "ADAPTIVE %d" % spec["adaptive"],
            "DIAGPOLL %d" % spec["diagpoll"]]


def exchange(ser, cmd, tries=20, mock=False):
    """Send one CLI command and read one JSON reply line (pre-capture, not logged as run data). Raises on {"ok":false}/no reply."""
    ser.write((cmd + "\n").encode())
    if mock:
        return {"ok": True, "mock": True}
    for _ in range(tries):
        raw = ser.readline()
        if not raw:
            continue
        text = raw.decode("utf-8", "replace").strip()
        if text.startswith("#"):
            text = text[1:]          # idle-state controller events are '#'-prefixed (event_logger.h); strip it before parsing
        try:
            obj = json.loads(text)
        except ValueError:
            continue
        if not isinstance(obj, dict):
            continue
        if obj.get("ok") is False or "err" in obj or "error" in obj or obj.get("ev") == "cli_error":
            raise RuntimeError("controller rejected %r: %s" % (cmd, raw.decode("utf-8", "replace").strip()))
        return obj
    raise RuntimeError("no reply to %r" % cmd)


def dry_run_report(runs, plan, out=print):
    out("DRY RUN - plan %s (%s): %d runs, no hardware touched, nothing written" % (plan["plan_id"], plan["experiment_id"], len(runs)))
    prev = None
    counts = {}
    for r in runs:
        counts[(r["cell"], r["fault"])] = counts.get((r["cell"], r["fault"]), 0) + 1
    for (cell, fault), n in counts.items():
        out("  cell %-4s fault F%d : %d runs" % (cell, fault, n))
    for r in runs:
        if r["cell"] != prev:
            out("  >> PROMPT (HI-4): wiring change to cell %s, wait for 'CONFIRM %s'" % (r["cell"], r["cell"]))
            prev = r["cell"]
    caps = sum(1 for r in runs if r["analyzer_capture"])
    out("  analyzer-capture prompts: %d" % caps)
    out("  estimated wall time: %.2f h (sum of duration + %.0f s/run overhead; a design estimate, not a measurement)" % (estimate_seconds(runs) / 3600.0, OVERHEAD_S))
    for r in runs[:5]:
        out("  e.g. %s F%d %s seed=%d mode=%s adaptive=%d %ds" % (r["cell"], r["fault"], r["baseline"], r["seed"], r["mode"], r["adaptive"], r["duration_s"]))


def execute(plan, runs, out_dir, manifest_path, operator, port, baud, mock, prompter, opener=None, flash=True, runner=subprocess.run,
            sleep=time.sleep, log=print, analyzer_prompts=True, dut_fw_note=None):
    """Execute the run list. Returns (exit_code, summary). `opener(port, baud)` -> stream (tests inject; real = pyserial)."""
    if mock:
        if os.path.normpath(os.path.abspath(out_dir)).find(os.path.join("results", "simulation")) < 0:
            raise PlanError("mock mode writes ONLY under results/simulation/ (got %s)" % out_dir)
        manifest_path = None
    else:
        if "simulation" in os.path.normpath(os.path.abspath(out_dir)).split(os.sep):
            raise PlanError("real runs must not write under results/simulation/")
    os.makedirs(out_dir, exist_ok=True)
    done = read_done(manifest_path) if manifest_path else set()
    todo = [r for r in runs if run_key(r) not in done]
    skipped = len(runs) - len(todo)
    log("%s: %d runs planned, %d already valid in the manifest (skipped), %d to run%s" % (plan["plan_id"], len(runs), skipped, len(todo), "  [SIM MOCK]" if mock else ""))
    summary = {"ran": 0, "valid": 0, "invalid": 0, "skipped": skipped, "rows": []}
    prev_cell = prev_fault = None
    ser = None
    try:
        for i, spec in enumerate(todo):
            if spec["cell"] != prev_cell:
                n_cell = sum(1 for r in todo[i:] if r["cell"] == spec["cell"])
                prompter.cell_change(prev_cell, spec["cell"], plan["_cells"][spec["cell"]], n_cell)
                prev_cell, prev_fault = spec["cell"], None
            if spec["fault"] != prev_fault:
                if flash and not mock:
                    cmd = [sys.executable, os.path.join(TOOLS, "build_dut.py"), "--board", spec["board"], "--if", spec["interface"],
                           "--fault", str(spec["fault"]), "--upload"]
                    log("flashing DUT: " + " ".join(cmd[1:]))
                    rc = runner(cmd, cwd=REPO).returncode
                    if rc != 0:
                        log("DUT flash failed (build_dut.py exit %s); stopping. The run list is resumable." % rc)
                        return EXIT_HW, summary
                prev_fault = spec["fault"]
            if spec["analyzer_capture"] and analyzer_prompts and not mock:
                prompter.analyzer(spec)
            ser = opener(port, baud) if not mock else MockStream(spec)
            try:
                if not mock:
                    for step in spec["pre_steps"]:
                        if step == "DUTRST":
                            exchange(ser, "DUTRST")
                            sleep(2.5)                                          # T_grace = 2000 ms (19.6)
                        elif step == "WIRING_CHECK":
                            log("WIRING_CHECK (MODE wiring) ...")
                            if not wiring_check(ser, spec, out_dir):
                                log("WIRING_CHECK failed for cell %s; stopping (fix wiring, then re-run to resume)." % spec["cell"])
                                return EXIT_HW, summary
                    for c in config_commands(spec):
                        exchange(ser, c)
                run_dir = new_run_dir(out_dir, spec)
                _write_pre_notes(run_dir, spec, plan, operator, mock)
                code = logger.capture(ser, run_dir, spec["duration_s"] + RUN_END_GRACE_S, idle_timeout_s=10.0,
                                      on_start=lambda: ser.write(b"START\n"))
            finally:
                if ser is not None:
                    ser.close()
            dut_fw = dut_fw_note or ("SIM" if mock else "build_dut@%s:F%d" % (analyze.commit_id()[:12], spec["fault"]))
            row = build_row(spec, run_dir, code, operator, dut_fw)
            summary["ran"] += 1
            summary["valid" if row["validity"] == "valid" else "invalid"] += 1
            summary["rows"].append(row)
            if mock:
                _append_sim_index(out_dir, row)
            else:
                append_manifest(manifest_path, row)
            log("[%d/%d] %s %s -> %s%s" % (i + 1, len(todo), row["run_id"], row["experiment_id"], row["validity"], (" (" + row["validity_reason"] + ")") if row["validity_reason"] else ""))
    except OperatorAbort as e:
        log("ABORTED by operator: %s (resumable)" % e)
        return EXIT_ABORT, summary
    except RuntimeError as e:
        log("hardware/controller error: %s" % e)
        return EXIT_HW, summary
    return EXIT_OK, summary


def new_run_dir(out_dir, spec, fault_label=None):
    """logger.make_run_dir with a collision guard: the folder name has 1 s resolution, so a rerun inside the same second of an
    identical (cell, fault, profile, seed) bumps the name's timestamp by 1 s steps (never reuses or overwrites a folder)."""
    now = _dt.datetime.now(_dt.timezone.utc)
    for k in range(120):
        try:
            return logger.make_run_dir(out_dir, spec["cell"], fault_label or "F%d" % spec["fault"], spec["profile"], spec["seed"], now=now + _dt.timedelta(seconds=k))
        except FileExistsError:
            continue
    raise RuntimeError("cannot allocate a unique run folder under %s" % out_dir)


def wiring_check(ser, spec, out_dir):
    """MODE wiring + START in the controller; passes if the capture ends cleanly and the verdict is not ABORTED_NO_DUT.
    UNVERIFIED against firmware: the spec says WIRING_CHECK cannot emit a verdict, so the pass criterion is only 'no abort'."""
    pre = os.path.join(out_dir, "_preflight")
    os.makedirs(pre, exist_ok=True)
    for c in config_commands(dict(spec, mode="wiring", adaptive=0, duration_s=15)):
        exchange(ser, c)
    d = new_run_dir(pre, spec, "wiring")
    code = logger.capture(ser, d, 30.0, idle_timeout_s=10.0, on_start=lambda: ser.write(b"START\n"))
    try:
        end = [e for e in analyze.read_events(os.path.join(d, "run.jsonl")) if e["ev"] == "run_end"]
    except Exception:  # noqa: BLE001
        return False
    return code == logger.EXIT_OK and bool(end) and end[-1].get("verdict") != "ABORTED_NO_DUT"


def _write_pre_notes(run_dir, spec, plan, operator, mock):
    c = plan["_cells"][spec["cell"]]
    with open(os.path.join(run_dir, "notes.md"), "w") as f:
        f.write("# Run notes%s\n\nplan: %s / %s\ncell: %s (%s)\nbaseline: %s\nwiring (plan text): %s\nwiring photo: UNKNOWN\nchannel plan: see spec 10.2 "
                "(operator to confirm)\nambient: UNKNOWN\nsupply: UNKNOWN\noperator: %s\nanalyzer capture planned: %s\n"
                % (" (SIM - SYNTHETIC, NOT DATA)" if mock else "", plan["plan_id"], spec["experiment_id"], spec["cell"], spec["profile"],
                   spec["baseline"], " ".join(str(c["wiring"]).split()), operator, "yes" if spec["analyzer_capture"] else "no"))
    if mock:
        with open(os.path.join(run_dir, "SIM_NOTICE.txt"), "w") as f:
            f.write("SIM: synthetic stream from tools/run_matrix.py --mock-serial. Not measurement data. Never goes into data/ or MANIFEST.csv.\n")


def _append_sim_index(out_dir, row):
    p = os.path.join(out_dir, "SIM_INDEX.csv")
    new = not os.path.isfile(p)
    with open(p, "a", newline="") as f:
        w = csv.DictWriter(f, fieldnames=MANIFEST_COLS, lineterminator="\n")
        if new:
            w.writeheader()
        w.writerow(row)


def real_opener(port, baud):                       # pragma: no cover - needs hardware
    import serial
    return serial.Serial(port, baud, timeout=0.5)


def main(argv=None, prompter=None, opener=None):
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("plan", nargs="?", help="plan name (tools/plans/<name>.yaml) or path; omit with --list")
    ap.add_argument("--list", action="store_true")
    ap.add_argument("--stage", type=int, choices=(1, 2), default=None)
    ap.add_argument("--cells", default=None, help="comma list, e.g. U1,U2")
    ap.add_argument("--faults", default=None, help="comma list, e.g. 1,4")
    ap.add_argument("--dry-run", action="store_true")
    ap.add_argument("--mock-serial", action="store_true", help="SIM: synthetic controller; output under results/simulation/ only")
    ap.add_argument("--port", default=None)
    ap.add_argument("--baud", type=int, default=115200)
    ap.add_argument("--operator", default=None)
    ap.add_argument("--out", default=None, help="raw dir (default data/raw; mock default results/simulation/<plan>)")
    ap.add_argument("--manifest", default=os.path.join(REPO, "data", "MANIFEST.csv"))
    ap.add_argument("--no-flash", action="store_true")
    ap.add_argument("--no-analyzer-prompts", action="store_true")
    ap.add_argument("--auto-confirm", action="store_true", help="ONLY with --mock-serial: skip prompts in tests")
    a = ap.parse_args(argv)
    if a.list:
        print("\n".join(list_plans()))
        return EXIT_OK
    if not a.plan:
        ap.error("plan required")
    try:
        plan = load_plan(a.plan)
        runs = expand(plan, a.stage, a.cells.split(",") if a.cells else None, [int(x) for x in a.faults.split(",")] if a.faults else None)
    except PlanError as e:
        print("run_matrix: plan error: %s" % e, file=sys.stderr)
        return EXIT_PLAN
    if not runs:
        print("run_matrix: plan expands to zero runs with these filters", file=sys.stderr)
        return EXIT_PLAN
    if a.dry_run:
        dry_run_report(runs, plan)
        return EXIT_OK
    if a.auto_confirm and not a.mock_serial:
        print("run_matrix: --auto-confirm is only allowed with --mock-serial (wiring confirmations come from the operator)", file=sys.stderr)
        return EXIT_PLAN
    if a.mock_serial:
        out = a.out or os.path.join(REPO, "results", "simulation", plan["plan_id"])
        operator = a.operator or "SIM"
        print("*** SIM MODE: synthetic data, written under results/simulation/, never to MANIFEST.csv ***")
    else:
        if not a.port or not a.operator:
            print("run_matrix: real runs need --port and --operator (or use --dry-run / --mock-serial)", file=sys.stderr)
            return EXIT_PLAN
        out, operator = a.out or os.path.join(REPO, "data", "raw"), a.operator
    try:
        code, summ = execute(plan, runs, out, a.manifest, operator, a.port, a.baud, a.mock_serial,
                             prompter or Prompter(auto_confirm=a.auto_confirm), opener or real_opener, flash=not a.no_flash,
                             analyzer_prompts=not a.no_analyzer_prompts)
    except PlanError as e:
        print("run_matrix: %s" % e, file=sys.stderr)
        return EXIT_PLAN
    print("done: ran %(ran)d, valid %(valid)d, invalid %(invalid)d, skipped %(skipped)d" % summ)
    return code


if __name__ == "__main__":
    sys.exit(main())
