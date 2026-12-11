#!/usr/bin/env python3
"""Logic-analyzer CSV decoder and cross-check against run.jsonl (spec 9.5, 10.2-10.4, PL-04, HW-07, EV-04).

Raw digital CSV (spec 10.2 export (a)): first column = time, other columns = channel levels (0/1). Either one row per
transition (change-only export) or one row per sample is accepted. Decoders: UART (8N1, LSB first), I2C (7-bit), SPI
(mode 0, MSB first, CS active low), heartbeat period. `decoded` mode compares a vendor-decoded CSV (export (b)).

Verified-bandwidth rule (10.2 step 4, 10.3): the sample rate f_s must be GIVEN (verified in HW-14) and must be at least the
required multiple for the protocol; otherwise the tool REFUSES (exit 2) and says why. It never "decodes anyway".
  UART <=9600 baud: >=1 MS/s | UART <=115200: >=4 MS/s | heartbeat: >=1 MS/s | I2C 100 kHz: >=2 MS/s | SPI: >=4 x SCK
  Max SPI clock that may be reported = floor(f_s/4) rounded down to {1,2,4} MHz.
Analyzer and controller clocks are not synchronised (10.2 step 8): only byte VALUES and ORDER are compared, anchored on the
first decoded TX burst. No voltage, rise-time or SPI > f_s/4 claim is ever made (10.4).

Exit codes: 0 all compared frames equal | 1 mismatch / incomplete | 2 refused (bandwidth, bad input, usage).
Evidence state: HOST_TESTED with synthetic captures only (tests/host); no real capture has been decoded.
"""
from __future__ import annotations

import argparse
import bisect
import csv
import json
import os
import sys

EXIT_OK, EXIT_MISMATCH, EXIT_REFUSED = 0, 1, 2
UNIT = {"s": 1.0, "ms": 1e-3, "us": 1e-6, "ns": 1e-9}


class Refused(Exception):
    """Raised when the analyzer limits (10.3) or the input make a decode unsafe. Message = the reason."""


# ------------------------------------------------------------------------------------------------ bandwidth rule
def required_rate(proto, baud=None, sck=None):
    """Minimum verified sample rate (Hz) for the protocol, per spec 10.2 step 4."""
    if proto == "uart":
        if not baud:
            raise Refused("UART decode needs --baud")
        if baud <= 9600:
            return 1e6
        if baud <= 115200:
            return 4e6
        return max(4e6, 35.0 * baud)          # above the plan of record: keep the 115200 ratio (~35x); flagged in the report
    if proto == "hb":
        return 1e6
    if proto == "i2c":
        return 2e6
    if proto == "spi":
        if not sck:
            raise Refused("SPI decode needs --sck-hz")
        return 4.0 * sck
    raise Refused("unknown protocol %r" % proto)


def max_spi_clock(fs):
    """floor(f_s/4) rounded down to a member of {1,2,4} MHz (10.3, D-17); None if below 1 MHz."""
    q = fs / 4.0
    ok = [m for m in (4e6, 2e6, 1e6) if m <= q]
    return ok[0] if ok else None


def check_bandwidth(proto, fs, baud=None, sck=None, derived=None):
    """Returns list of warnings. Raises Refused with the reason when the rule is violated."""
    if not fs or fs <= 0:
        raise Refused("sample rate not given: f_s must be the verified rate (HW-14); refusing to decode")
    need = required_rate(proto, baud, sck)
    warn = []
    if derived and abs(derived - fs) / fs > 0.01:
        raise Refused("claimed sample rate %.6g Hz disagrees with the rate derived from the CSV timestamps (%.6g Hz)" % (fs, derived))
    if fs < need:
        raise Refused("sample rate %.6g Hz < required %.6g Hz for %s%s (spec 10.2/10.3); capture again faster or lower the signal rate"
                      % (fs, need, proto, " at %s baud" % baud if proto == "uart" else (" at SCK %.6g Hz" % sck if proto == "spi" else "")))
    if proto == "spi" and fs < 10 * sck:
        warn.append("SPI edge timing needs >=10 x SCK (have %.1f x); byte decode only, no timing claims" % (fs / sck))
    if proto == "spi" and max_spi_clock(fs) is not None and sck > max_spi_clock(fs):
        raise Refused("SPI clock %.6g Hz exceeds the maximum reportable clock %.6g Hz for f_s=%.6g (10.3)" % (sck, max_spi_clock(fs), fs))
    if proto == "uart" and baud > 115200:
        warn.append("baud %s is above the 115200 plan of record; required rate scaled to 35 x baud" % baud)
    return warn


