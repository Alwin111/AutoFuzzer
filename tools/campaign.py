#!/usr/bin/env python3
"""AutoFuzzer automated hardware campaign driver (ESP32 controller <-> NUCLEO-F446RE target).

Everything here is a REAL hardware exchange: each test record is one frame the ESP32 transmitted and the outcome the
controller's own oracle logged for it. Nothing is simulated or generated offline. A run that cannot be completed is recorded
as such (never dropped). Reports go to reports/campaigns/<CAMPAIGN_ID>/ and an existing campaign directory is never overwritten.

Usage: tools/campaign.py [--protocols uart,spi,i2c,integration] [--port /dev/ttyUSB0] [--scale 1.0]
"""
import argparse, csv, json, os, re, subprocess, sys, time, hashlib, datetime, collections

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PIO = os.path.expanduser("~/.platformio/penv/bin/pio")
NM = None

# (run_id, mode, seed, duration_s). Seeds are fixed and recorded; "repeat_*" re-runs a seed to test reproducibility.
PLANS = {
    "uart": dict(profile="nucleo_uart_9600", proto="uart", build="uart", runs=[
        ("valid_a", "valid_only", 3235823838, 10), ("fuzz_a", "fuzz", 3235825792, 10), ("fuzz_b", "fuzz", 3235826769, 10),
        ("fuzz_c", "fuzz", 3235827746, 10), ("random_a", "random_bytes", 3235828723, 6), ("valid_b", "valid_only", 3235824815, 6),
        ("repeat_fuzz_a", "fuzz", 3235825792, 10)]),
    "spi": dict(profile="nucleo_spi", proto="spi", build="spi", runs=[
        ("valid_a", "valid_only", 3235823838, 6), ("fuzz_a", "fuzz", 3235825792, 6), ("fuzz_b", "fuzz", 3235826769, 6),
        ("fuzz_c", "fuzz", 3235827746, 6), ("random_a", "random_bytes", 3235828723, 4), ("valid_b", "valid_only", 3235824815, 4),
        ("repeat_fuzz_a", "fuzz", 3235825792, 6)]),
    "i2c": dict(profile="nucleo_i2c", proto="i2c", build="i2c", runs=[
        ("valid_a", "valid_only", 3235823838, 6), ("fuzz_a", "fuzz", 3235825792, 6), ("fuzz_b", "fuzz", 3235826769, 6),
        ("fuzz_c", "fuzz", 3235827746, 6), ("random_a", "random_bytes", 3235828723, 4), ("valid_b", "valid_only", 3235824815, 4),
        ("repeat_fuzz_a", "fuzz", 3235825792, 6)]),
}
INTEGRATION = [("uart", "int_uart_a", "fuzz", 3235830001, 6), ("spi", "int_spi_a", "fuzz", 3235830002, 3),
               ("uart", "int_uart_b", "fuzz", 3235830003, 6), ("spi", "int_spi_b", "fuzz", 3235830004, 3),
               ("uart", "int_uart_c", "valid_only", 3235830005, 3), ("spi", "int_spi_c", "valid_only", 3235830006, 2),
               ("i2c", "int_i2c_a", "fuzz", 3235830007, 6), ("i2c", "int_i2c_b", "fuzz", 3235830008, 6),
               ("uart", "int_uart_d", "fuzz", 3235830009, 6), ("spi", "int_spi_d", "fuzz", 3235830010, 3),
               ("i2c", "int_i2c_c", "valid_only", 3235830011, 3)]

# controller outcome -> user vocabulary
def classify(outcome, rx):
    st = rx.get("status") if rx else None
    if outcome == "CONFORMS":
        if rx is None: return "PASS", "conforming, no reply required"
        return ("PASS", "ACK") if st == 0 else ("REJECTED", "NAK status %s (correct rejection)" % st)
    if outcome == "EXPECTED_SILENCE": return "REJECTED", "malformed frame correctly ignored (silence expected)"
    if outcome == "SILENT_GAP": return "TIMEOUT", "no reply within the profile timeout where one was required"
    if outcome == "TRANSPORT_ERROR": return "COMMUNICATION_ERROR", "controller transport error"
    if outcome == "RESET_DETECTED": return "TARGET_RESET", "DIAG boot counter changed"
    if outcome in ("UNEXPECTED_REPLY", "WRONG_STATUS", "WRONG_SEQUENCE"): return "UNEXPECTED_RESPONSE", outcome
    if outcome == "HEARTBEAT_LOSS": return "UNCONFIRMED", "heartbeat loss; hang not confirmed (needs DIAG/replay)"
    return "UNCONFIRMED", outcome

