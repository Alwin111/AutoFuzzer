#!/usr/bin/env python3
"""Figures from data/processed ONLY (spec 9.5, analysis_plan section 8).

Inputs are the CSV files written by tools/analyze.py (metrics.csv, km_curves.csv, latency.csv, conformance_by_class.csv, provenance.json).
It never reads data/raw, MANIFEST.csv, results/simulation or any other source, and it draws nothing it was not given: a figure whose
input table has no usable rows is skipped with a message (no placeholder, no invented numbers). Each figure is listed in
figures_index.csv with the sha256 of its source CSV and the analysis commit from provenance.json.

Figures: detection_sensitivity.png (bars + Clopper-Pearson intervals), km_trigger.png (Kaplan-Meier), latency_hist.png,
conformance_heatmap.png. Exit 0 when at least one figure was written, 1 when none could be drawn, 2 on refusal.
Evidence state: HOST_TESTED with synthetic processed tables (tests/host).
"""
from __future__ import annotations

import argparse
import csv
import hashlib
import json
import os
import sys

NA = "NA"
SIM = "simulation"


def refuse(msg):
    raise SystemExit("make_figures: refusing: %s" % msg)


def check_in_dir(d):
    parts = os.path.normpath(os.path.abspath(d)).split(os.sep)
    if os.path.basename(os.path.normpath(d)) != "processed" or SIM in [x.lower() for x in parts]:
        refuse("input must be a data/processed directory (not raw data, not simulation): %s" % d)
    if not os.path.isfile(os.path.join(d, "provenance.json")):
        refuse("no provenance.json in %s - run tools/analyze.py first" % d)


def rows(path):
    if not os.path.isfile(path):
        return []
    with open(path, newline="") as f:
        return list(csv.DictReader(f))


def fnum(x):
    try:
        return float(x)
    except (TypeError, ValueError):
        return None