# ----------------------------------------------------------------------------------------------------- CSV input
def _level(x):
    x = str(x).strip().lower()
    if x in ("1", "true", "high", "h"):
        return 1
    if x in ("0", "false", "low", "l"):
        return 0
    raise Refused("non-digital value %r in capture (expected 0/1)" % x)


def read_capture(path, time_unit="s", channels=None):
    """Returns (transitions, derived_fs, t_first, t_last). transitions: {name: [(t, level), ...]} (first entry = initial level)."""
    try:
        with open(path, newline="") as f:
            rd = csv.reader(f)
            hdr = [h.strip() for h in next(rd)]
            rows = [r for r in rd if r and any(c.strip() for c in r)]
    except (OSError, StopIteration) as e:
        raise Refused("cannot read capture %s: %s" % (path, e))
    if len(hdr) < 2 or not rows:
        raise Refused("capture has no data rows or fewer than 2 columns")
    scale = UNIT[time_unit]
    names = hdr[1:]
    want = names if channels is None else channels
    for c in want:
        if c not in names:
            raise Refused("channel column %r not in capture header %s" % (c, names))
    idx = {c: names.index(c) + 1 for c in want}
    tr = {c: [] for c in want}
    ts = []
    for r in rows:
        try:
            t = float(r[0]) * scale
        except ValueError:
            raise Refused("bad timestamp %r" % r[0])
        ts.append(t)
        for c, i in idx.items():
            lv = _level(r[i])
            if not tr[c] or tr[c][-1][1] != lv:
                tr[c].append((t, lv))
    if any(b < a for a, b in zip(ts, ts[1:])):
        raise Refused("timestamps are not monotonic")
    deltas = sorted({round(b - a, 12) for a, b in zip(ts, ts[1:]) if b > a})
    derived = None
    if len(ts) > 100 and deltas:                       # sampled export (uniform step) -> derive f_s
        step = deltas[0]
        if all(abs(d / step - round(d / step)) < 1e-6 for d in deltas[:20]) and len(deltas) <= 3:
            derived = 1.0 / step
    return tr, derived, ts[0], ts[-1]


_TS_CACHE = {}


def level_at(tr, t):
    c = _TS_CACHE.get(id(tr))
    if c is None or c[0] is not tr or c[2] != len(tr):
        c = _TS_CACHE[id(tr)] = (tr, [x[0] for x in tr], len(tr))
    i = bisect.bisect_right(c[1], t) - 1
    return tr[i][1] if i >= 0 else (tr[0][1] if tr else 1)


# ------------------------------------------------------------------------------------------------------- decoders
def decode_uart(tr, baud):
    """8N1, LSB first, idle high. Returns list of dict(t, byte, framing_error). Sampling at bit centres."""
    bit = 1.0 / baud
    ts = [x[0] for x in tr]
    lv = [x[1] for x in tr]
    out, t_search = [], float("-inf")
    for j in range(1, len(tr)):                        # j=0 is the initial level, not an edge
        if lv[j] != 0 or ts[j] < t_search:
            continue
        t0 = ts[j]
        if level_at(tr, t0 + 0.5 * bit) != 0:          # glitch shorter than half a bit
            continue
        val = 0
        for b in range(8):
            val |= level_at(tr, t0 + (b + 1.5) * bit) << b
        out.append({"t": t0, "byte": val, "framing_error": level_at(tr, t0 + 9.5 * bit) != 1})
        t_search = t0 + 9.5 * bit
    return out


