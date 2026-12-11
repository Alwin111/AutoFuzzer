#!/usr/bin/env python3
"""AutoFuzzer analysis (spec 9.5, 12, 19.10, 24; docs/analysis_plan.md).

Reads data/MANIFEST.csv + data/raw/<run>/run.jsonl, applies the run-validity filter, and writes ONLY under a directory
named `processed`. Prints the commit it ran at. Never reads results/simulation/. Deterministic: fixed bootstrap seed, no
timestamps in outputs, so two runs on the same input are hash-identical (PL-03).

Conventions
- Undefined ratios are the string "NA", never 0. Every proportion carries numerator, denominator, n, method, exclusions, run ids.
- Warm-up: the first 3 VALID frames of each run are excluded from outcome/conformance statistics (spec 12).
- AMBIGUOUS outcomes (DL-C02: BAD_HEADER with an 0xA5 SEQ byte) are neither conformance nor DUT events; reported separately
  in ambiguous.csv and excluded from detection / false-event counts.
- Ground truth = DIAG fcount/fseq. A run with fewer than two DIAG events has trigger status UNKNOWN (not "no trigger").
  An untriggered trial is reported separately and is not a miss (19.7).
- Oracle event = outcome in DUT_EVENT_OUTCOMES, plus `liveness_loss` events. If a run has liveness_loss events its
  HEARTBEAT_LOSS outcomes are taken to be the same events and are not counted twice (decision DL-AN01).
- Statistics: Wilson / Clopper-Pearson, exact Poisson, exact McNemar (scipy binomtest), Holm, Kaplan-Meier + log-rank (own
  implementation, toy-checked in tests), percentile bootstrap (10,000 resamples, seed BOOTSTRAP_SEED).
- No pass threshold on any performance number (24.5). Synthetic faults only; two boards at most; no generalisation.
"""
from __future__ import annotations

import argparse
import csv
import hashlib
import json
import math
import os
import re
import subprocess
import sys

NA = "NA"
Z95 = 1.959963984540054
REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BOOTSTRAP_SEED = 20261210
BOOTSTRAP_REPS = 10000
WARMUP_VALID_FRAMES = 3
KM_CENSOR_S = 60.0
TRANSPORT_ABORT_CONSECUTIVE = 5
EVIDENCE_STATE = "HOST_TESTED (synthetic fixtures only; no hardware data analysed by this module yet)"

FRAME_LEVEL_EXCLUDED = {"HEARTBEAT_LOSS", "RESET_DETECTED", "LOGGER_INVALID"}   # event-level, not per-frame verdicts
DUT_EVENT_OUTCOMES = {"UNEXPECTED_REPLY", "WRONG_STATUS", "WRONG_SEQUENCE", "SILENT_GAP", "HEARTBEAT_LOSS", "RESET_DETECTED"}
NOT_CONFORMANCE = {"TRANSPORT_ERROR", "LOGGER_INVALID", "AMBIGUOUS"}
CELL_OF_PROFILE = {"uno_uart": "U1", "uno_i2c": "U2", "nucleo_uart": "S1", "nucleo_uart_9600": "S1b",
                   "nucleo_spi": "S2", "nucleo_i2c": "S3", "nano_uart": "N1", "nano_i2c": "N2"}
DEFAULT_PAIRS = [("U1", "S1b"), ("U2", "S3")]
SIM_MARKER = "simulation"


# ----------------------------------------------------------------------------------------------------- intervals
def ratio(num, den):
    return NA if not den else num / den


def wilson(k, n, z=Z95):
    """Wilson score interval (lo, hi) or (NA, NA) if n == 0."""
    if n <= 0:
        return (NA, NA)
    if not (0 <= k <= n):
        raise ValueError("k must be within 0..n")
    p = k / n
    d = 1 + z * z / n
    c = (p + z * z / (2 * n)) / d
    h = z * math.sqrt(p * (1 - p) / n + z * z / (4 * n * n)) / d
    return (max(0.0, c - h), min(1.0, c + h))


def clopper_pearson(k, n, alpha=0.05):
    if n <= 0:
        return (NA, NA)
    if not (0 <= k <= n):
        raise ValueError("k must be within 0..n")
    from scipy.stats import beta
    lo = 0.0 if k == 0 else float(beta.ppf(alpha / 2, k, n - k + 1))
    hi = 1.0 if k == n else float(beta.ppf(1 - alpha / 2, k + 1, n - k))
    return (lo, hi)


def poisson_rate_ci(k, exposure, alpha=0.05, per=1000.0):
    """Exact (Garwood) interval for events per `per` exposure units. (NA,NA,NA) if exposure is 0."""
    if not exposure:
        return (NA, NA, NA)
    from scipy.stats import chi2
    lo = 0.0 if k == 0 else float(chi2.ppf(alpha / 2, 2 * k)) / 2
    hi = float(chi2.ppf(1 - alpha / 2, 2 * k + 2)) / 2
    return (k / exposure * per, lo / exposure * per, hi / exposure * per)


def proportion(name, k, n, method="wilson95"):
    lo, hi = clopper_pearson(k, n) if method == "clopper_pearson95" else wilson(k, n)
    return {"metric": name, "numerator": k, "denominator": n, "value": ratio(k, n),
            "ci_method": method, "ci_lo": lo, "ci_hi": hi}


def precision_recall(tp, fp, fn):
    return {"precision": ratio(tp, tp + fp), "recall": ratio(tp, tp + fn)}


def mcnemar_exact(b, c):
    """Exact two-sided McNemar p from discordant counts (b, c); NA if there are no discordant pairs."""
    if b + c == 0:
        return NA
    from scipy.stats import binomtest
    return float(binomtest(min(b, c), b + c, 0.5).pvalue)


def holm(pvals):
    """Holm-Bonferroni adjusted p-values; NA entries stay NA and do not count toward m."""
    idx = [i for i, p in enumerate(pvals) if p != NA]
    order = sorted(idx, key=lambda i: pvals[i])
    adj, m, run = [NA] * len(pvals), len(idx), 0.0
    for r, i in enumerate(order):
        run = max(run, min(1.0, (m - r) * pvals[i]))
        adj[i] = run
    return adj


def _rng():
    import numpy as np
    return np.random.default_rng(BOOTSTRAP_SEED)