class Ctl:
    def __init__(self, port):
        import serial
        self.s = serial.Serial(port, 115200, timeout=0.3)
        self.reset()
    def reset(self):
        self.s.dtr = False; self.s.rts = True; time.sleep(0.1); self.s.rts = False; time.sleep(3.0); self.s.reset_input_buffer()
    def cmd(self, c, wait=0.5):
        self.s.write((c + "\n").encode()); t = time.time(); out = []
        while time.time() - t < wait + 6:
            l = self.s.readline().decode(errors="replace").strip()
            if l: out.append(l)
            if l and '"cmd":"%s"' % c.split()[0] in l: break
        return out
    def hbraw(self, ms=2000):
        r = self.cmd("HBRAW %d" % ms, ms / 1000.0)
        for l in r:
            if '"cmd":"HBRAW"' in l:
                try: return json.loads(l.lstrip("#"))
                except Exception: pass
        return {}
    def run(self, profile, mode, seed, dur):
        for c in ("BOARD nucleo", "PROFILE " + profile, "MODE " + mode, "SEED %d" % seed, "DURATION %d" % dur): self.cmd(c, 0.3)
        self.s.reset_input_buffer(); self.s.write(b"START\n"); t = time.time(); lines = []; done = False
        while time.time() - t < dur + 40:
            l = self.s.readline().decode(errors="replace").strip()
            if l: lines.append(l)
            if '"ev":"run_end"' in l: done = True; break
        return lines, done

def events(lines):
    ev = []
    for l in lines:
        try: ev.append(json.loads(l.lstrip("#")))
        except Exception: pass
    return ev

def tests_from(ev, proto, run_id, mode, seed, campaign):
    tx = {}; rx = {}; oc = {}; diag = [e for e in ev if e.get("ev") == "diag"]
    for e in ev:
        if e.get("ev") == "tx": tx[e["seq"]] = e
        elif e.get("ev") == "rx": rx[e["seq"]] = e
        elif e.get("ev") == "outcome" and e.get("seq") in tx and e["seq"] not in oc: oc[e["seq"]] = e["outcome"]
    out = []
    for s in sorted(tx):
        t = tx[s]; o = oc.get(s)
        if o is None: res, why, o = "UNCONFIRMED", "no outcome logged for transmitted frame", "NONE"
        else: res, why = classify(o, rx.get(s))
        r = rx.get(s) or {}
        out.append(dict(campaign=campaign, protocol=proto, run=run_id, mode=mode, seed=seed, seq=s, test_class=t.get("cls"), phase=t.get("phase"),
                        expect=t.get("expect"), tx_len=t.get("len_tx"), tx_hex=t.get("bytes"), rx_status=r.get("status"), rx_latency_us=r.get("lat_us"),
                        rx_match=r.get("match"), controller_outcome=o, result=res, detail=why, t_us=t.get("t_us")))
    return out, diag

def sh(cmd, **k): return subprocess.run(cmd, capture_output=True, text=True, **k)

def flash_nucleo(build, logdir):
    r = sh([sys.executable, os.path.join(ROOT, "tools/build_dut.py"), "--board", "nucleo", "--if", build, "--fault", "0", "--upload"], cwd=ROOT)
    open(os.path.join(logdir, "flash_nucleo_%s.log" % build), "w").write(r.stdout + r.stderr)
    return r.returncode == 0

def swd_idcode():
    r = sh(["st-info", "--probe"]); m = re.search(r"chipid:\s+(0x[0-9a-f]+)", r.stdout)
    return m.group(1) if m else None, r.stdout.strip()

