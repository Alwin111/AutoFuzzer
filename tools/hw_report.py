#!/usr/bin/env python3
"""Hardware-validation report generator (deliverables A-F) from STORED data only.

Reads results/hardware_validation/ (or --sim: results/simulation/hwval/): the newest per-protocol summary JSON, the newest
test_environment_*.json and the newest human confirmation record. Nothing is recomputed from the controller, nothing is invented:
a section without stored data prints `NOT TESTED`. SIM data is bannered and never shown with a hardware status.

Deliverables (the lead's A-F letters were not available to the author; this mapping is an ASSUMPTION - see docs/decision_log.md DL-HWV01):
  A test environment and wiring record     B electrical preflight (DMM readings, gate)   C software-observable checks
  D per-protocol test results              E failures, anomalies, firmware CLI gaps      F final per-protocol status and evidence levels
"""
from __future__ import annotations

import argparse
import json
import os
import sys

TOOLS = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(TOOLS)
sys.path.insert(0, TOOLS)
import hw_validate as hv  # noqa: E402

NT = "NOT TESTED"


def _latest(directory, prefix, suffix=".json"):
    if not os.path.isdir(directory):
        return None
    c = sorted(f for f in os.listdir(directory) if f.startswith(prefix) and f.endswith(suffix))
    return os.path.join(directory, c[-1]) if c else None


def _load(p):
    try:
        with open(p) as f:
            return json.load(f)
    except (OSError, ValueError, TypeError):
        return None


def load_store(base):
    st = {"base": base, "summaries": {}, "summary_files": {}, "env": None, "record": None, "record_file": None}
    for p in hv.PROTOCOLS:
        f = _latest(os.path.join(base, p, "summaries"), "", "_summary.json")
        if f:
            st["summaries"][p], st["summary_files"][p] = _load(f), f
    f = _latest(os.path.join(base, "combined"), "test_environment_")
    st["env"] = _load(f) if f else None
    f = _latest(os.path.join(base, hv.CONFIRM_DIR_NAME), "HWC-")
    if f:
        st["record"], st["record_file"] = _load(f), f
    return st


def store_target(st):
    """Target of the stored data: summaries first, then the record, then the environment. Data without a target field predates the
    Nucleo switch and is Uno data. None when the store is empty."""
    for s in list(st["summaries"].values()) + [st["record"], st["env"]]:
        if s:
            return s.get("target") or "uno"
    return None


def _tbl(head, rows):
    out = ["| " + " | ".join(head) + " |", "|" + "|".join("---" for _ in head) + "|"]
    out += ["| " + " | ".join(str(c).replace("|", "/").replace("\n", " ") for c in r) + " |" for r in rows]
    return out


def section_a(st):
    L = ["## A. Test environment and wiring record", ""]
    e, r = st["env"], st["record"]
    if not e and not r and not st["summaries"]:
        return L + [NT, ""]
    tg = store_target(st)
    L += ["target: **%s** (`--target %s`)" % (hv.TARGET_IDENTITY[tg], tg), ""]
    if not e and not r:
        return L + [""]
    if e:
        L += _tbl(["item", "value"], [
            ["git hash", e.get("git_hash")], ["tools dirty", e.get("tools_dirty")], ["python / platform", "%s / %s" % (e.get("python"), e.get("platform"))],
            ["libraries", json.dumps(e.get("libs"))], ["controller VERSION reply", json.dumps(e.get("controller_version_reply"))],
            ["controller image hash", e.get("flashed_controller_image")],
            ["Uno image", e.get("flashed_uno_image")], ["Nucleo image", e.get("flashed_nucleo_image", "UNKNOWN (older environment record)")],
            ["ESP32 controller source tree sha256", (e.get("firmware_sources", {}).get("esp32_controller_src") or {}).get("sha256")],
            ["Uno DUT source tree sha256", (e.get("firmware_sources", {}).get("uno_dut_src") or {}).get("sha256")],
            ["Nucleo DUT source tree sha256", (e.get("firmware_sources", {}).get("nucleo_dut_src") or {}).get("sha256", NT)],
            ["tool hashes", json.dumps(e.get("tool_hashes"))], ["environment recorded (UTC)", e.get("utc")], ["note", e.get("note")]])
    else:
        L.append("test_environment: " + NT)
    L.append("")
    if r:
        ph = r.get("photo") or {}
        L += _tbl(["wiring / confirmation record", "value"], [
            ["record id", r.get("record_id")], ["file", os.path.relpath(st["record_file"], st["base"])], ["operator (typed)", r.get("operator")],
            ["wiring_rev", r.get("wiring_rev")], ["DMM", r.get("dmm_model")], ["photo", "%s (found=%s sha256=%s)" % (ph.get("filename"), ph.get("found"), ph.get("sha256"))],
            ["recorded (UTC)", r.get("utc")], ["record target", r.get("target") or "uno (legacy record without target field)"],
            ["identity photo (sticker / MCU marking)", ("%s (found=%s sha256=%s)" % tuple((r.get("identity_photo") or {}).get(k) for k in ("filename", "found", "sha256")))
             if r.get("target") == "nucleo" else "n/a"],
            ["MCU marking (typed; identity stays UNVERIFIED until U-06 closes)", r.get("mcu_marking", "n/a")], ["integrity (sha256 re-checked now)", "OK" if hv.record_integrity(r) else "MISMATCH"]])
    else:
        L.append("confirmation record: " + NT)
    return L + [""]