def bursts(decoded, gap_s):
    """Group decoded bytes into bursts separated by idle gaps > gap_s (start-to-start spacing minus one char time)."""
    out, cur, last = [], [], None
    for d in decoded:
        if last is not None and d["t"] - last > gap_s:
            out.append(cur)
            cur = []
        cur.append(d)
        last = d["t"]
    if cur:
        out.append(cur)
    return out


def decode_heartbeat(tr, expect_period_ms=100.0, tol=0.10, gap_factor=3.0):
    """Toggle intervals of a heartbeat line (spec: toggle every 100 ms). Reports min/mean/max toggle interval and gaps."""
    ts = [x[0] for x in tr][1:]
    iv = [b - a for a, b in zip(ts, ts[1:])]
    exp = expect_period_ms / 1000.0
    if not iv:
        return {"toggles": len(ts), "intervals": 0, "ok": False, "reason": "fewer than 3 transitions"}
    gaps = [(a, b - a) for a, b in zip(ts, ts[1:]) if b - a > gap_factor * exp]
    out_tol = [x for x in iv if abs(x - exp) > tol * exp and x <= gap_factor * exp]
    return {"toggles": len(ts), "intervals": len(iv), "min_ms": min(iv) * 1e3, "mean_ms": sum(iv) / len(iv) * 1e3, "max_ms": max(iv) * 1e3,
            "expected_ms": expect_period_ms, "tol": tol, "gaps_gt_%gx" % gap_factor: [{"t": a, "dt_ms": d * 1e3} for a, d in gaps],
            "out_of_tolerance": len(out_tol), "ok": not gaps and not out_tol}


def decode_i2c(sda, scl):
    """Returns list of transactions {t, addr, rw, acks, data, addr_ack, stop}. Bit sampled on SCL rising; START/STOP via SDA edge with SCL high."""
    ev = sorted([(t, "sda", v) for t, v in sda[1:]] + [(t, "scl", v) for t, v in scl[1:]], key=lambda x: (x[0], 0 if x[1] == "sda" else 1))
    s_sda, s_scl = sda[0][1], scl[0][1]
    txns, cur, bits = [], None, []
    for t, ch, v in ev:
        if ch == "sda":
            if s_scl == 1:
                if s_sda == 1 and v == 0:                  # START / repeated START
                    if cur is not None:
                        cur["stop"] = False
                    cur = {"t": t, "addr": None, "rw": None, "addr_ack": None, "data": [], "acks": [], "stop": False}
                    txns.append(cur)
                    bits = []
                elif s_sda == 0 and v == 1 and cur is not None:   # STOP
                    cur["stop"] = True
                    cur, bits = None, []
            s_sda = v
        else:
            if v == 1 and s_scl == 0 and cur is not None:   # SCL rising: sample SDA
                bits.append(s_sda)
                if len(bits) == 9:
                    byte = 0
                    for b in bits[:8]:
                        byte = (byte << 1) | b
                    ack = bits[8] == 0
                    if cur["addr"] is None:
                        cur["addr"], cur["rw"], cur["addr_ack"] = byte >> 1, byte & 1, ack
                    else:
                        cur["data"].append(byte)
                        cur["acks"].append(ack)
                    bits = []
            s_scl = v
    return txns


def decode_spi(cs, sck, mosi=None, miso=None):
    """Mode 0 (CPOL=0, CPHA=0), MSB first, CS active low. Returns list of {t, mosi:[bytes], miso:[bytes], partial_bits}."""
    ev = sorted([(t, "cs", v) for t, v in cs[1:]] + [(t, "sck", v) for t, v in sck[1:]], key=lambda x: (x[0], 0 if x[1] == "cs" else 1))
    s_cs, s_sck = cs[0][1], sck[0][1]
    txns, cur, mo, mi, nb = [], None, 0, 0, 0
    for t, ch, v in ev:
        if ch == "cs":
            if s_cs == 1 and v == 0:
                cur = {"t": t, "mosi": [], "miso": [], "partial_bits": 0}
                txns.append(cur)
                mo = mi = nb = 0
            elif s_cs == 0 and v == 1 and cur is not None:
                cur["partial_bits"] = nb
                cur = None
            s_cs = v
        else:
            if v == 1 and s_sck == 0 and cur is not None:
                if mosi is not None:
                    mo = (mo << 1) | level_at(mosi, t)
                if miso is not None:
                    mi = (mi << 1) | level_at(miso, t)
                nb += 1
                if nb == 8:
                    cur["mosi"].append(mo & 0xFF)
                    cur["miso"].append(mi & 0xFF)
                    mo = mi = nb = 0
            s_sck = v
    return txns