def read_parser_counters(build):
    """UART only: independent DUT-side evidence (frames accepted / timeouts / discards) read over SWD (read-only)."""
    global NM
    import glob
    NM = NM or sorted(glob.glob(os.path.expanduser("~/.platformio/packages/toolchain-gccarmnoneeabi*/bin/arm-none-eabi-nm")))[0]
    elf = os.path.join(ROOT, "firmware/dut/stm32/.pio/build/nucleo_%s/firmware.elf" % build)
    a = [l for l in sh([NM, "-n", elf]).stdout.splitlines() if "_ZL6parser" in l]
    if not a: return None
    base = int(a[0].split()[0], 16)
    r = sh(["timeout", "40", "openocd", "-f", "interface/stlink.cfg", "-c", "transport select hla_swd", "-f", "target/stm32f4x.cfg", "-c", "adapter speed 480",
            "-c", "init", "-c", "mdw 0x%x 3" % (base + 56), "-c", "shutdown"])
    m = re.search(r"0x[0-9a-f]+: ([0-9a-f]{8}) ([0-9a-f]{8}) ([0-9a-f]{8})", r.stdout + r.stderr)
    return dict(accepted=int(m.group(1), 16), timeouts=int(m.group(2), 16), discards=int(m.group(3), 16)) if m else None

def run_protocol(ctl, proto, plan, camp, outdir, rawdir, scale):
    results = []; runs = []; hb = []
    build = plan["build"]
    ok = flash_nucleo(build, outdir)
    if not ok:
        return results, [dict(run="flash", status="FLASH_FAILED")], hb, None
    time.sleep(2.5); ctl.reset()
    pre = ctl.cmd("BOARD nucleo", 0.3) and ctl.cmd("PROTO " + proto, 0.3)
    pf = ctl.cmd("PREFLIGHT " + proto, 3)
    pfj = next((json.loads(l.lstrip("#")) for l in pf if '"cmd":"PREFLIGHT"' in l), {})
    parser0 = read_parser_counters(build) if proto == "uart" else None
    for (rid, mode, seed, dur) in plan["runs"]:
        dur = max(2, int(round(dur * scale)))
        h = ctl.hbraw(1500); hb.append(dict(before_run=rid, edges=h.get("edges"), min_us=h.get("min_interval_us"), max_us=h.get("max_interval_us")))
        lines, done = ctl.run(plan["profile"], mode, seed, dur)
        open(os.path.join(rawdir, "%s_%s.jsonl" % (proto, rid)), "w").write("\n".join(lines) + "\n")
        ev = events(lines); t, diag = tests_from(ev, proto, rid, mode, seed, camp)
        end = next((e for e in ev if e.get("ev") == "run_end"), {})
        boots = sorted({d.get("boot") for d in diag})
        runs.append(dict(run=rid, mode=mode, seed=seed, duration_s=dur, completed=done, packets=len(t), verdict=end.get("verdict"), diag_boots=boots,
                         liveness_loss=sum(1 for e in ev if e.get("ev") == "liveness_loss"), raw="raw/%s_%s.jsonl" % (proto, rid)))
        results += t
    parser1 = read_parser_counters(build) if proto == "uart" else None
    # --- replays: re-run (same seed) every run that contained a non-PASS/REJECTED result, once, and compare per-seq results
    replays = []
    bad_runs = []
    for r in runs:
        if any(x["run"] == r["run"] and x["result"] not in ("PASS", "REJECTED") for x in results) and not r["run"].startswith("replay_"): bad_runs.append(r)
    for r in bad_runs[:4]:
        lines, done = ctl.run(plan["profile"], r["mode"], r["seed"], r["duration_s"])
        open(os.path.join(rawdir, "%s_replay_%s.jsonl" % (proto, r["run"])), "w").write("\n".join(lines) + "\n")
        t2, _ = tests_from(events(lines), proto, "replay_" + r["run"], r["mode"], r["seed"], camp)
        a = {x["seq"]: x for x in results if x["run"] == r["run"]}; b = {x["seq"]: x for x in t2}
        fails = [s for s in a if a[s]["result"] not in ("PASS", "REJECTED")]
        same_frame = sum(1 for s in fails if s in b and b[s]["tx_hex"] == a[s]["tx_hex"])
        repro = sum(1 for s in fails if s in b and b[s]["tx_hex"] == a[s]["tx_hex"] and b[s]["result"] == a[s]["result"])
        replays.append(dict(run=r["run"], seed=r["seed"], failures=len(fails), same_frame_resent=same_frame, reproduced_same_result=repro, replay_tests=t2,
                            replay_raw="raw/%s_replay_%s.jsonl" % (proto, r["run"])))
    return results, runs, hb, dict(preflight=pfj, parser_before=parser0, parser_after=parser1, replays=replays)

