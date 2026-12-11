#!/usr/bin/env python3
"""Seeded-fault detection campaign (HARDWARE). For each protocol x fault F1..F5: flash the Nucleo DUT with that seeded fault
(DUT_WDT=1 so a hang ends in an IWDG reset), run a seeded fuzz run through the ESP32 controller, and record what the
controller reported (liveness_loss / recovery / outcome events) next to the DUT's own DIAG fault_count/fault_seq.
Nothing is classified beyond what the events say. Output: reports/campaigns/<ID>/faults/."""
import argparse, json, os, sys, time, datetime, collections
sys.path.insert(0, os.path.dirname(__file__))
import campaign as C
ROOT = C.ROOT
FAULTS = {1: "overlength frame -> hang (no NAK)", 2: "bad-CRC frame -> 2 s stall", 3: "truncated frame (inter-byte timeout) -> hang",
          4: "DATA len>=16 with payload[0]==0x7E -> hang", 5: "max-length DATA with payload[0]==0xFF -> reset"}
def flash(proto, fault, logdir):
    env = dict(os.environ); env["PLATFORMIO_BUILD_FLAGS"] = "-DDUT_WDT=1"
    r = C.subprocess.run([sys.executable, os.path.join(ROOT, "tools/build_dut.py"), "--board", "nucleo", "--if", proto, "--fault", str(fault), "--upload"],
                         cwd=ROOT, env=env, capture_output=True, text=True)
    open(os.path.join(logdir, "flash_%s_F%d.log" % (proto, fault)), "w").write(r.stdout + r.stderr); return r.returncode == 0
def main():
    ap = argparse.ArgumentParser(); ap.add_argument("--protocols", default="uart,i2c"); ap.add_argument("--faults", default="1,2,3,4,5")
    ap.add_argument("--seeds", default="3235825792,3235826769"); ap.add_argument("--dur", type=int, default=10); ap.add_argument("--id", required=True)
    ap.add_argument("--port", default="/dev/ttyUSB0"); a = ap.parse_args()
    base = os.path.join(ROOT, "reports", "campaigns", a.id)
    if os.path.exists(base): sys.exit("exists: " + base)
    d = os.path.join(base, "faults"); raw = os.path.join(base, "raw"); os.makedirs(d); os.makedirs(raw)
    ctl = C.Ctl(a.port); summary = []
    for proto in a.protocols.split(","):
        pl = C.PLANS[proto]
        for f in [int(x) for x in a.faults.split(",")]:
            ok = flash(proto, f, d); time.sleep(3); ctl.reset()
            for seed in [int(x) for x in a.seeds.split(",")]:
                rid = "%s_F%d_s%d" % (proto, f, seed)
                if not ok: summary.append(dict(run=rid, proto=proto, fault=f, seed=seed, flashed=False)); continue
                lines, done = ctl.run(pl["profile"], "fuzz", seed, a.dur)
                open(os.path.join(raw, rid + ".jsonl"), "w").write("\n".join(lines) + "\n")
                ev = C.events(lines); cnt = collections.Counter(e.get("ev") for e in ev)
                oc = collections.Counter(e.get("outcome") for e in ev if e.get("ev") == "outcome")
                diag = [e for e in ev if e.get("ev") == "diag"]; end = [e for e in ev if e.get("ev") == "run_end"]
                ll = [e for e in ev if e.get("ev") == "liveness_loss"]; rc = [e for e in ev if e.get("ev") == "recovery"]
                summary.append(dict(run=rid, proto=proto, fault=f, fault_desc=FAULTS[f], seed=seed, flashed=True, completed=done, events=dict(cnt),
                    outcomes=dict(oc), liveness_loss=ll[:3], recovery=rc[:3], diag_last=diag[-1] if diag else None, run_end=end[-1] if end else None))
                print(rid, "completed" if done else "NOT COMPLETED", dict(oc), "loss=%d recov=%d" % (len(ll), len(rc)), flush=True)
                ctl.reset()
    json.dump(summary, open(os.path.join(d, "fault_results.json"), "w"), indent=1)
if __name__ == "__main__": main()