# --------------------------------------------------------------------------------------------- run.jsonl comparison
def read_run(path):
    tx, rx = [], []
    with open(path) as f:
        for line in f:
            if not line.strip():
                continue
            e = json.loads(line)
            if e.get("ev") == "tx":
                tx.append((e["n"], e["seq"], e["bytes"].upper()))
            elif e.get("ev") == "rx" and e.get("bytes"):
                rx.append((e["n"], e["seq"], e["bytes"].upper()))
    return tx, rx


def compare_tx(decoded_bursts, tx, frames=None, skip=0):
    """Frame-by-frame equality of decoded TX bursts vs logged tx bytes. 100% equal and complete required for PASS."""
    logged = tx[skip:skip + frames] if frames else tx[skip:]
    dec = ["".join("%02X" % d["byte"] for d in b) for b in decoded_bursts]
    rows, eq = [], 0
    for i in range(max(len(logged), len(dec))):
        L = logged[i][2] if i < len(logged) else None
        D = dec[i] if i < len(dec) else None
        ok = L is not None and D is not None and L == D
        eq += ok
        rows.append({"frame": i, "seq": logged[i][1] if i < len(logged) else None, "logged": L, "decoded": D, "equal": ok,
                     "framing_error": any(d["framing_error"] for d in decoded_bursts[i]) if i < len(decoded_bursts) else None})
    total = len(rows)
    reasons = []
    if len(dec) < len(logged):
        reasons.append("DECODED_INCOMPLETE(%d decoded < %d logged; capture truncated or analyzer buffer limit)" % (len(dec), len(logged)))
    if len(dec) > len(logged):
        reasons.append("DECODED_EXTRA(%d decoded > %d logged)" % (len(dec), len(logged)))
    if any(r["framing_error"] for r in rows):
        reasons.append("FRAMING_ERRORS_PRESENT")
    first = next((r for r in rows if not r["equal"]), None)
    return {"frames_logged": len(logged), "frames_decoded": len(dec), "frames_equal": eq, "pass": eq == total and total > 0 and not reasons,
            "percent_equal": (100.0 * eq / total) if total else "NA", "reasons": reasons, "first_mismatch": first, "rows": rows}


def compare_rx(decoded_bursts, rx):
    """Each logged rx.bytes must appear, in order, as a decoded RX burst. Extra decoded bursts (e.g. DIAG replies) are informational."""
    dec = ["".join("%02X" % d["byte"] for d in b) for b in decoded_bursts]
    j, hit, miss = 0, 0, []
    for n, seq, hexs in rx:
        k = j
        while k < len(dec) and dec[k] != hexs:
            k += 1
        if k < len(dec):
            hit += 1
            j = k + 1
        else:
            miss.append({"seq": seq, "logged": hexs})
    return {"logged_rx": len(rx), "matched": hit, "missing": miss, "decoded_bursts": len(dec), "unlogged_bursts": len(dec) - hit,
            "pass": not miss}


def read_decoded_csv(path, time_col="Time", value_col="Value", time_unit="s"):
    """Vendor decoded export (b): one row per byte with a time and a hex/int value. Returns pseudo-decoded list."""
    out = []
    try:
        with open(path, newline="") as f:
            rd = csv.DictReader(f)
            hdr = rd.fieldnames or []
            tc = next((h for h in hdr if h.strip().lower().startswith(time_col.lower())), None)
            vc = next((h for h in hdr if h.strip().lower().startswith(value_col.lower())), None)
            if tc is None or vc is None:
                raise Refused("decoded CSV needs columns starting with %r and %r (have %s)" % (time_col, value_col, hdr))
            for r in rd:
                v = r[vc].strip()
                b = int(v, 16) if v.lower().startswith("0x") or any(c in "abcdefABCDEF" for c in v) else int(v)
                out.append({"t": float(r[tc]) * UNIT[time_unit], "byte": b & 0xFF, "framing_error": False})
    except OSError as e:
        raise Refused("cannot read %s: %s" % (path, e))
    return out