def write_reports(proto, results, runs, hb, extra, d, camp):
    os.makedirs(d, exist_ok=True)
    cols = ["campaign", "protocol", "run", "mode", "seed", "seq", "test_class", "phase", "expect", "tx_len", "tx_hex", "rx_status", "rx_latency_us", "rx_match",
            "controller_outcome", "result", "detail", "t_us"]
    with open(os.path.join(d, "%s_results.csv" % proto), "w", newline="") as f:
        w = csv.DictWriter(f, fieldnames=cols); w.writeheader(); [w.writerow({k: r.get(k) for k in cols}) for r in results]
    cnt = collections.Counter(r["result"] for r in results)
    json.dump(dict(campaign=camp, protocol=proto, evidence="HARDWARE (ESP32 controller <-> NUCLEO-F446RE), real exchanges", totals=dict(cnt), n=len(results),
                   runs=runs, heartbeat_checks=hb, extra={k: v for k, v in (extra or {}).items() if k != "replays"}, results=results),
              open(os.path.join(d, "%s_results.json" % proto), "w"), indent=1)
    fails = [r for r in results if r["result"] not in ("PASS", "REJECTED")]
    with open(os.path.join(d, "%s_failures.md" % proto), "w") as f:
        f.write("# %s failures (%s)\n\n%d of %d tests were neither PASS nor REJECTED. Every one is listed; none removed.\n\n" % (proto.upper(), camp, len(fails), len(results)))
        by = collections.Counter((r["test_class"], r["result"]) for r in fails)
        f.write("| frame class | result | count |\n|---|---|---|\n" + "".join("| %s | %s | %d |\n" % (k[0], k[1], v) for k, v in sorted(by.items())) + "\n")
        for r in fails[:200]: f.write("- run `%s` seq %s class %s expect %s -> **%s** (%s) tx=`%s`\n" % (r["run"], r["seq"], r["test_class"], r["expect"], r["result"], r["detail"], r["tx_hex"]))
        if len(fails) > 200: f.write("\n...%d more in %s_results.csv\n" % (len(fails) - 200, proto))
    with open(os.path.join(d, "%s_replays.md" % proto), "w") as f:
        f.write("# %s replays (%s)\n\nReplay = re-run the same seed (deterministic PRNG, so the same frames are re-sent) and compare per-sequence results.\n\n" % (proto.upper(), camp))
        rp = (extra or {}).get("replays", [])
        if not rp: f.write("No failing runs, so nothing was replayed.\n")
        for r in rp:
            f.write("- run `%s` seed %s: %d failures; same frame re-sent for %d; same result reproduced for **%d** (%s).\n" % (
                r["run"], r["seed"], r["failures"], r["same_frame_resent"], r["reproduced_same_result"],
                "reproducible" if r["failures"] and r["reproduced_same_result"] == r["failures"] else ("intermittent/not reproduced" if r["failures"] else "n/a")))
        rr = [x for x in runs if x["run"].startswith("repeat_")]
        for x in rr:
            base = x["run"].replace("repeat_", "")
            a = {r["seq"]: r["result"] for r in results if r["run"] == base}; b = {r["seq"]: r["result"] for r in results if r["run"] == x["run"]}
            common = [s for s in a if s in b]; same = sum(1 for s in common if a[s] == b[s])
            f.write("\nReproducibility (same seed run twice, `%s` vs `%s`): %d/%d sequence results identical.\n" % (base, x["run"], same, len(common)))
    pc = (extra or {}).get("parser_before"), (extra or {}).get("parser_after")
    with open(os.path.join(d, "%s_summary.md" % proto), "w") as f:
        f.write("# %s summary (%s)\n\nEvidence: **HARDWARE** - real exchanges between the ESP32 controller and the NUCLEO-F446RE target, not a simulation.\n\n" % (proto.upper(), camp))
        f.write("Tests executed: **%d** over %d runs.\n\n| result | count |\n|---|---|\n" % (len(results), len(runs)) + "".join("| %s | %d |\n" % (k, v) for k, v in sorted(cnt.items())) + "\n")
        f.write("| run | mode | seed | dur s | completed | tests | verdict | DUT boots seen | liveness losses |\n|---|---|---|---|---|---|---|---|---|\n")
        for r in runs:
            if "mode" in r: f.write("| %s | %s | %s | %s | %s | %s | %s | %s | %s |\n" % (r["run"], r["mode"], r["seed"], r["duration_s"], r["completed"], r["packets"], r["verdict"], r["diag_boots"], r["liveness_loss"]))
        f.write("\nPreflight: `%s`\n\nHeartbeat before each run (ESP32 GPIO26, edges in 1.5 s): %s\n" % (json.dumps((extra or {}).get("preflight")), [(h["before_run"], h["edges"]) for h in hb]))
        if pc[0] and pc[1]:
            acc = pc[1]["accepted"] - pc[0]["accepted"]
            f.write("\nIndependent DUT-side check (read over SWD, not from the controller): Nucleo parser accepted **%d** frames, timeouts +%d, discards +%d during the campaign.\n" % (acc, pc[1]["timeouts"] - pc[0]["timeouts"], pc[1]["discards"] - pc[0]["discards"]))
    return cnt