def median(xs):
    s = sorted(xs)
    n = len(s)
    if n == 0:
        return NA
    return s[n // 2] if n % 2 else (s[n // 2 - 1] + s[n // 2]) / 2


def quartiles(xs):
    if not xs:
        return (NA, NA)
    import numpy as np
    return (float(np.percentile(xs, 25)), float(np.percentile(xs, 75)))


def bootstrap_median_ci(xs, reps=BOOTSTRAP_REPS, alpha=0.05):
    """(median, lo, hi); percentile bootstrap, fixed seed. (NA,NA,NA) for empty input."""
    import numpy as np
    if not xs:
        return (NA, NA, NA)
    a = np.asarray(xs, dtype=float)
    rng = _rng()
    meds = np.median(a[rng.integers(0, len(a), size=(reps, len(a)))], axis=1)
    return (float(np.median(a)), float(np.percentile(meds, 100 * alpha / 2)), float(np.percentile(meds, 100 * (1 - alpha / 2))))


def bootstrap_paired_diff_ci(a, b, stat="median", reps=BOOTSTRAP_REPS, alpha=0.05):
    """Paired bootstrap CI of stat(a - b) over pairs. (NA,NA,NA) for no pairs."""
    import numpy as np
    if not a or len(a) != len(b):
        return (NA, NA, NA)
    d = np.asarray(a, dtype=float) - np.asarray(b, dtype=float)
    f = np.median if stat == "median" else np.mean
    rng = _rng()
    boots = f(d[rng.integers(0, len(d), size=(reps, len(d)))], axis=1)
    return (float(f(d)), float(np.percentile(boots, 100 * alpha / 2)), float(np.percentile(boots, 100 * (1 - alpha / 2))))


# ------------------------------------------------------------------------------------------ Kaplan-Meier / log-rank
def km_curve(times, events):
    """Kaplan-Meier. times: list of float; events: list of bool (True = event, False = right-censored).
    Returns list of (t, at_risk, n_events, n_censored, S(t)) at each distinct time."""
    data = sorted(zip(times, events), key=lambda x: x[0])
    n_risk, s, out, i = len(data), 1.0, [], 0
    while i < len(data):
        t, d, c = data[i][0], 0, 0
        while i < len(data) and data[i][0] == t:
            d += bool(data[i][1])
            c += not data[i][1]
            i += 1
        if d:
            s *= 1 - d / n_risk
        out.append((t, n_risk, d, c, s))
        n_risk -= d + c
    return out


def km_median(curve):
    """Smallest t with S(t) <= 0.5, or NA when the curve never reaches 0.5 (median not reached)."""
    for t, _, _, _, s in curve:
        if s <= 0.5:
            return t
    return NA


def logrank(t1, e1, t2, e2):
    """Two-sample log-rank test. Returns (chi2, p) or (NA, NA) if the variance is zero / a group is empty."""
    if not t1 or not t2:
        return (NA, NA)
    pts = sorted({t for t, e in list(zip(t1, e1)) + list(zip(t2, e2)) if e})
    o1 = e_1 = v = 0.0
    for t in pts:
        n1 = sum(1 for x in t1 if x >= t)
        n2 = sum(1 for x in t2 if x >= t)
        d1 = sum(1 for x, e in zip(t1, e1) if x == t and e)
        d2 = sum(1 for x, e in zip(t2, e2) if x == t and e)
        n, d = n1 + n2, d1 + d2
        if n < 2:
            continue
        o1 += d1
        e_1 += d * n1 / n
        v += d * (n1 / n) * (n2 / n) * (n - d) / (n - 1)
    if v <= 0:
        return (NA, NA)
    from scipy.stats import chi2
    x = (o1 - e_1) ** 2 / v
    return (x, float(chi2.sf(x, 1)))


# ---------------------------------------------------------------------------------------------------- run parsing
def read_events(path):
    ev = []
    with open(path) as f:
        for line in f:
            if line.strip():
                ev.append(json.loads(line))
    return ev


def _is_measurement(flags):
    return "MEASUREMENT" in re.split(r"[|,+ ;]+", str(flags or ""))


def _norm_fault(x):
    m = re.fullmatch(r"\s*[Ff]?(\d)\s*", str(x if x is not None else ""))
    return "F" + m.group(1) if m else NA


def validate_events(events):
    """Run-validity reasons derived from the event stream alone (spec 12, 24.4). Empty list = valid."""
    r = []
    if not events:
        return ["EMPTY_LOG"]
    prev = None
    for e in events:
        n = e.get("n")
        if prev is not None and n != prev + 1:
            r.append("LOG_GAP_OR_NON_MONOTONIC(n=%s after %s)" % (n, prev))
            break
        prev = n
    if events[0].get("ev") != "run_start":
        r.append("NO_RUN_START")
    else:
        if not _is_measurement(events[0].get("flags")):
            r.append("FLAGS_NOT_MEASUREMENT(%s)" % events[0].get("flags"))
    ends = [e for e in events if e.get("ev") == "run_end"]
    if not ends:
        r.append("NO_RUN_END")
    else:
        end = ends[-1]
        if end.get("hb_overflow", 0):
            r.append("HEARTBEAT_ISR_OVERFLOW(%d)" % end["hb_overflow"])
        if end.get("log_overflow", 0):
            r.append("LOG_OVERFLOW(%d)" % end["log_overflow"])
        if end.get("verdict") == "ABORTED_NO_DUT":
            r.append("TRANSPORT_PREFLIGHT_FAILED(ABORTED_NO_DUT)")
    mx = max([e.get("consecutive", 0) for e in events if e.get("ev") == "transport_error"] or [0])
    if mx >= TRANSPORT_ABORT_CONSECUTIVE:
        r.append("TRANSPORT_ERRORS_CONSECUTIVE(%d)" % mx)
    return r


def parse_run(events, warmup=WARMUP_VALID_FRAMES):
    """Reduce a validated event list to the per-run facts used by every metric."""
    st = next((e for e in events if e["ev"] == "run_start"), {})
    end = next((e for e in reversed(events) if e["ev"] == "run_end"), {})
    txs = [e for e in events if e["ev"] == "tx"]
    warm, seen = set(), 0
    for e in txs:
        if e.get("cls") == "VALID" and seen < warmup:
            warm.add(e["n"])
            seen += 1
    tx_of = {e["seq"]: e for e in txs}
    rx_of = {}
    for e in events:
        if e["ev"] == "rx" and e["seq"] not in rx_of:
            rx_of[e["seq"]] = e
    warm_seqs = {e["seq"] for e in txs if e["n"] in warm}
    outcomes = [e for e in events if e["ev"] == "outcome"]
    frame_out = [e for e in outcomes if e["outcome"] not in FRAME_LEVEL_EXCLUDED and e["seq"] not in warm_seqs]
    loss = [e for e in events if e["ev"] == "liveness_loss"]
    ev_events = []                                  # oracle events: (n, t_us, kind, outcome)
    for e in outcomes:
        o = e["outcome"]
        if o in ("UNEXPECTED_REPLY", "WRONG_STATUS", "WRONG_SEQUENCE", "SILENT_GAP", "RESET_DETECTED") and e["seq"] not in warm_seqs:
            ev_events.append((e["n"], e.get("t_us"), "outcome", o))
        elif o == "HEARTBEAT_LOSS" and not loss:
            ev_events.append((e["n"], e.get("t_us"), "outcome", o))
    ev_events += [(e["n"], e.get("t_us"), "liveness_loss", "LIVENESS_LOSS") for e in loss]
    ev_events.sort()
    return {"start": st, "end": end, "txs": txs, "tx_of": tx_of, "rx_of": rx_of, "warm_seqs": warm_seqs, "n_warm": len(warm),
            "outcomes": outcomes, "frame_out": frame_out, "oracle_events": ev_events,
            "diags": [e for e in events if e["ev"] == "diag"], "loss": loss,
            "recov": [e for e in events if e["ev"] == "recovery"],
            "replays": [e for e in events if e["ev"] == "replay"], "mins": [e for e in events if e["ev"] == "minimise"],
            "terr": [e for e in events if e["ev"] == "transport_error"], "events": events}


def conformance(frame_out, tx_of):
    """Reply conformance over required-response transactions only (19.10). AMBIGUOUS/transport are excluded."""
    req = conf = 0
    for e in frame_out:
        t = tx_of.get(e["seq"])
        if t is None or t.get("expect") in (None, "NONE") or e["outcome"] in NOT_CONFORMANCE:
            continue
        req += 1
        conf += e["outcome"] == "CONFORMS"
    return conf, req


def summarise_run(events, warmup=0):
    """Per-run counts. `warmup` defaults to 0 here (legacy skeleton API); the pipeline always passes 3 (spec 12)."""
    p = parse_run(events, warmup)
    counts = {}
    for e in p["frame_out"]:
        counts[e["outcome"]] = counts.get(e["outcome"], 0) + 1
    nconf, nreq = conformance(p["frame_out"], p["tx_of"])
    return {"packets": len(p["txs"]), "outcomes": counts, "verdict": p["end"].get("verdict"),
            "reply_conformance": proportion("reply_conformance", nconf, nreq)}


def trigger_info(p):
    """Ground truth from DIAG deltas. Returns dict(status YES|NO|UNKNOWN, total, first_fseq, first_diag_n, reason)."""
    d = p["diags"]
    if len(d) < 2:
        return {"status": "UNKNOWN", "total": NA, "first_fseq": NA, "first_diag_n": NA, "reason": "DIAG_UNAVAILABLE(<2 diag events)"}
    total, first, flags = 0, None, []
    for prev, cur in zip(d, d[1:]):
        if cur["boot"] == prev["boot"] or cur["fcount"] >= prev["fcount"]:
            delta = (cur["fcount"] - prev["fcount"]) % 256          # u8 counter; wrap assumed when same boot
        else:
            delta = cur["fcount"]                                   # noinit state re-initialised after reboot
            flags.append("NOINIT_REINIT")
        if delta > 0 and first is None:
            first = cur
        total += delta
    return {"status": "YES" if total > 0 else "NO", "total": total, "first_fseq": first["fseq"] if first else NA,
            "first_diag_n": first["n"] if first else NA, "reason": ";".join(sorted(set(flags)))}


def trigger_tx(p, ti):
    """tx event of the first triggering frame (matched by wire SEQ = fseq, latest before the diag), or None."""
    if ti["status"] != "YES":
        return None
    best = None
    for t in p["txs"]:
        if t["n"] < ti["first_diag_n"] and t.get("wire_seq", t["seq"]) == ti["first_fseq"]:
            best = t
    return best


def analyze_run(events, row, warmup=WARMUP_VALID_FRAMES):
    p = parse_run(events, warmup)
    st = p["start"]
    fault = _norm_fault(row.get("fault_build")) if _norm_fault(row.get("fault_build")) != NA else _norm_fault(st.get("fault_build"))
    profile = row.get("profile") or st.get("profile") or NA
    ti = trigger_info(p)
    ttx = trigger_tx(p, ti)
    t0 = p["txs"][0].get("t_us") if p["txs"] else None
    ev = [e for e in p["oracle_events"]]
    detected, det_event = NA, None
    if ti["status"] == "YES":
        lo_n = ttx["n"] if ttx else (ti["first_diag_n"] if ti["first_diag_n"] != NA else 0)
        if not ttx:                       # fall back to the diag n of the snapshot BEFORE the delta
            prevs = [d["n"] for d in p["diags"] if d["n"] < ti["first_diag_n"]]
            lo_n = prevs[-1] if prevs else 0
        after = [x for x in ev if x[0] >= lo_n]
        detected, det_event = (1 if after else 0), (after[0] if after else None)
    t_trig = ttx.get("t_us") if ttx else None
    lat_us = (det_event[1] - t_trig) if (det_event and det_event[1] is not None and t_trig is not None) else NA
    ttt = ((t_trig - t0) / 1e6) if (t_trig is not None and t0 is not None) else NA
    nconf, nreq = conformance(p["frame_out"], p["tx_of"])
    counts, per_cls, ambiguous = {}, {}, {}
    for e in p["frame_out"]:
        counts[e["outcome"]] = counts.get(e["outcome"], 0) + 1
        c = (p["tx_of"].get(e["seq"]) or {}).get("cls", "UNKNOWN")
        pc = per_cls.setdefault(c, {"frames": 0, "required": 0, "conform": 0, "unexpected_reply": 0, "silent_gap": 0, "ambiguous": 0})
        pc["frames"] += 1
        if e["outcome"] == "AMBIGUOUS":
            ambiguous[e.get("reason", "UNSPECIFIED")] = ambiguous.get(e.get("reason", "UNSPECIFIED"), 0) + 1
            pc["ambiguous"] += 1
        elif e["outcome"] not in NOT_CONFORMANCE and (p["tx_of"].get(e["seq"]) or {}).get("expect") not in (None, "NONE"):
            pc["required"] += 1
            pc["conform"] += e["outcome"] == "CONFORMS"
        pc["unexpected_reply"] += e["outcome"] == "UNEXPECTED_REPLY"
        pc["silent_gap"] += e["outcome"] == "SILENT_GAP"
    all_counts = {}
    for e in p["outcomes"]:
        all_counts[e["outcome"]] = all_counts.get(e["outcome"], 0) + 1
    end = p["end"]
    consistent = (end.get("counts") == all_counts) if end else NA
    lost = {e["seq"] for e in p["outcomes"] if e["outcome"] in ("TRANSPORT_ERROR", "LOGGER_INVALID")}
    valid_cases = sum(1 for t in p["txs"] if t["seq"] not in lost)
    t_end, t_beg = end.get("t_us"), t0
    elapsed = ((t_end - t_beg) / 1e6) if (t_end is not None and t_beg is not None and t_end >= t_beg) else NA
    hts = [e.get("host_t") for e in events if e.get("host_t") is not None]
    wall = (hts[-1] - hts[0]) if len(hts) > 1 else NA
    iv = st.get("interval_ms")
    ceiling = (1000.0 / iv) if iv else NA
    thr = (valid_cases / elapsed) if elapsed not in (NA, 0) else NA
    lat = [e["lat_us"] for e in p["rx_of"].values() if e.get("match") == "MATCHED" and e["seq"] not in p["warm_seqs"]]
    mode, adaptive = st.get("mode"), st.get("adaptive")
    baseline = {"valid_only": "B0", "random_bytes": "B1"}.get(mode) or (("B3" if adaptive else "B2") if mode == "fuzz" else str(mode))
    dp = re.search(r"DP([01])", str(row.get("experiment_id", "")))
    tx_hash = hashlib.sha256(b"".join(bytes.fromhex(t["bytes"]) for t in p["txs"])).hexdigest()
    return {
        "p": p, "profile": profile, "cell": CELL_OF_PROFILE.get(profile, profile), "fault": fault, "baseline": baseline,
        "seed": st.get("seed", NA), "diagpoll": (dp.group(1) if dp else NA), "packets": len(p["txs"]),
        "counts": counts, "all_counts": all_counts, "per_class": per_cls, "ambiguous": ambiguous,
        "conf": (nconf, nreq), "trigger": ti, "trigger_tx_n": ttx["n"] if ttx else NA, "detected": detected,
        "lat_us": lat_us, "time_to_trigger_s": ttt, "oracle_events": ev, "frames_judged": len(p["frame_out"]),
        "verdict": end.get("verdict"), "run_end_consistent": consistent, "valid_cases": valid_cases, "elapsed_s": elapsed,
        "wall_s": wall, "ceiling_fps": ceiling, "throughput_fps": thr, "reply_lat_us": lat, "tx_hash": tx_hash,
        "duration_s": st.get("duration_s", NA), "n_warm": p["n_warm"], "transport_errors": len(p["terr"]),
        "hb_overflow": end.get("hb_overflow", 0)}


# ----------------------------------------------------------------------------------------------------- IO helpers
def commit_id():
    try:
        return subprocess.check_output(["git", "rev-parse", "HEAD"], stderr=subprocess.DEVNULL, text=True, cwd=REPO).strip()
    except Exception:  # noqa: BLE001
        return "UNKNOWN"


def tree_dirty():
    try:
        return bool(subprocess.check_output(["git", "status", "--porcelain", "--", "tools"], stderr=subprocess.DEVNULL, text=True, cwd=REPO).strip())
    except Exception:  # noqa: BLE001
        return NA


def check_out_dir(out):
    if os.path.basename(os.path.normpath(out)) != "processed":
        raise SystemExit("refusing to write outside a 'processed' directory: %s" % out)


def check_not_simulation(path):
    parts = [x.lower() for x in os.path.normpath(os.path.abspath(path)).split(os.sep)]
    if SIM_MARKER in parts:
        raise SystemExit("refusing to read simulation data (results/simulation is never analysed, spec 13.1/24.3): %s" % path)


def sha256_file(p):
    h = hashlib.sha256()
    with open(p, "rb") as f:
        for ch in iter(lambda: f.read(65536), b""):
            h.update(ch)
    return h.hexdigest()


def fmt(x):
    if isinstance(x, float):
        return "NA" if math.isnan(x) else repr(round(x, 9))
    return x


def write_csv(path, cols, rows):
    with open(path, "w", newline="") as f:
        w = csv.DictWriter(f, fieldnames=cols, lineterminator="\n", extrasaction="ignore")
        w.writeheader()
        for r in rows:
            w.writerow({k: fmt(r.get(k, NA)) for k in cols})


def _rid(r):
    return r.get("run_id") or r.get("run_dir") or NA


def resolve_run_dir(row, manifest_dir, raw_dir):
    if row.get("run_dir"):
        return os.path.join(manifest_dir, row["run_dir"])
    return os.path.join(raw_dir, row["run_id"])


def verify_run_files(run_dir, row=None):
    """PL-05 for one run: sha256.txt entries vs files, manifest hash vs run.jsonl. Returns list of problems."""
    probs = []
    shp = os.path.join(run_dir, "sha256.txt")
    if not os.path.isfile(os.path.join(run_dir, "run.jsonl")):
        return ["MISSING_RUN_JSONL"]
    if os.path.isfile(shp):
        for line in open(shp):
            if not line.strip():
                continue
            h, _, name = line.rstrip("\n").partition("  ")
            fp = os.path.join(run_dir, name)
            if not os.path.isfile(fp):
                probs.append("MISSING_FILE(%s)" % name)
            elif sha256_file(fp) != h:
                probs.append("HASH_MISMATCH(%s)" % name)
    else:
        probs.append("NO_SHA256_TXT")
    mh = (row or {}).get("hash_run_jsonl")
    if mh and mh not in ("", NA, "UNKNOWN") and sha256_file(os.path.join(run_dir, "run.jsonl")) != mh:
        probs.append("MANIFEST_HASH_MISMATCH(run.jsonl)")
    return probs


def verify_manifest(manifest_path, raw_dir=None):
    """PL-05: every manifest row has its run folder, files match sha256.txt, manifest hash matches. Returns rows."""
    mdir = os.path.dirname(os.path.abspath(manifest_path))
    raw_dir = raw_dir or os.path.join(mdir, "raw")
    out = []
    with open(manifest_path, newline="") as f:
        for r in csv.DictReader(f):
            d = resolve_run_dir(r, mdir, raw_dir)
            probs = verify_run_files(d, r) if os.path.isdir(d) else ["MISSING_RUN_FOLDER"]
            out.append({"run_id": _rid(r), "ok": "yes" if not probs else "no", "problems": ";".join(probs)})
    return out


def load_manifest_runs(manifest_path, raw_dir=None, warmup=WARMUP_VALID_FRAMES):
    """Apply the validity filter. Returns (valid_runs, invalid_rows, all_started). Never raises on bad runs."""
    check_not_simulation(manifest_path)
    mdir = os.path.dirname(os.path.abspath(manifest_path))
    raw_dir = raw_dir or os.path.join(mdir, "raw")
    check_not_simulation(raw_dir)
    valid, invalid, started = [], [], 0
    with open(manifest_path, newline="") as f:
        rows = list(csv.DictReader(f))
    for r in rows:
        started += 1
        rid = _rid(r)
        if (r.get("validity") or "valid").strip().lower() != "valid":
            invalid.append({"run_id": rid, "source": "manifest", "reasons": (r.get("validity_reason") or "MANIFEST_MARKED_INVALID").strip() or "MANIFEST_MARKED_INVALID"})
            continue
        d = resolve_run_dir(r, mdir, raw_dir)
        check_not_simulation(d)
        reasons = []
        if not os.path.isfile(os.path.join(d, "run.jsonl")):
            invalid.append({"run_id": rid, "source": "files", "reasons": "MISSING_RUN_JSONL"})
            continue
        if os.path.isfile(os.path.join(d, "INVALID")):
            reasons.append("INVALID_MARKER(%s)" % open(os.path.join(d, "INVALID")).read().strip().replace("\n", " "))
        cs = os.path.join(d, "capture_status.json")
        if os.path.isfile(cs):
            try:
                if not json.load(open(cs)).get("valid", True):
                    reasons.append("CAPTURE_STATUS_INVALID")
            except ValueError:
                reasons.append("CAPTURE_STATUS_UNREADABLE")
        reasons += [x for x in verify_run_files(d, r) if x != "NO_SHA256_TXT"]
        try:
            events = read_events(os.path.join(d, "run.jsonl"))
        except ValueError:
            invalid.append({"run_id": rid, "source": "files", "reasons": ";".join(reasons + ["UNPARSEABLE_RUN_JSONL"])})
            continue
        reasons += validate_events(events)
        st = events[0] if events and events[0].get("ev") == "run_start" else {}
        mf, sf = _norm_fault(r.get("fault_build")), _norm_fault(st.get("fault_build"))
        if mf != NA and sf != NA and mf != sf:
            reasons.append("FAULT_BUILD_MISMATCH(manifest=%s,run=%s)" % (mf, sf))
        if r.get("seed") not in (None, "", "UNKNOWN") and st.get("seed") is not None and str(r["seed"]) != str(st["seed"]):
            reasons.append("SEED_MISMATCH(manifest=%s,run=%s)" % (r["seed"], st["seed"]))
        if r.get("profile") not in (None, "", "UNKNOWN") and st.get("profile") and r["profile"] != st["profile"]:
            reasons.append("PROFILE_MISMATCH(manifest=%s,run=%s)" % (r["profile"], st["profile"]))
        if reasons:
            invalid.append({"run_id": rid, "source": "events/files", "reasons": ";".join(reasons)})
            continue
        a = analyze_run(events, r, warmup)
        a["run_id"], a["row"] = rid, r
        valid.append(a)
    return valid, invalid, started


# ------------------------------------------------------------------------------------------------ metric builders
class Metrics:
    COLS = ["scope", "metric", "numerator", "denominator", "n", "value", "ci_method", "ci_lo", "ci_hi", "exclusions", "run_ids"]

    def __init__(self):
        self.rows = []

    def prop(self, scope, metric, k, n, method="wilson95", exclusions="none", runs=()):
        p = proportion(metric, k, n, method)
        self.rows.append({"scope": scope, "metric": metric, "numerator": k, "denominator": n, "n": n, "value": p["value"],
                          "ci_method": method, "ci_lo": p["ci_lo"], "ci_hi": p["ci_hi"], "exclusions": exclusions, "run_ids": ";".join(sorted(runs))})

    def stat(self, scope, metric, value, n, method, lo=NA, hi=NA, exclusions="none", runs=()):
        self.rows.append({"scope": scope, "metric": metric, "numerator": NA, "denominator": NA, "n": n, "value": value, "ci_method": method,
                          "ci_lo": lo, "ci_hi": hi, "exclusions": exclusions, "run_ids": ";".join(sorted(runs))})

    def rate(self, scope, metric, k, exposure, per, runs=(), exclusions="none"):
        v, lo, hi = poisson_rate_ci(k, exposure, per=per)
        self.rows.append({"scope": scope, "metric": metric, "numerator": k, "denominator": exposure, "n": exposure, "value": v,
                          "ci_method": "exact_poisson95 (per %g)" % per, "ci_lo": lo, "ci_hi": hi, "exclusions": exclusions, "run_ids": ";".join(sorted(runs))})


def group_by(runs, key):
    g = {}
    for r in runs:
        g.setdefault(key(r), []).append(r)
    return dict(sorted(g.items(), key=lambda kv: str(kv[0])))


def _num(x):
    return isinstance(x, (int, float)) and not isinstance(x, bool)


def km_inputs(runs):
    """(times, events, n_unknown). Runs with UNKNOWN trigger status are excluded; no-trigger runs censor at <=60 s."""
    t, e, unk = [], [], 0
    for r in runs:
        s = r["trigger"]["status"]
        if s == "UNKNOWN":
            unk += 1
        elif s == "YES" and _num(r["time_to_trigger_s"]):
            t.append(float(r["time_to_trigger_s"])); e.append(True)
        elif s == "YES":
            unk += 1
        else:
            d = r["duration_s"]
            t.append(min(KM_CENSOR_S, float(d)) if _num(d) and d else KM_CENSOR_S); e.append(False)
    return t, e, unk


def compute(runs, invalid, started, pairs, root_causes):
    """All metric tables. Returns dict name -> (cols, rows)."""
    M = Metrics()
    T = {}
    # ---- per-run summary (legacy columns first)
    rs = []
    for r in runs:
        nc, nr = r["conf"]
        p = proportion("reply_conformance", nc, nr)
        rs.append({"run_dir": r["run_id"], "packets": r["packets"], "verdict": r["verdict"], "numerator": nc, "denominator": nr,
                   "value": p["value"], "ci_method": p["ci_method"], "ci_lo": p["ci_lo"], "ci_hi": p["ci_hi"], "cell": r["cell"],
                   "fault": r["fault"], "baseline": r["baseline"], "seed": r["seed"], "warmup_excluded": r["n_warm"],
                   "frames_judged": r["frames_judged"], "oracle_events": len(r["oracle_events"]),
                   "ambiguous": sum(r["ambiguous"].values()), "trigger_status": r["trigger"]["status"],
                   "trigger_count": r["trigger"]["total"], "detected": r["detected"], "run_end_consistent": r["run_end_consistent"],
                   "transport_errors": r["transport_errors"]})
    T["run_summary"] = (["run_dir", "packets", "verdict", "numerator", "denominator", "value", "ci_method", "ci_lo", "ci_hi", "cell", "fault",
                         "baseline", "seed", "warmup_excluded", "frames_judged", "oracle_events", "ambiguous", "trigger_status",
                         "trigger_count", "detected", "run_end_consistent", "transport_errors"], rs)
    # ---- invalid-run rate
    M.prop("all", "invalid_run_rate", len(invalid), started, exclusions="none (denominator = all started campaigns in the manifest)",
           runs=[i["run_id"] for i in invalid])
    T["invalid_runs"] = (["run_id", "source", "reasons"], invalid)
    # ---- ambiguity
    amb = []
    for r in runs:
        for reason, c in sorted(r["ambiguous"].items()):
            amb.append({"run_id": r["run_id"], "cell": r["cell"], "fault": r["fault"], "reason": reason, "count": c})
    T["ambiguous"] = (["run_id", "cell", "fault", "reason", "count"], amb)
    # ---- per cell x fault: EV-01 confusion, trigger, detection, latency, KM
    conf_rows, miss_rows, lat_rows, km_rows, trial_rows = [], [], [], [], []
    for (cell, fault), g in group_by([r for r in runs if r["baseline"] in ("B2", "B3", "B0", "B1")], lambda r: (r["cell"], r["fault"])).items():
        scope = "cell=%s,fault=%s" % (cell, fault)
        ids = [r["run_id"] for r in g]
        known = [r for r in g if r["trigger"]["status"] != "UNKNOWN"]
        yes = [r for r in known if r["trigger"]["status"] == "YES"]
        no = [r for r in known if r["trigger"]["status"] == "NO"]
        unk = [r for r in g if r["trigger"]["status"] == "UNKNOWN"]
        det = [r for r in yes if r["detected"] == 1]
        ev_no_trig = [r for r in no if r["oracle_events"]]
        if fault != "F0":
            M.prop(scope, "trigger_rate", len(yes), len(known), "clopper_pearson95", "%d runs with DIAG unavailable (status UNKNOWN) excluded" % len(unk), ids)
            M.prop(scope, "detection_sensitivity", len(det), len(yes), "clopper_pearson95", "untriggered runs excluded (not misses, 19.7)", [r["run_id"] for r in yes])
        # confusion: trigger yes/no x oracle event yes/no (per run)
        tp, fn = len(det), len(yes) - len(det)
        fp, tn = len(ev_no_trig), len(no) - len(ev_no_trig)
        conf_rows.append({"cell": cell, "fault": fault, "trigger_yes_event_yes": tp, "trigger_yes_event_no_MISS": fn,
                          "trigger_no_event_yes": fp, "trigger_no_event_no": tn, "trigger_unknown": len(unk), "n_runs": len(g),
                          "precision": precision_recall(tp, fp, fn)["precision"], "recall": precision_recall(tp, fp, fn)["recall"]})
        M.prop(scope, "precision(run-level)", tp, tp + fp, "wilson95", "trigger UNKNOWN runs excluded", ids)
        M.prop(scope, "recall(run-level)", tp, tp + fn, "wilson95", "trigger UNKNOWN runs excluded", ids)
        for r in g:
            trial_rows.append({"run_id": r["run_id"], "cell": cell, "fault": fault, "seed": r["seed"], "baseline": r["baseline"],
                               "trigger_status": r["trigger"]["status"], "trigger_count": r["trigger"]["total"], "detected": r["detected"],
                               "oracle_events": len(r["oracle_events"]), "trigger_note": r["trigger"]["reason"]})
        for r in yes:
            if r["detected"] == 0:
                ev = "transport_errors=%d;hb_overflow=%s;diag_events=%d" % (r["transport_errors"], r["hb_overflow"], len(r["p"]["diags"]))
                miss_rows.append({"run_id": r["run_id"], "cell": cell, "fault": fault, "seed": r["seed"],
                                  "root_cause": root_causes.get(r["run_id"], "UNTRIAGED"), "evidence": ev})
        lats = [r["lat_us"] / 1000.0 for r in yes if _num(r["lat_us"])]
        med, lo, hi = bootstrap_median_ci(lats)
        q1, q3 = quartiles(lats)
        M.stat(scope, "detection_latency_ms_median(t_us same clock; resolution = tx event time)", med, len(lats), "bootstrap_percentile95(10000,seed=%d)" % BOOTSTRAP_SEED,
               lo, hi, "%d triggered runs without both timestamps / no detection excluded" % (len(yes) - len(lats)), [r["run_id"] for r in yes])
        M.stat(scope, "detection_latency_ms_IQR", NA if q1 == NA else q3 - q1, len(lats), "IQR(%s,%s)" % (fmt(q1), fmt(q3)))
        for r in yes:
            lat_rows.append({"run_id": r["run_id"], "cell": cell, "fault": fault, "seed": r["seed"], "latency_ms": r["lat_us"] / 1000.0 if _num(r["lat_us"]) else NA})
        t, e, nunk = km_inputs(g)
        cur = km_curve(t, e) if t else []
        for (tt, nr, d, c, s) in cur:
            km_rows.append({"group": scope, "metric": "time_to_trigger_s", "time_s": tt, "at_risk": nr, "events": d, "censored": c, "survival": s})
        M.stat(scope, "time_to_first_trigger_s_KM_median", km_median(cur) if cur else NA, len(t), "kaplan_meier (censored at <=%gs; no CI: Greenwood not implemented)" % KM_CENSOR_S,
               exclusions="%d runs with trigger UNKNOWN/untimed excluded; trigger time resolution is the tx event, observed via DIAG poll" % nunk, runs=ids)
    T["confusion"] = (["cell", "fault", "trigger_yes_event_yes", "trigger_yes_event_no_MISS", "trigger_no_event_yes", "trigger_no_event_no",
                       "trigger_unknown", "n_runs", "precision", "recall"], conf_rows)
    T["confusion_trials"] = (["run_id", "cell", "fault", "seed", "baseline", "trigger_status", "trigger_count", "detected", "oracle_events", "trigger_note"], trial_rows)
    T["misses"] = (["run_id", "cell", "fault", "seed", "root_cause", "evidence"], miss_rows)
    T["latency"] = (["run_id", "cell", "fault", "seed", "latency_ms"], lat_rows)
    T["km_curves"] = (["group", "metric", "time_s", "at_risk", "events", "censored", "survival"], km_rows)
    # ---- EV-02/EV-03 false-event baseline (F0) and per-class conformance
    f0 = [r for r in runs if r["fault"] == "F0"]
    fe_rows, cls_rows = [], []
    for cell, g in group_by(f0, lambda r: r["cell"]).items():
        scope = "cell=%s,fault=F0" % cell
        ids = [r["run_id"] for r in g]
        frames = sum(r["frames_judged"] for r in g)
        ev = sum(len(r["oracle_events"]) for r in g)
        M.rate(scope, "false_events_per_1000_frames", ev, frames, 1000.0, ids, "warm-up, AMBIGUOUS and TRANSPORT_ERROR frames are not in the exposure only if excluded by the oracle; exposure = judged frames")
        M.prop(scope, "false_event_run_rate(runs with >=1 false event / F0 runs)", sum(1 for r in g if r["oracle_events"]), len(g), "wilson95", "none", ids)
        for r in g:
            for (n, t, kind, o) in r["oracle_events"]:
                fe_rows.append({"run_id": r["run_id"], "cell": cell, "n": n, "kind": kind, "outcome": o,
                                "root_cause": root_causes.get(r["run_id"], "UNTRIAGED")})
        fr = sum(r["packets"] for r in g)
        att = [r["throughput_fps"] / r["ceiling_fps"] for r in g if _num(r["throughput_fps"]) and _num(r["ceiling_fps"]) and r["ceiling_fps"]]
        M.stat(scope, "pacing_ceiling_attained(median throughput/ceiling)", median(att), len(att), "descriptive", exclusions="runs without t_us or interval excluded")
        agg = {}
        for r in g:
            for c, v in r["per_class"].items():
                a = agg.setdefault(c, dict(frames=0, required=0, conform=0, unexpected_reply=0, silent_gap=0, ambiguous=0))
                for k in a:
                    a[k] += v[k]
        for c, a in sorted(agg.items()):
            w = proportion("conformance", a["conform"], a["required"])
            cls_rows.append({"cell": cell, "fault": "F0", "cls": c, "frames": a["frames"], "required": a["required"], "conform": a["conform"],
                             "conformance": w["value"], "ci_lo": w["ci_lo"], "ci_hi": w["ci_hi"], "unexpected_reply": a["unexpected_reply"],
                             "silent_gap": a["silent_gap"], "ambiguous": a["ambiguous"]})
    T["false_events"] = (["run_id", "cell", "n", "kind", "outcome", "root_cause"], fe_rows)
    T["conformance_by_class"] = (["cell", "fault", "cls", "frames", "required", "conform", "conformance", "ci_lo", "ci_hi", "unexpected_reply", "silent_gap", "ambiguous"], cls_rows)
    # ---- throughput
    thr = [{"run_id": r["run_id"], "cell": r["cell"], "valid_cases": r["valid_cases"], "elapsed_s_controller": r["elapsed_s"], "wall_s_host": r["wall_s"],
            "paused_s": NA, "throughput_fps_active": r["throughput_fps"], "ceiling_fps_interval": r["ceiling_fps"],
            "attained": (r["throughput_fps"] / r["ceiling_fps"]) if _num(r["throughput_fps"]) and _num(r["ceiling_fps"]) and r["ceiling_fps"] else NA,
            "exceeds_ceiling": ("YES" if _num(r["throughput_fps"]) and _num(r["ceiling_fps"]) and r["throughput_fps"] > r["ceiling_fps"] * 1.001 else "no")} for r in runs]
    T["throughput"] = (["run_id", "cell", "valid_cases", "elapsed_s_controller", "wall_s_host", "paused_s", "throughput_fps_active", "ceiling_fps_interval", "attained", "exceeds_ceiling"], thr)
    # ---- replay / minimise / recovery
    rep, mnr, rec = [], [], []
    for cell, g in group_by(runs, lambda r: r["cell"]).items():
        for mode in ("cold", "warm"):
            es = [(r["run_id"], e) for r in g for e in r["p"]["replays"] if e["mode"] == mode]
            k, n = sum(e["k"] for _, e in es), sum(e["R"] for _, e in es)
            M.prop("cell=%s,mode=%s" % (cell, mode), "replay_reproducibility(reproductions/attempts)", k, n, "clopper_pearson95", "none", {i for i, _ in es})
            for cl in ("DETERMINISTIC", "INTERMITTENT", "NOT_REPRODUCED"):
                rep.append({"cell": cell, "mode": mode, "class": cl, "count": sum(1 for _, e in es if e["class"] == cl)})
        mins = [(r["run_id"], e) for r in g for e in r["p"]["mins"] if e["orig"] > 0 and e["min"] <= e["orig"]]
        ratios = [e["min"] / e["orig"] for _, e in mins]
        med, lo, hi = bootstrap_median_ci(ratios)
        M.stat("cell=%s" % cell, "minimisation_ratio_median(min_bytes/orig_bytes)", med, len(ratios), "bootstrap_percentile95(10000,seed=%d)" % BOOTSTRAP_SEED, lo, hi,
               "only successfully minimised cases", {i for i, _ in mins})
        for i, e in mins:
            mnr.append({"run_id": i, "cell": cell, "rec": e["rec"], "orig": e["orig"], "min": e["min"], "probes": e["probes"], "ratio": e["min"] / e["orig"]})
        losses = sum(len(r["p"]["loss"]) for r in g)
        recs = [e["ms"] for r in g for e in r["p"]["recov"]]
        M.prop("cell=%s" % cell, "recovered_fraction(recovery events/liveness_loss events)", min(len(recs), losses), losses, "clopper_pearson95",
               "alternative to KM: right-censoring time of unrecovered losses is not logged", {r["run_id"] for r in g})
        med, lo, hi = bootstrap_median_ci(recs)
        M.stat("cell=%s" % cell, "recovery_time_ms_median(recovered only)", med, len(recs), "bootstrap_percentile95(10000,seed=%d)" % BOOTSTRAP_SEED, lo, hi)
        rec += [{"run_id": r["run_id"], "cell": cell, "ms": e["ms"], "boot": e["boot"]} for r in g for e in r["p"]["recov"]]
    T["replay"] = (["cell", "mode", "class", "count"], rep)
    T["minimise"] = (["run_id", "cell", "rec", "orig", "min", "probes", "ratio"], mnr)
    T["recovery"] = (["run_id", "cell", "ms", "boot"], rec)
    # ---- EV-02 baselines (B0..B3) on faults F1/F4, paired by seed vs B2
    ev02 = []
    base = {}
    for (cell, fault, b), g in group_by(runs, lambda r: (r["cell"], r["fault"], r["baseline"])).items():
        base[(cell, fault, b)] = {r["seed"]: r for r in g}
    done = set()
    for (cell, fault, b) in sorted(base):
        if fault not in ("F1", "F4") or b == "B2" or (cell, fault, "B2") not in base or len({x[2] for x in base if x[:2] == (cell, fault)}) < 2:
            continue
        bs, ref = base[(cell, fault, b)], base[(cell, fault, "B2")]
        seeds = sorted(s for s in bs if s in ref and bs[s]["trigger"]["status"] != "UNKNOWN" and ref[s]["trigger"]["status"] != "UNKNOWN")
        x = sum(1 for s in seeds if bs[s]["trigger"]["status"] == "YES" and ref[s]["trigger"]["status"] == "NO")
        y = sum(1 for s in seeds if bs[s]["trigger"]["status"] == "NO" and ref[s]["trigger"]["status"] == "YES")
        tb, eb, _ = km_inputs([bs[s] for s in seeds]); tr, er, _ = km_inputs([ref[s] for s in seeds])
        lr = logrank(tb, eb, tr, er)
        ev02.append({"cell": cell, "fault": fault, "baseline": b, "reference": "B2", "pairs": len(seeds), "only_baseline_triggers": x, "only_B2_triggers": y,
                     "mcnemar_exact_p": mcnemar_exact(x, y), "logrank_chi2": lr[0], "logrank_p": lr[1],
                     "trigger_rate_baseline": ratio(sum(1 for s in seeds if bs[s]["trigger"]["status"] == "YES"), len(seeds)),
                     "trigger_rate_B2": ratio(sum(1 for s in seeds if ref[s]["trigger"]["status"] == "YES"), len(seeds))})
    T["ev02_baselines"] = (["cell", "fault", "baseline", "reference", "pairs", "only_baseline_triggers", "only_B2_triggers", "mcnemar_exact_p", "logrank_chi2", "logrank_p",
                            "trigger_rate_baseline", "trigger_rate_B2"], ev02)
    # ---- EV-04 determinism
    det_rows = []
    for (cell, fault, seed), g in group_by([r for r in runs if r["baseline"] in ("B2", "B3")], lambda r: (r["cell"], r["fault"], r["seed"])).items():
        hs = {r["tx_hash"] for r in g}
        det_rows.append({"cell": cell, "fault": fault, "seed": seed, "runs": len(g), "unique_tx_hashes": len(hs),
                         "identical": "yes" if len(hs) == 1 else "NO", "tx_sha256": sorted(hs)[0] if len(hs) == 1 else NA,
                         "note": "tx stream length can differ if runs ended at different frame counts (policy/hang); compare equal-length prefixes before concluding a defect"})
    by_hash = {}
    for d in det_rows:
        if d["identical"] == "yes":
            by_hash.setdefault((d["cell"], d["fault"], d["tx_sha256"]), []).append(d["seed"])
    for d in det_rows:
        d["seed_collision"] = "YES" if d["identical"] == "yes" and len(by_hash[(d["cell"], d["fault"], d["tx_sha256"])]) > 1 else "no"
    T["determinism"] = (["cell", "fault", "seed", "runs", "unique_tx_hashes", "identical", "tx_sha256", "seed_collision", "note"], det_rows)
    # ---- EV-05 oracle quality matrix: per fault, how triggered faults were detected
    oq = []
    chans = ["liveness_loss", "HEARTBEAT_LOSS", "RESET_DETECTED", "SILENT_GAP", "UNEXPECTED_REPLY", "WRONG_STATUS", "WRONG_SEQUENCE"]
    for (cell, fault, dp), g in group_by([r for r in runs if r["fault"] not in ("F0", NA)], lambda r: (r["cell"], r["fault"], r["diagpoll"])).items():
        yes = [r for r in g if r["trigger"]["status"] == "YES"]
        row = {"cell": cell, "fault": fault, "diagpoll": dp, "runs": len(g), "triggered": len(yes), "detected_any": sum(1 for r in yes if r["detected"] == 1),
               "not_detected(MISS)": sum(1 for r in yes if r["detected"] == 0), "trigger_unknown": sum(1 for r in g if r["trigger"]["status"] == "UNKNOWN")}
        for ch in chans:
            row["first_detector=" + ch] = sum(1 for r in yes if r["detected"] == 1 and _first_after(r) == ch)
        w = proportion("x", row["detected_any"], row["triggered"], "clopper_pearson95")
        row.update({"detected_fraction": w["value"], "ci_lo": w["ci_lo"], "ci_hi": w["ci_hi"]})
        oq.append(row)
    T["oracle_quality"] = (["cell", "fault", "diagpoll", "runs", "triggered", "detected_any", "not_detected(MISS)", "trigger_unknown"] +
                           ["first_detector=" + c for c in chans] + ["detected_fraction", "ci_lo", "ci_hi"], oq)
    # ---- EV-06 paired comparison across cells
    pr = []
    cellmap = {}
    for r in runs:
        cellmap.setdefault((r["cell"], r["fault"]), {})[r["seed"]] = r
    pvals = []
    for a, b in pairs:
        for fault in sorted({f for (c, f) in cellmap if c in (a, b)}):
            A, B = cellmap.get((a, fault), {}), cellmap.get((b, fault), {})
            seeds = sorted(set(A) & set(B))
            for metric, fn in (("trigger", lambda r: r["trigger"]["status"] == "YES" if r["trigger"]["status"] != "UNKNOWN" else None),
                               ("detected", lambda r: (r["detected"] == 1) if r["trigger"]["status"] == "YES" else None)):
                pairs_ok = [(fn(A[s]), fn(B[s])) for s in seeds if fn(A[s]) is not None and fn(B[s]) is not None]
                x = sum(1 for u, v in pairs_ok if u and not v)
                y = sum(1 for u, v in pairs_ok if v and not u)
                d, lo, hi = bootstrap_paired_diff_ci([int(u) for u, _ in pairs_ok], [int(v) for _, v in pairs_ok], "mean")
                pr.append({"cell_a": a, "cell_b": b, "fault": fault, "metric": metric, "pairs": len(pairs_ok), "only_a": x, "only_b": y,
                           "mcnemar_exact_p": mcnemar_exact(x, y), "diff_a_minus_b": d, "diff_lo": lo, "diff_hi": hi,
                           "diff_method": "paired bootstrap of mean difference (10000, seed %d)" % BOOTSTRAP_SEED})
                pvals.append(pr[-1])
    for row, ad in zip(pvals, holm([r["mcnemar_exact_p"] for r in pvals])):
        row["holm_adjusted_p"] = ad
    T["ev06_paired"] = (["cell_a", "cell_b", "fault", "metric", "pairs", "only_a", "only_b", "mcnemar_exact_p", "holm_adjusted_p", "diff_a_minus_b", "diff_lo", "diff_hi", "diff_method"], pr)
    # ---- reply latency (controller rx.lat_us; analyzer latency is la_decode's job)
    for cell, g in group_by(runs, lambda r: r["cell"]).items():
        xs = [x / 1000.0 for r in g for x in r["reply_lat_us"]]
        med, lo, hi = bootstrap_median_ci(xs)
        q1, q3 = quartiles(xs)
        M.stat("cell=%s" % cell, "reply_latency_ms_median(controller rx.lat_us, MATCHED, warm-up excluded)", med, len(xs),
               "bootstrap_percentile95(10000,seed=%d); IQR(%s,%s)" % (BOOTSTRAP_SEED, fmt(q1), fmt(q3)), lo, hi, "frames are pooled, not independent", [r["run_id"] for r in g])
    T["metrics"] = (Metrics.COLS, M.rows)
    return T


def _first_after(r):
    """Channel of the first oracle event at/after the trigger (recomputed from the event list)."""
    ttx = r["trigger_tx_n"]
    lo = ttx if _num(ttx) else 0
    for n, t, kind, o in r["oracle_events"]:
        if n >= lo:
            return "liveness_loss" if kind == "liveness_loss" else o
    return NA


def read_root_causes(path):
    out = {}
    if path:
        with open(path, newline="") as f:
            for row in csv.DictReader(f):
                out[row["run_id"]] = row["root_cause"]
    return out


def write_all(out, T, runs, started, manifest_path):
    os.makedirs(out, exist_ok=True)
    names = []
    for name, (cols, rows) in T.items():
        fn = {"confusion": "confusion_summary.csv"}.get(name, name + ".csv")
        write_csv(os.path.join(out, fn), cols, rows)
        names.append(fn)
    for row in T["confusion"][1]:                                    # confusion_<cell>_<fault>.csv per spec SC-5
        fn = "confusion_%s_%s.csv" % (row["cell"], row["fault"])
        write_csv(os.path.join(out, fn), ["", "event_yes", "event_no"],
                  [{"": "trigger_yes", "event_yes": row["trigger_yes_event_yes"], "event_no": row["trigger_yes_event_no_MISS"]},
                   {"": "trigger_no", "event_yes": row["trigger_no_event_yes"], "event_no": row["trigger_no_event_no"]},
                   {"": "trigger_unknown(not in table)", "event_yes": NA, "event_no": row["trigger_unknown"]}])
        names.append(fn)
    # legacy list of excluded runs
    with open(os.path.join(out, "excluded_runs.txt"), "w") as f:
        for i in T["invalid_runs"][1]:
            f.write("%s\t%s\n" % (i["run_id"], i["reasons"]))
    names.append("excluded_runs.txt")
    prov = {"analyze_py_commit": commit_id(), "tools_dirty": tree_dirty(), "manifest": os.path.basename(manifest_path),
            "manifest_sha256": sha256_file(manifest_path), "started": started, "analysed_run_ids": sorted(r["run_id"] for r in runs),
            "bootstrap_seed": BOOTSTRAP_SEED, "bootstrap_reps": BOOTSTRAP_REPS, "warmup_valid_frames": WARMUP_VALID_FRAMES,
            "km_censor_s": KM_CENSOR_S, "evidence_state": EVIDENCE_STATE}
    with open(os.path.join(out, "provenance.json"), "w") as f:
        json.dump(prov, f, indent=1, sort_keys=True)
        f.write("\n")
    names.append("provenance.json")
    with open(os.path.join(out, "output_sha256.txt"), "w") as f:
        for n in sorted(names):
            f.write("%s  %s\n" % (sha256_file(os.path.join(out, n)), n))


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--manifest", required=True, help="data/MANIFEST.csv (columns run_id or run_dir, validity, ...)")
    ap.add_argument("--raw", default=None, help="raw run folders (default: <manifest dir>/raw; a run_dir column is resolved against the manifest dir)")
    ap.add_argument("--out", default="data/processed")
    ap.add_argument("--root-causes", default=None, help="CSV run_id,root_cause supplied by a human triager (never guessed)")
    ap.add_argument("--pairs", default=",".join("%s:%s" % p for p in DEFAULT_PAIRS), help="EV-06 cell pairs, e.g. U1:S1b,U2:S3")
    ap.add_argument("--verify-only", action="store_true", help="PL-05: only verify manifest rows and sha256.txt files")
    a = ap.parse_args(argv)
    check_out_dir(a.out)
    print("analyze.py commit:", commit_id())
    check_not_simulation(a.manifest)
    if a.verify_only:
        rows = verify_manifest(a.manifest, a.raw)
        os.makedirs(a.out, exist_ok=True)
        write_csv(os.path.join(a.out, "manifest_integrity.csv"), ["run_id", "ok", "problems"], rows)
        bad = [r for r in rows if r["ok"] != "yes"]
        print("manifest rows:", len(rows), "problems:", len(bad))
        return 1 if bad else 0
    pairs = [tuple(x.split(":")) for x in a.pairs.split(",") if x]
    runs, invalid, started = load_manifest_runs(a.manifest, a.raw)
    T = compute(runs, invalid, started, pairs, read_root_causes(a.root_causes))
    write_all(a.out, T, runs, started, a.manifest)
    print("runs analysed:", len(runs), "excluded:", len(invalid), "of", started, "started")
    return 0


if __name__ == "__main__":
    sys.exit(main())