def write_decoded_csv(path, decoded):
    with open(path, "w", newline="") as f:
        w = csv.writer(f, lineterminator="\n")
        w.writerow(["time_s", "byte_hex", "framing_error"])
        for d in decoded:
            w.writerow(["%.9f" % d["t"], "%02X" % d["byte"], int(d["framing_error"])])


# --------------------------------------------------------------------------------------------------------- driver
def run_uart(a):
    cols = [c for c in (a.tx_col, a.rx_col) if c]
    tr, derived, t0, t1 = read_capture(a.csv, a.time_unit, cols)
    warn = check_bandwidth("uart", a.sample_rate, baud=a.baud, derived=derived)
    rep = {"protocol": "uart", "baud": a.baud, "sample_rate_hz": a.sample_rate, "warnings": warn, "capture_span_s": t1 - t0}
    ok = True
    tx_log, rx_log = read_run(a.run) if a.run else ([], [])
    gap = a.burst_gap_ms / 1000.0
    if a.tx_col:
        dec = decode_uart(tr[a.tx_col], a.baud)
        b = bursts(dec, gap)
        c = compare_tx(b, tx_log, a.frames, a.skip) if a.run else None
        rep["tx"] = {"bytes": len(dec), "bursts": len(b), "compare": ({k: v for k, v in c.items() if k != "rows"} if c else None)}
        ok &= bool(c and c["pass"]) if a.run else True
        if a.out:
            write_decoded_csv(os.path.join(a.out, "decoded_tx.csv"), dec)
            if c:
                with open(os.path.join(a.out, "diff_tx.json"), "w") as f:
                    json.dump(c["rows"], f, indent=1)
    if a.rx_col:
        dec = decode_uart(tr[a.rx_col], a.baud)
        b = bursts(dec, gap)
        c = compare_rx(b, rx_log) if a.run else None
        rep["rx"] = {"bytes": len(dec), "bursts": len(b), "compare": c}
        ok &= bool(c["pass"]) if c else True
        if a.out:
            write_decoded_csv(os.path.join(a.out, "decoded_rx.csv"), dec)
    rep["pass"] = bool(ok)
    return rep, ok


def run_hb(a):
    tr, derived, t0, t1 = read_capture(a.csv, a.time_unit, [a.hb_col])
    warn = check_bandwidth("hb", a.sample_rate, derived=derived)
    r = decode_heartbeat(tr[a.hb_col], a.expect_period_ms)
    return {"protocol": "heartbeat", "sample_rate_hz": a.sample_rate, "warnings": warn, **r}, bool(r["ok"])


def run_i2c(a):
    tr, derived, _, _ = read_capture(a.csv, a.time_unit, [a.sda_col, a.scl_col])
    warn = check_bandwidth("i2c", a.sample_rate, derived=derived)
    t = decode_i2c(tr[a.sda_col], tr[a.scl_col])
    rep = {"protocol": "i2c", "sample_rate_hz": a.sample_rate, "warnings": warn, "transactions": t}
    ok = True
    if a.run:
        tx_log, _ = read_run(a.run)
        writes = ["".join("%02X" % x for x in tt["data"]) for tt in t if tt["rw"] == 0]
        c = compare_tx([[{"byte": b, "framing_error": False} for b in bytes.fromhex(w)] for w in writes], tx_log, a.frames, a.skip)
        rep["tx_compare"] = {k: v for k, v in c.items() if k != "rows"}
        ok = c["pass"]
    return rep, ok


