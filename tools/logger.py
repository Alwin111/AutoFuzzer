#!/usr/bin/env python3
"""AutoFuzzer host logger (spec 9.5, 13.1, 19.10).

Reads the controller JSONL stream from a serial port, validates every line (JSON + schemas/run.schema.json
+ strictly consecutive `n`), appends the host receive time, and writes one run folder:

  <out>/<YYYYMMDD-HHMMSS>_<cell>_<fault>_<profile>_<seed>/
      run.jsonl        controller line verbatim + ,"host_t":<epoch s> (nothing else is altered)
      console.txt      every received line verbatim, prefixed by host time
      capture_status.json   exit code, reason, counts (written by the logger, not controller data)
      notes.md         stub with UNKNOWN fields for the operator
      sha256.txt       hashes of the files above
      INVALID          present only if the run is invalid (reason inside); runs are never deleted

Exit codes: 0 ok | 2 gap / non-consecutive `n` | 3 serial disconnect / I/O error | 4 malformed line
            (not JSON, not an object, or schema-invalid) | 5 usage/other error.
Raw data are never edited after the fact; this tool only creates new run folders.
Lines before the first valid JSON event (ESP32 ROM boot text) are kept in console.txt only and
counted as `preamble_lines`; any non-JSON line after the first event is malformed (invalid run).
"""
from __future__ import annotations

import argparse
import datetime as _dt
import hashlib
import json
import os
import sys
import time

try:
    import jsonschema
except ImportError:  # pragma: no cover
    jsonschema = None

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SCHEMA_PATH = os.path.join(REPO, "schemas", "run.schema.json")

EXIT_OK, EXIT_GAP, EXIT_DISCONNECT, EXIT_MALFORMED, EXIT_USAGE = 0, 2, 3, 4, 5


class CaptureError(Exception):
    def __init__(self, code, reason):
        super().__init__(reason)
        self.code, self.reason = code, reason


def load_validator(path=SCHEMA_PATH):
    if jsonschema is None:
        raise RuntimeError("jsonschema is required (pip install -r tools/requirements.txt)")
    with open(path) as f:
        schema = json.load(f)
    return jsonschema.Draft7Validator(schema)


def check_line(text, validator, prev_n):
    """Validate one controller line. Returns (obj, n). Raises CaptureError."""
    try:
        obj = json.loads(text)
    except ValueError as e:
        raise CaptureError(EXIT_MALFORMED, "malformed line (not JSON): %r" % text[:80]) from e
    if not isinstance(obj, dict):
        raise CaptureError(EXIT_MALFORMED, "malformed line (not an object): %r" % text[:80])
    errs = sorted(validator.iter_errors(obj), key=lambda e: list(e.path))
    if errs:
        raise CaptureError(EXIT_MALFORMED, "schema violation: %s" % errs[0].message[:160])
    n = obj["n"]
    expect = 1 if prev_n is None else prev_n + 1
    if n != expect:
        raise CaptureError(EXIT_GAP, "event counter gap/non-monotonic: expected n=%d got n=%d" % (expect, n))
    return obj, n


def make_run_dir(out, cell, fault, profile, seed, now=None):
    now = now or _dt.datetime.now(_dt.timezone.utc)
    name = "%s_%s_%s_%s_%s" % (now.strftime("%Y%m%d-%H%M%S"), cell, fault, profile, seed)
    path = os.path.join(out, name)
    os.makedirs(path, exist_ok=False)     # never reuse/overwrite a run folder
    return path


def sha256_file(p):
    h = hashlib.sha256()
    with open(p, "rb") as f:
        for chunk in iter(lambda: f.read(65536), b""):
            h.update(chunk)
    return h.hexdigest()