def section_b(st):
    L = ["## B. Electrical preflight (human DMM readings; the tool measures nothing)", ""]
    r = st["record"]
    if not r:
        return L + [NT, ""]
    rl, gr = r.get("rails") or {}, r.get("grounds") or {}
    tg = r.get("target") or "uno"
    rows0 = [["grounds common (ohm, unpowered)", gr.get("continuity_ohm"), "<= %.1f" % hv.GROUND_MAX_OHM]]
    if tg == "nucleo":
        jp, i2, sp = r.get("jumpers") or {}, r.get("i2c") or {}, r.get("spi") or {}
        rows0 += [
            ["Nucleo 3V3 <-> ESP32 3V3 (ohm, unpowered)", rl.get("resistance_n3v3_e3v3_ohm"), "OL or >= 100 kOhm"],
            ["Nucleo 5V <-> ESP32 3V3 (ohm, unpowered)", rl.get("resistance_n5v_e3v3_ohm"), "OL or >= 100 kOhm"],
            ["Nucleo 5V rail (V)", rl.get("nucleo_5v_v"), "4.5-5.5 (advisory); >= 1 V from ESP32 3V3"],
            ["Nucleo 3V3 rail (V)", rl.get("nucleo_3v3_v"), "%.1f-%.1f" % (hv.NUC_RAIL_MIN_V, hv.NUC_RAIL_MAX_V)],
            ["Nucleo IOREF (V)", rl.get("ioref_v"), "%.1f-%.1f" % (hv.NUC_RAIL_MIN_V, hv.NUC_RAIL_MAX_V)],
            ["ESP32 3V3 with only the Nucleo powered (V)", rl.get("esp_3v3_backfeed_v"), "<= %.1f" % hv.NUC_BACKFEED_MAX_V],
            ["ESP32 3V3 rail (V)", rl.get("esp_3v3_v"), "%.1f-%.1f" % (hv.MIN_3V3, hv.MAX_3V3)],
            ["ST-LINK jumper CN2 (typed)", jp.get("cn2", NT), "ON/OFF recorded (OFF is advisory)"], ["JP5 (typed)", jp.get("jp5", NT), hv.JP5_OK],
            ["I2C SDA / SCL pull-up to 3V3 (ohm)", "%s / %s" % (i2.get("sda_pullup_ohm", NT), i2.get("scl_pullup_ohm", NT)), "2-5 kOhm; < 1.5 kOhm = STOP (NC-06)"],
            ["I2C SDA / SCL idle (V)", "%s / %s" % (i2.get("sda_idle_v", NT), i2.get("scl_idle_v", NT)), ">= %.1f" % hv.I2C_IDLE_MIN_V],
            ["I2C wiring-swap confirmation (typed)", i2.get("swap_confirmation_typed", NT), "'%s'" % hv.I2C_SWAP_TOKEN],
            ["MISO 10 kOhm pull-up (typed)", sp.get("miso_pullup", NT), "FITTED_10K"]]
    else:
        rows0 += [["Uno 5V <-> ESP32 3V3 (ohm, unpowered)", rl.get("resistance_5v_3v3_ohm"), "OL or >= 100 kOhm"],
                  ["Uno 5V rail (V)", rl.get("uno_5v_v"), "4.5-5.5 (advisory)"], ["ESP32 3V3 rail (V)", rl.get("esp_3v3_v"), "3.0-3.6"]]
    L += _tbl(["item", "recorded", "limit"], rows0)
    L.append("")
    rows = []
    for l in hv.lines_for(tg):
        m = (r.get("lines") or {}).get(l["id"])
        if m is None:
            rows.append([l["id"], l["what"], NT, NT, NT, ""])
            continue
        gate_line = {}
        for p in hv.PROTOCOLS:
            if p in l["protocols"]:
                gate_line = hv.evaluate_electrical(r, p, max_age_h=1e9, target=tg)["lines"].get(l["id"], {})
                break
        lim = ("max_v <= %.1f V at ESP32 pin, high_v >= %.1f V" % (hv.MAX_VOLT_INTO_ESP32, hv.MIN_HIGH_INTO_ESP32)) if l["dir"] != "esp_to_uno" else ("high_v >= %.1f x %s VCC" % (hv.UNO_VIH_FRACTION if tg == "uno" else hv.NUC_VIH_FRACTION, hv.peer_name(tg)))
        rows.append([l["id"], l["what"], "UNKNOWN" if m.get("max_v") is None else m["max_v"], "UNKNOWN" if m.get("high_v") is None else m["high_v"],
                     gate_line.get("state", "?") + (" (" + gate_line["detail"] + ")" if gate_line.get("detail") else ""), lim + ("; GATES transmission" if l["safety"] else "")])
    L += _tbl(["line", "what", "max_v", "high_v", "evaluation", "limit"], rows)
    L.append("")
    for p in hv.PROTOCOLS:
        s = st["summaries"].get(p)
        if s:
            g = s["gate"]
            L.append("- %s gate at run time: **%s**%s" % (p.upper(), "OPEN" if g["allowed"] else "CLOSED", "" if g["allowed"] else " - " + "; ".join(g["reasons"])))
        else:
            L.append("- %s gate at run time: %s" % (p.upper(), NT))
    return L + [""]