def run_spi(a):
    cols = [c for c in (a.cs_col, a.sck_col, a.mosi_col, a.miso_col) if c]
    tr, derived, _, _ = read_capture(a.csv, a.time_unit, cols)
    warn = check_bandwidth("spi", a.sample_rate, sck=a.sck_hz, derived=derived)
    t = decode_spi(tr[a.cs_col], tr[a.sck_col], tr.get(a.mosi_col), tr.get(a.miso_col))
    rep = {"protocol": "spi", "sample_rate_hz": a.sample_rate, "sck_hz": a.sck_hz, "max_reportable_sck_hz": max_spi_clock(a.sample_rate),
           "warnings": warn, "transactions": t}
    ok = True
    if a.run:
        tx_log, _ = read_run(a.run)
        writes = [tt["mosi"] for tt in t if tt["mosi"] and tt["mosi"][0] == 0xA5]       # W transactions start with the 0xA5 sync
        c = compare_tx([[{"byte": b, "framing_error": False} for b in w] for w in writes], tx_log, a.frames, a.skip)
        rep["tx_compare"] = {k: v for k, v in c.items() if k != "rows"}
        ok = c["pass"]
    return rep, ok


def run_decoded(a):
    dec = read_decoded_csv(a.decoded, time_unit=a.time_unit)
    tx_log, _ = read_run(a.run)
    c = compare_tx(bursts(dec, a.burst_gap_ms / 1000.0), tx_log, a.frames, a.skip)
    return {"protocol": "decoded-csv", "tx_compare": {k: v for k, v in c.items() if k != "rows"}}, c["pass"]


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    sp = ap.add_subparsers(dest="mode", required=True)

    def common(p, raw=True):
        if raw:
            p.add_argument("--csv", required=True)
            p.add_argument("--sample-rate", type=float, default=None, help="VERIFIED analyzer sample rate in Hz (HW-14); required")
        p.add_argument("--time-unit", choices=sorted(UNIT), default="s")
        p.add_argument("--run", default=None, help="run.jsonl to compare against")
        p.add_argument("--frames", type=int, default=None, help="compare only the first N logged frames (after --skip)")
        p.add_argument("--skip", type=int, default=0, help="logged frames that precede the capture start")
        p.add_argument("--burst-gap-ms", type=float, default=5.0, help="idle gap that separates frames")
        p.add_argument("--out", default=None, help="directory for decoded CSV / diff / report (never a run folder)")
    u = sp.add_parser("uart"); common(u)
    u.add_argument("--baud", type=int, required=True); u.add_argument("--tx-col", default="CH0"); u.add_argument("--rx-col", default=None)
    h = sp.add_parser("hb"); common(h); h.add_argument("--hb-col", default="CH2"); h.add_argument("--expect-period-ms", type=float, default=100.0)
    i = sp.add_parser("i2c"); common(i); i.add_argument("--sda-col", default="CH3"); i.add_argument("--scl-col", default="CH4")
    s = sp.add_parser("spi"); common(s); s.add_argument("--sck-hz", type=float, required=True)
    s.add_argument("--cs-col", default="CH3"); s.add_argument("--sck-col", default="CH4"); s.add_argument("--mosi-col", default="CH5"); s.add_argument("--miso-col", default="CH6")
    d = sp.add_parser("decoded"); common(d, raw=False); d.add_argument("--decoded", required=True)
    a = ap.parse_args(argv)
    if a.out:
        if os.path.exists(os.path.join(a.out, "run.jsonl")):
            print("la_decode: refusing to write into a raw run folder", file=sys.stderr)
            return EXIT_REFUSED
        os.makedirs(a.out, exist_ok=True)
    try:
        rep, ok = {"uart": run_uart, "hb": run_hb, "i2c": run_i2c, "spi": run_spi, "decoded": run_decoded}[a.mode](a)
    except Refused as e:
        print("la_decode: REFUSED: %s" % e, file=sys.stderr)
        return EXIT_REFUSED
    if a.out:
        with open(os.path.join(a.out, "la_report.json"), "w") as f:
            json.dump(rep, f, indent=1, sort_keys=True, default=str)
    print(json.dumps({k: v for k, v in rep.items() if k not in ("transactions",)}, indent=1, sort_keys=True, default=str))
    return EXIT_OK if ok else EXIT_MISMATCH


if __name__ == "__main__":
    sys.exit(main())