def capture(stream, run_dir, duration_s=None, clock=time.time, mono=time.monotonic, validator=None,
            idle_timeout_s=None, on_start=None):
    """Capture from ``stream`` (needs readline() -> bytes; b'' = read timeout). Returns exit code.

    SerialException/OSError from the stream = disconnect (EXIT_DISCONNECT). The run folder is always
    finalised (status, notes stub, INVALID marker if needed, sha256.txt)."""
    validator = validator or load_validator()
    stats = {"lines": 0, "events": 0, "preamble_lines": 0, "last_n": None, "run_end_seen": False}
    code, reason = EXIT_OK, "ok"
    t0 = mono()
    last_rx = t0
    run_p, con_p = os.path.join(run_dir, "run.jsonl"), os.path.join(run_dir, "console.txt")
    with open(run_p, "w", newline="\n") as run, open(con_p, "w", newline="\n") as con:
        try:
            if on_start:
                on_start()
            while True:
                if duration_s is not None and mono() - t0 >= duration_s:
                    break
                try:
                    raw = stream.readline()
                except (OSError, EOFError) as e:      # serial.SerialException subclasses OSError (pyserial>=3)
                    raise CaptureError(EXIT_DISCONNECT, "serial disconnect/I-O error: %s" % e) from e
                if not raw:
                    if idle_timeout_s is not None and mono() - last_rx > idle_timeout_s:
                        raise CaptureError(EXIT_DISCONNECT, "no data for %.1f s (treated as disconnect)" % idle_timeout_s)
                    if getattr(stream, "eof", False):
                        raise CaptureError(EXIT_DISCONNECT, "stream closed")
                    continue
                last_rx = mono()
                ht = clock()
                text = raw.decode("utf-8", errors="replace").rstrip("\r\n")
                stats["lines"] += 1
                con.write("%.6f %s\n" % (ht, text))
                con.flush()
                if text.strip() == "":
                    continue
                if stats["last_n"] is None and not text.lstrip().startswith("{"):
                    stats["preamble_lines"] += 1
                    continue
                obj, n = check_line(text, validator, stats["last_n"])
                stats["last_n"], stats["events"] = n, stats["events"] + 1
                s = text.rstrip()
                run.write("%s,\"host_t\":%.6f}\n" % (s[:-1], ht) if s.endswith("}") else s + "\n")
                run.flush()
                if obj["ev"] == "run_end":
                    stats["run_end_seen"] = True
                    break
        except CaptureError as e:
            code, reason = e.code, e.reason
        except KeyboardInterrupt:
            code, reason = EXIT_USAGE, "interrupted by operator"
    finalise(run_dir, code, reason, stats)
    return code


def finalise(run_dir, code, reason, stats):
    status = {"exit_code": code, "reason": reason, "valid": code == EXIT_OK, **stats,
              "finalised_utc": _dt.datetime.now(_dt.timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ")}
    with open(os.path.join(run_dir, "capture_status.json"), "w") as f:
        json.dump(status, f, indent=1)
        f.write("\n")
    notes = os.path.join(run_dir, "notes.md")
    if not os.path.exists(notes):
        with open(notes, "w") as f:
            f.write("# Run notes\n\nwiring photo: UNKNOWN\nchannel plan: UNKNOWN\nambient: UNKNOWN\nsupply: UNKNOWN\noperator: UNKNOWN\n")
    if code != EXIT_OK:
        with open(os.path.join(run_dir, "INVALID"), "w") as f:
            f.write("exit_code=%d\nreason=%s\n" % (code, reason))
    names = sorted(x for x in os.listdir(run_dir) if x != "sha256.txt" and os.path.isfile(os.path.join(run_dir, x)))
    with open(os.path.join(run_dir, "sha256.txt"), "w") as f:
        for nme in names:
            f.write("%s  %s\n" % (sha256_file(os.path.join(run_dir, nme)), nme))


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--port", required=True)
    ap.add_argument("--baud", type=int, default=115200)
    ap.add_argument("--out", default="data/raw")
    ap.add_argument("--label", default="run", help="cell label used in the run folder name")
    ap.add_argument("--fault", default="unknown")
    ap.add_argument("--profile", default="unknown")
    ap.add_argument("--seed", default="unknown")
    ap.add_argument("--duration", type=float, default=None, help="max capture seconds (host monotonic)")
    ap.add_argument("--idle-timeout", type=float, default=10.0, help="seconds without data treated as disconnect")
    ap.add_argument("--cmd", action="append", default=[], help='command(s) sent after open, e.g. --cmd START')
    a = ap.parse_args(argv)
    try:
        import serial
    except ImportError:
        print("pyserial required", file=sys.stderr)
        return EXIT_USAGE
    try:
        ser = serial.Serial(a.port, a.baud, timeout=0.5)
    except Exception as e:  # noqa: BLE001
        print("cannot open port: %s" % e, file=sys.stderr)
        return EXIT_DISCONNECT
    run_dir = make_run_dir(a.out, a.label, a.fault, a.profile, a.seed)
    print("run folder:", run_dir)

    def start():
        for c in a.cmd:
            ser.write((c + "\n").encode())
    code = capture(ser, run_dir, a.duration, idle_timeout_s=a.idle_timeout, on_start=start)
    ser.close()
    print("exit", code, open(os.path.join(run_dir, "capture_status.json")).read())
    return code


if __name__ == "__main__":
    sys.exit(main())