def sha(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        h.update(f.read())
    return h.hexdigest()


def fig_detection(proc, out, plt):
    r = [x for x in rows(os.path.join(proc, "metrics.csv")) if x["metric"] == "detection_sensitivity"]
    r = [x for x in r if fnum(x["value"]) is not None and fnum(x["ci_lo"]) is not None]
    if not r:
        return None
    fig, ax = plt.subplots(figsize=(max(5, 0.7 * len(r) + 2), 4))
    v = [fnum(x["value"]) for x in r]
    lo = [v[i] - fnum(x["ci_lo"]) for i, x in enumerate(r)]
    hi = [fnum(x["ci_hi"]) - v[i] for i, x in enumerate(r)]
    ax.bar(range(len(r)), v, color="#4477aa", yerr=[lo, hi], capsize=3)
    ax.set_xticks(range(len(r)))
    ax.set_xticklabels([x["scope"].replace("cell=", "").replace(",fault=", "\n") for x in r], fontsize=7)
    ax.set_ylim(0, 1.05)
    ax.set_ylabel("detected / triggered (95% Clopper-Pearson)")
    for i, x in enumerate(r):
        ax.text(i, 0.02, "%s/%s" % (x["numerator"], x["denominator"]), ha="center", fontsize=7, color="white")
    ax.set_title("Detection sensitivity per cell x fault (synthetic faults)")
    fn = os.path.join(out, "detection_sensitivity.png")
    fig.tight_layout(); fig.savefig(fn, dpi=150); plt.close(fig)
    return fn, "metrics.csv"


def fig_km(proc, out, plt):
    r = rows(os.path.join(proc, "km_curves.csv"))
    groups = {}
    for x in r:
        if fnum(x["time_s"]) is not None and fnum(x["survival"]) is not None:
            groups.setdefault(x["group"], []).append((fnum(x["time_s"]), fnum(x["survival"])))
    if not groups:
        return None
    fig, ax = plt.subplots(figsize=(6, 4))
    for g, pts in sorted(groups.items()):
        ax.step([0] + [t for t, _ in pts], [1] + [s for _, s in pts], where="post", label=g.replace("cell=", ""))
    ax.set_xlabel("time to first trigger (s), censored at <= 60 s")
    ax.set_ylabel("S(t) = P(no trigger yet)")
    ax.set_ylim(0, 1.02)
    ax.legend(fontsize=6)
    ax.set_title("Kaplan-Meier, time to first trigger")
    fn = os.path.join(out, "km_trigger.png")
    fig.tight_layout(); fig.savefig(fn, dpi=150); plt.close(fig)
    return fn, "km_curves.csv"


def fig_latency(proc, out, plt):
    xs = [fnum(x["latency_ms"]) for x in rows(os.path.join(proc, "latency.csv"))]
    xs = [x for x in xs if x is not None]
    if not xs:
        return None
    fig, ax = plt.subplots(figsize=(6, 4))
    ax.hist(xs, bins=min(30, max(5, len(xs) // 2)), color="#4477aa")
    ax.set_xlabel("detection latency (ms), controller t_us clock")
    ax.set_ylabel("triggered runs (n=%d)" % len(xs))
    ax.set_title("Detection latency")
    fn = os.path.join(out, "latency_hist.png")
    fig.tight_layout(); fig.savefig(fn, dpi=150); plt.close(fig)
    return fn, "latency.csv"


def fig_heat(proc, out, plt):
    r = [x for x in rows(os.path.join(proc, "conformance_by_class.csv")) if fnum(x["conformance"]) is not None]
    if not r:
        return None
    cells = sorted({x["cell"] for x in r})
    cls = sorted({x["cls"] for x in r})
    m = [[float("nan")] * len(cls) for _ in cells]
    for x in r:
        m[cells.index(x["cell"])][cls.index(x["cls"])] = fnum(x["conformance"])
    fig, ax = plt.subplots(figsize=(1 + 0.8 * len(cls), 1.5 + 0.5 * len(cells)))
    im = ax.imshow(m, vmin=0, vmax=1, cmap="viridis", aspect="auto")
    ax.set_xticks(range(len(cls))); ax.set_xticklabels(cls, rotation=45, ha="right", fontsize=7)
    ax.set_yticks(range(len(cells))); ax.set_yticklabels(cells)
    fig.colorbar(im, label="reply conformance (required-response frames)")
    ax.set_title("Conformance per class, F0 (blank = no required responses)")
    fn = os.path.join(out, "conformance_heatmap.png")
    fig.tight_layout(); fig.savefig(fn, dpi=150); plt.close(fig)
    return fn, "conformance_by_class.csv"


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--processed", default="data/processed")
    ap.add_argument("--out", default="results/figures")
    a = ap.parse_args(argv)
    check_in_dir(a.processed)
    if SIM in [x.lower() for x in os.path.normpath(os.path.abspath(a.out)).split(os.sep)]:
        refuse("figures from real analysis must not be written under simulation: %s" % a.out)
    import matplotlib
    matplotlib.use("Agg")
    import matplotlib.pyplot as plt
    prov = json.load(open(os.path.join(a.processed, "provenance.json")))
    os.makedirs(a.out, exist_ok=True)
    idx = []
    for f in (fig_detection, fig_km, fig_latency, fig_heat):
        res = f(a.processed, a.out, plt)
        if res is None:
            print("skipped %s: no usable rows in its input table" % f.__name__)
            continue
        fn, src = res
        idx.append({"figure": os.path.basename(fn), "source_csv": src, "source_sha256": sha(os.path.join(a.processed, src)), "analysis_commit": prov.get("analyze_py_commit", "UNKNOWN")})
        print("wrote", fn)
    with open(os.path.join(a.out, "figures_index.csv"), "w", newline="") as f:
        w = csv.DictWriter(f, fieldnames=["figure", "source_csv", "source_sha256", "analysis_commit"], lineterminator="\n")
        w.writeheader(); w.writerows(idx)
    return 0 if idx else 1


if __name__ == "__main__":
    sys.exit(main())
