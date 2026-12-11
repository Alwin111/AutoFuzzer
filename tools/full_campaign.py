#!/usr/bin/env python3
"""E1: full-length clean-DUT (fault 0) fuzz runs through every phase (>=30 s reaches FREEFORM). HARDWARE.
Per protocol: flash the matching Nucleo build, PREFLIGHT (skip and record BLOCKED if it fails), then N seeded fuzz runs of --dur s.
Output: reports/campaigns/<ID>/full/<proto>_results.{csv,json}, <proto>_summary.md, raw/*.jsonl. Refuses to overwrite."""
import argparse, csv, json, os, sys, time, collections
sys.path.insert(0, os.path.dirname(__file__))
import campaign as C
ROOT = C.ROOT
SEEDS = [3235840001 + 7 * i for i in range(10)]
def main():
    ap = argparse.ArgumentParser(); ap.add_argument("--protocols", default="uart,i2c"); ap.add_argument("--dur", type=int, default=65)
    ap.add_argument("--id", required=True); ap.add_argument("--port", default="/dev/ttyUSB0"); a = ap.parse_args()
    base = os.path.join(ROOT, "reports", "campaigns", a.id)
    if os.path.exists(base): sys.exit("exists: " + base)
    d = os.path.join(base, "full"); raw = os.path.join(base, "raw"); os.makedirs(d); os.makedirs(raw)
    ctl = C.Ctl(a.port)
    for proto in a.protocols.split(","):
        pl = C.PLANS[proto]; print("==", proto, flush=True)
        ok = C.flash_nucleo(proto, d); time.sleep(2.5); ctl.reset(); ctl.cmd("BOARD nucleo", .3); ctl.cmd("PROTO " + proto, .3)
        pf = ctl.cmd("PREFLIGHT " + proto, 4); pfj = next((json.loads(l.lstrip("#")) for l in pf if '"cmd":"PREFLIGHT"' in l), {})
        if not ok or not pfj.get("ok", False) and proto != "uart":
            open(os.path.join(d, proto + "_summary.md"), "w").write("# %s full-length: BLOCKED, 0 tests\n\nPreflight: `%s`\n" % (proto, pfj)); print("  BLOCKED", pfj, flush=True); continue
        res = []; runs = []
        for seed in SEEDS:
            rid = "%s_full_s%d" % (proto, seed)
            lines, done = ctl.run(pl["profile"], "fuzz", seed, a.dur)
            open(os.path.join(raw, rid + ".jsonl"), "w").write("\n".join(lines) + "\n")
            t, diag = C.tests_from(C.events(lines), proto, rid, "fuzz", seed, a.id); res += t
            ph = collections.Counter(x["phase"] for x in t); rs = collections.Counter(x["result"] for x in t)
            runs.append(dict(run=rid, seed=seed, completed=done, tests=len(t), phases=dict(ph), results=dict(rs), boots=sorted({x.get("boot") for x in diag if x.get("boot") is not None})))
            print(" ", rid, "completed" if done else "NOT COMPLETED", len(t), dict(rs), flush=True)
        cols = ["campaign", "protocol", "run", "mode", "seed", "seq", "test_class", "phase", "expect", "tx_len", "tx_hex", "rx_status", "rx_latency_us", "rx_match", "controller_outcome", "result", "detail", "t_us"]
        with open(os.path.join(d, proto + "_results.csv"), "w", newline="") as f:
            w = csv.DictWriter(f, fieldnames=cols); w.writeheader(); [w.writerow({k: r.get(k) for k in cols}) for r in res]
        json.dump(dict(campaign=a.id, protocol=proto, dur_s=a.dur, preflight=pfj, runs=runs), open(os.path.join(d, proto + "_runs.json"), "w"), indent=1)
        cnt = collections.Counter(r["result"] for r in res); ph = collections.Counter((r["phase"], r["result"]) for r in res)
        open(os.path.join(d, proto + "_summary.md"), "w").write("# %s full-length clean-DUT campaign (%s)\n\nHARDWARE, fault 0, %d runs x %d s, seeds %s.\n\nTests: %d\n\n| result | count |\n|---|---|\n%s\n| phase | result | count |\n|---|---|---|\n%s" % (
            proto, a.id, len(SEEDS), a.dur, SEEDS, len(res), "".join("| %s | %d |\n" % kv for kv in sorted(cnt.items())), "".join("| %s | %s | %d |\n" % (k[0], k[1], v) for k, v in sorted(ph.items(), key=lambda x: str(x)))))
        print("  total", len(res), dict(cnt), flush=True)
if __name__ == "__main__": main()