def main():
    ap = argparse.ArgumentParser(); ap.add_argument("--protocols", default="uart,spi,i2c,integration"); ap.add_argument("--port", default="/dev/ttyUSB0")
    ap.add_argument("--scale", type=float, default=1.0); ap.add_argument("--id", default=None); a = ap.parse_args()
    camp = a.id or "CAMP-" + datetime.datetime.utcnow().strftime("%Y%m%dT%H%M%SZ")
    base = os.path.join(ROOT, "reports", "campaigns", camp)
    if os.path.exists(base): sys.exit("campaign dir exists, refusing to overwrite: " + base)
    rawdir = os.path.join(base, "raw"); os.makedirs(rawdir)
    git = sh(["git", "rev-parse", "--short", "HEAD"], cwd=ROOT).stdout.strip() or "no-git"
    chip, probe = swd_idcode()
    meta = dict(campaign=camp, utc=datetime.datetime.utcnow().isoformat() + "Z", host_git=git, swd_chipid=chip, esp32_port=a.port, scale=a.scale,
                precondition_note="Automated gate: SWD chip id read; wire continuity WIRE-01; heartbeat edges; per-protocol PREFLIGHT. No human photos/DMM record (user instruction: fully automated; see decision log).")
    json.dump(meta, open(os.path.join(base, "campaign_meta.json"), "w"), indent=1)
    ctl = Ctl(a.port); allres = {}; allruns = {}
    for proto in [p for p in a.protocols.split(",") if p in PLANS]:
        d = os.path.join(base, proto); os.makedirs(d, exist_ok=True)
        print("== %s" % proto, flush=True)
        if proto == "i2c":
            # I2C: run the gate first; only proceed if the bus is electrically usable (never fabricate a result)
            flash_nucleo("i2c", d); time.sleep(2.5); ctl.reset(); ctl.cmd("BOARD nucleo", .3); ctl.cmd("PROTO i2c", .3)
            pf = ctl.cmd("PREFLIGHT i2c", 4); pfj = next((json.loads(l.lstrip("#")) for l in pf if '"cmd":"PREFLIGHT"' in l), {})
            if not pfj.get("ok"):
                os.makedirs(d, exist_ok=True)
                open(os.path.join(d, "i2c_summary.md"), "w").write("# I2C summary (%s)\n\n**BLOCKED BY HARDWARE - 0 tests executed.**\n\nPreflight: `%s`\n\nThe I2C preflight (DIAG write/read to address 0x10) failed, so no I2C test was run and none is claimed. See reports/debugging/issues_found.md for the bus evidence (SCL held low).\n" % (camp, json.dumps(pfj)))
                for n in ("results.csv", "results.json", "failures.md", "replays.md"): open(os.path.join(d, "i2c_" + n), "w").write("" if n.endswith("csv") else ("{}" if n.endswith("json") else "No I2C tests executed (blocked by hardware).\n"))
                allres["i2c"] = []; allruns["i2c"] = [dict(run="preflight", status="BLOCKED_BY_HARDWARE", preflight=pfj)]
                continue
        res, runs, hb, extra = run_protocol(ctl, proto, PLANS[proto], camp, d, rawdir, a.scale)
        write_reports(proto, res, runs, hb, extra, d, camp); allres[proto] = res; allruns[proto] = runs
        print("   %s: %d tests %s" % (proto, len(res), dict(collections.Counter(r["result"] for r in res))), flush=True)
    if "integration" in a.protocols.split(","):
        d = os.path.join(base, "integration"); os.makedirs(d, exist_ok=True); res = []; runs = []
        print("== integration (combined firmware nucleo_all)", flush=True)
        if flash_nucleo("all", d):
            time.sleep(2.5); ctl.reset()
            for (proto, rid, mode, seed, dur) in INTEGRATION:
                dur = max(2, int(round(dur * a.scale))); pl = PLANS[proto]
                ctl.cmd("BOARD nucleo", .3); ctl.cmd("PROTO " + proto, .3)
                lines, done = ctl.run(pl["profile"], mode, seed, dur)
                open(os.path.join(rawdir, "integration_%s.jsonl" % rid), "w").write("\n".join(lines) + "\n")
                t, diag = tests_from(events(lines), "integration/" + proto, rid, mode, seed, camp); res += t
                runs.append(dict(run=rid, protocol=proto, mode=mode, seed=seed, completed=done, packets=len(t), diag_boots=sorted({x.get("boot") for x in diag})))
        cnt = collections.Counter(r["result"] for r in res)
        cols = ["campaign", "protocol", "run", "mode", "seed", "seq", "test_class", "expect", "tx_len", "tx_hex", "rx_status", "rx_latency_us", "controller_outcome", "result", "detail"]
        with open(os.path.join(d, "integration_results.csv"), "w", newline="") as f:
            w = csv.DictWriter(f, fieldnames=cols); w.writeheader(); [w.writerow({k: r.get(k) for k in cols}) for r in res]
        json.dump(dict(campaign=camp, totals=dict(cnt), runs=runs, results=res), open(os.path.join(d, "integration_results.json"), "w"), indent=1)
        open(os.path.join(d, "integration_summary.md"), "w").write("# Integration summary (%s)\n\nCombined firmware (`nucleo_all`: UART+SPI+I2C all resident) driven alternately over UART, SPI and I2C. **HARDWARE**.\n\nTests: **%d**\n\n| result | count |\n|---|---|\n%s\n| run | protocol | mode | seed | completed | tests | DUT boots |\n|---|---|---|---|---|---|---|\n%s" % (
            camp, len(res), "".join("| %s | %d |\n" % kv for kv in sorted(cnt.items())), "".join("| %s | %s | %s | %s | %s | %s | %s |\n" % (r["run"], r["protocol"], r["mode"], r["seed"], r["completed"], r["packets"], r["diag_boots"]) for r in runs)))
        allres["integration"] = res; allruns["integration"] = runs
        print("   integration: %d tests %s" % (len(res), dict(cnt)), flush=True)
    # ---- final roll-up
    fd = os.path.join(base, "final"); os.makedirs(fd, exist_ok=True)
    flat = [r for p in allres.values() for r in p]
    cols = ["campaign", "protocol", "run", "mode", "seed", "seq", "test_class", "expect", "tx_len", "tx_hex", "rx_status", "rx_latency_us", "controller_outcome", "result", "detail"]
    with open(os.path.join(fd, "complete_campaign_results.csv"), "w", newline="") as f:
        w = csv.DictWriter(f, fieldnames=cols); w.writeheader(); [w.writerow({k: r.get(k) for k in cols}) for r in flat]
    tot = collections.Counter(r["result"] for r in flat)
    json.dump(dict(meta=meta, total=len(flat), totals=dict(tot), per_protocol={p: dict(collections.Counter(r["result"] for r in v)) for p, v in allres.items()},
                   runs=allruns), open(os.path.join(fd, "complete_campaign_results.json"), "w"), indent=1)
    print("TOTAL %d %s" % (len(flat), dict(tot))); print("reports:", base)

if __name__ == "__main__":
    main()
