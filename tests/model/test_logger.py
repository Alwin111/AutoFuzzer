"""tools/logger.py with SYNTHETIC fixture streams (no hardware). UT-12 and the disconnect test."""
import json, os, hashlib, itertools
import pytest
from conftest import ROOT
import fixtures as fx
import logger  # tools/ is on sys.path via conftest? ensure below

class FakeStream:
    """SYNTHETIC serial stand-in. After the scripted lines it raises (disconnect) or reports eof."""
    def __init__(self, lines, end="eof"):
        self.lines = [l.encode() if isinstance(l, str) else l for l in lines]; self.end = end
    def readline(self):
        if self.lines:
            return self.lines.pop(0)
        if self.end == "disconnect":
            raise OSError("device disconnected (synthetic)")
        if self.end == "timeout":
            return b""
        self.eof = True
        return b""


def run(tmp_path, lines, end="eof", **kw):
    d = logger.make_run_dir(str(tmp_path), "cellX", "F0", "uno_uart", 1)
    code = logger.capture(FakeStream(lines, end), d, **kw)
    return code, d


def status(d):
    return json.load(open(os.path.join(d, "capture_status.json")))


def test_good_run_ut12_10000_events(tmp_path):
    ev = [fx.run_start(1)] + [fx.outcome(i, i % 65536) for i in range(2, 10000)] + [fx.run_end(10000)]
    code, d = run(tmp_path, fx.lines(ev))
    assert code == 0 and not os.path.exists(os.path.join(d, "INVALID"))
    rows = [json.loads(l) for l in open(os.path.join(d, "run.jsonl"))]
    assert len(rows) == 10000 and [r["n"] for r in rows] == list(range(1, 10001)) and all("host_t" in r for r in rows)
    assert status(d)["run_end_seen"] and status(d)["valid"]


def test_run_jsonl_keeps_controller_bytes_and_hashes(tmp_path):
    lines = fx.lines(fx.good_run())
    code, d = run(tmp_path, lines)
    assert code == 0
    for orig, got in zip(lines, open(os.path.join(d, "run.jsonl"))):
        o = orig.rstrip("\n")
        assert got.startswith(o[:-1] + ',"host_t":')
    con = open(os.path.join(d, "console.txt")).read().splitlines()
    assert [c.split(" ", 1)[1] for c in con] == [l.rstrip("\n") for l in lines]
    for line in open(os.path.join(d, "sha256.txt")):
        h, name = line.strip().split("  ")
        assert hashlib.sha256(open(os.path.join(d, name), "rb").read()).hexdigest() == h
    assert "run.jsonl" in open(os.path.join(d, "sha256.txt")).read() and os.path.exists(os.path.join(d, "notes.md"))


def test_gap_exits_nonzero_and_flags_invalid(tmp_path):
    ev = [fx.run_start(1), fx.tx(2, 0), fx.outcome(4, 0)]      # n=3 missing
    code, d = run(tmp_path, fx.lines(ev))
    assert code == logger.EXIT_GAP and os.path.exists(os.path.join(d, "INVALID")) and "gap" in status(d)["reason"]
    assert os.path.exists(os.path.join(d, "run.jsonl"))         # raw kept, not deleted


def test_non_monotonic_and_duplicate_n(tmp_path):
    assert run(tmp_path, fx.lines([fx.run_start(1), fx.tx(1, 0)]))[0] == logger.EXIT_GAP


def test_first_event_must_be_n1(tmp_path):
    assert run(tmp_path, fx.lines([fx.tx(5, 0)]))[0] == logger.EXIT_GAP


@pytest.mark.parametrize("bad", ['{"n":2,"ev":"tx","seq":', "garbage after start\n", "[1,2]\n", '{"n":2,"ev":"outcome","seq":0,"outcome":"PASS"}\n'])
def test_malformed_line(tmp_path, bad):
    code, d = run(tmp_path, fx.lines([fx.run_start(1)]) + [bad if bad.endswith("\n") else bad + "\n"])
    assert code == logger.EXIT_MALFORMED and os.path.exists(os.path.join(d, "INVALID"))


def test_preamble_boot_text_tolerated(tmp_path):
    code, d = run(tmp_path, ["ets Jun  8 2016 00:22:57\n", "rst:0x1 (POWERON_RESET)\n"] + fx.lines(fx.good_run(1)))
    assert code == 0 and status(d)["preamble_lines"] == 2


def test_disconnect_midrun_nonzero(tmp_path):
    code, d = run(tmp_path, fx.lines(fx.good_run(2))[:4], end="disconnect")
    assert code == logger.EXIT_DISCONNECT and os.path.exists(os.path.join(d, "INVALID"))
    assert not status(d)["run_end_seen"] and "disconnect" in status(d)["reason"]


def test_stream_closed_and_idle_timeout_nonzero(tmp_path):
    assert run(tmp_path, fx.lines(fx.good_run(1))[:3])[0] == logger.EXIT_DISCONNECT
    t = itertools.count(0.0, 1.0)
    (tmp_path / "b").mkdir()
    code, d = run(tmp_path / "b", fx.lines([fx.run_start(1)]), end="timeout", idle_timeout_s=3, mono=lambda: next(t))
    assert code == logger.EXIT_DISCONNECT


def test_duration_stops_cleanly(tmp_path):
    t = itertools.count(0.0, 1.0)
    code, d = run(tmp_path, fx.lines([fx.run_start(1)]), end="timeout", duration_s=5, mono=lambda: next(t))
    assert code == 0 and not status(d)["run_end_seen"]


def test_run_folder_never_overwritten(tmp_path):
    from datetime import datetime, timezone
    now = datetime(2026, 1, 2, 3, 4, 5, tzinfo=timezone.utc)
    p = logger.make_run_dir(str(tmp_path), "c", "F1", "p", 7, now=now)
    assert os.path.basename(p) == "20260102-030405_c_F1_p_7"
    with pytest.raises(FileExistsError):
        logger.make_run_dir(str(tmp_path), "c", "F1", "p", 7, now=now)