def section_c(st):
    L = ["## C. Software-observable checks (NOT electrical verification)", ""]
    if not st["summaries"]:
        return L + [NT, ""]
    for p in hv.PROTOCOLS:
        s = st["summaries"].get(p)
        L.append("### %s" % p.upper())
        if not s:
            L += [NT, ""]
            continue
        L += _tbl(["check", "result", "detail"], [[c["id"], c["result"], c["detail"]] for c in s["software_checks"]])
        L.append("")
    return L


def section_d(st):
    L = ["## D. Per-protocol test results (controller oracle -> result classes)", ""]
    if not st["summaries"]:
        return L + [NT, ""]
    for p in hv.PROTOCOLS:
        s = st["summaries"].get(p)
        L.append("### %s" % p.upper())
        if not s:
            L += [NT, ""]
            continue
        if not s["run_ids"]:
            L += ["No test frame was transmitted for this protocol (see F). " + NT, ""]
            continue
        L.append("raw run IDs: " + ", ".join("`%s`" % x for x in s["run_ids"]))
        L.append("")
        L += _tbl(["run", "plan id", "valid", "verdict", "frames", "invalid reasons"],
                  [[x["run_id"], x["plan_run"], x["valid"], x["verdict"], x["n_tx"], "; ".join(x["invalid_reasons"])] for x in s["run_results"]])
        L.append("")
        rows = []
        for cid, c in s["categories"].items():
            n = c["n"]
            rows.append([cid, c["coverage"], c["state"], n] + [c["counts"].get(k, 0) for k in hv.RESULT_CLASSES])
        L += _tbl(["category", "CLI coverage", "state", "n"] + list(hv.RESULT_CLASSES), rows)
        L.append("")
        L.append("totals: " + ", ".join("%s=%s" % (k, s["result_counts"].get(k, 0)) for k in hv.RESULT_CLASSES))
        w, vc = s.get("valid_exchange_wilson95"), s.get("valid_exchange_counts") or {}
        if w:
            L.append("VALID-class exchanges: %s/%s PASS, Wilson 95%% interval [%.4f, %.4f]" % (vc.get("pass"), vc.get("n"), w[0], w[1]))
        L += ["", "extra classes (not in the lead's list): " + json.dumps(s.get("extra_classes")), ""]
    return L


def section_e(st):
    L = ["## E. Failures, anomalies, firmware blockers and CLI gaps", ""]
    if not st["summaries"]:
        return L + [NT, "", "Firmware CLI gaps known from source review (independent of any run):"] + ["- %s: `%s` - %s" % (g["id"], g["command"], g["why"]) for g in hv.FIRMWARE_CLI_GAPS] + [""]
    for p in hv.PROTOCOLS:
        s = st["summaries"].get(p)
        L.append("### %s" % p.upper())
        if not s:
            L += [NT, ""]
            continue
        L.append("firmware blockers: " + (" | ".join(s["firmware_blockers"]) if s["firmware_blockers"] else "none found in sources"))
        f = s.get("failures") or []
        if f:
            L += _tbl(["run", "seq", "class", "result", "detail", "failure file"], [[x.get("run_id"), x.get("seq"), x.get("cls"), x.get("result"), x.get("detail"), x.get("file")] for x in f if "seq" in x])
        else:
            L.append("anomalous observations: " + (NT if not s["run_ids"] else "none recorded"))
        L.append("replay / minimise: %s (needs a validated reset path, HW-06; not run by this tool)" % NT)
        L.append("")
    L.append("Firmware CLI gaps (controller firmware NOT edited):")
    gaps = sorted({g for s in st["summaries"].values() for g in s.get("gaps", [])})
    L += ["- %s: `%s` - %s" % (g["id"], g["command"], g["why"]) for g in hv.FIRMWARE_CLI_GAPS if g["id"] in gaps]
    return L + [""]


def section_f(st):
    L = ["## F. Final status per protocol (computed from recorded evidence only)", ""]
    if not st["summaries"]:
        return L + [NT, ""]
    rows = []
    sim = False
    for p in hv.PROTOCOLS:
        s = st["summaries"].get(p)
        if not s:
            rows.append([p.upper(), NT, NT, NT, NT, NT, ""])
            continue
        sim = sim or s.get("sim")
        lv = s["levels"]
        rows.append([p.upper(), s["status"]] + [lv[k]["state"] for k in hv.LEVELS] + [s["status_rationale"]])
    L += _tbl(["protocol", "status"] + list(hv.LEVELS) + ["rationale"], rows)
    L += ["", "Promotion rules: docs/hardware/validation_procedure.md. Evidence level reasons:", ""]
    for p in hv.PROTOCOLS:
        s = st["summaries"].get(p)
        if s:
            for k in hv.LEVELS:
                L.append("- %s %s = %s: %s" % (p.upper(), k, s["levels"][k]["state"], s["levels"][k]["why"]))
    return L + [""]


def build_report(base):
    st = load_store(base)
    sim = any(s.get("sim") for s in st["summaries"].values())
    L = ["# AutoFuzzer hardware validation report", "", "source: `%s`" % os.path.relpath(base, REPO) if base.startswith(REPO) else "source: `%s`" % base, ""]
    if sim:
        L += ["> **SIM - SYNTHETIC CONTROLLER OUTPUT. This is not hardware evidence and carries no hardware status.**", ""]
    if not st["summaries"] and not st["record"] and not st["env"]:
        L += ["No stored validation data under this directory. Every section below is `%s`." % NT, ""]
    tg = store_target(st)
    if tg and tg != "uno":
        L += ["> Target: %s. Nothing here is Uno evidence; Uno evidence is never pooled with it." % hv.TARGET_IDENTITY[tg], ""]
    for fn in (section_a, section_b, section_c, section_d, section_e, section_f):
        L += fn(st)
    return "\n".join(L) + "\n"


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--sim", action="store_true", help="read results/simulation/hwval instead of results/hardware_validation")
    ap.add_argument("--base", default=None)
    ap.add_argument("--write", action="store_true", help="also store the report as combined/report_<UTC>.md (never overwrites)")
    a = ap.parse_args(argv)
    base = a.base or (hv.SIM_RESULTS if a.sim else hv.HW_RESULTS)
    text = build_report(base)
    print(text)
    if a.write:
        p = hv.write_unique(os.path.join(base, "combined"), "report_%s" % hv.stamp(), ".md", text)
        print("stored: %s" % p, file=sys.stderr)
    return 0


if __name__ == "__main__":
    sys.exit(main())
