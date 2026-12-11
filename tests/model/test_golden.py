"""Golden vectors: reproducible, internally consistent, header current (ST0-05 model part)."""
import hashlib, json, os, struct, subprocess, sys
import pytest
from conftest import ROOT
import gen_vectors as gv
import gen_golden_header as gh
from af_model.prng import Prng

GOLD = os.path.join(ROOT, "tests", "vectors", "golden.json")
HDR = os.path.join(ROOT, "tests", "vectors", "golden_vectors.h")


def test_golden_json_reproducible_byte_for_byte():
    assert gv.dumps(gv.build()) == open(GOLD).read()


def test_header_is_current():
    assert gh.render(json.load(open(GOLD))) == open(HDR).read()


def test_header_plain_cpp_no_arduino():
    t = open(HDR).read()
    assert "Arduino" not in t.replace("no Arduino headers", "") and "#include <stdint.h>" in t and "BAD_CRC" not in t


def test_prng_streams_in_golden():
    g = json.load(open(GOLD))
    assert [s["seed"] for s in g["prng"]["seeds"][:3]] == [1, 0xC0DEC0DE, 0xFFFFFFFF]
    s1 = g["prng"]["seeds"][0]
    assert s1["first100"][0] == 270369 and s1["sha256_10000_le"] == hashlib.sha256(
        struct.pack("<10000I", *[Prng(1).next() if False else v for v in _stream(1)])).hexdigest()


def _stream(seed):
    r = Prng(seed)
    return [r.next() for _ in range(10000)]


def test_golden_counts_and_every_class_covered():
    g = json.load(open(GOLD))
    assert len(g["frames"]) == 10 * 100 * 2 and {f["cls"] for f in g["frames"]} == set(g["expected_table"])
    assert len(g["campaign_digests"]) == 4 and g["spi_read_bytes"] == {"reply": 5, "diag": 12}
    assert g["ddmin"]["min_len"] == 1 and g["ddmin"]["probes"] <= 64
    assert g["expected_table"]["BAD_CHECKSUM"] == "NAK_CHECKSUM"


@pytest.mark.skipif(not __import__("shutil").which("g++"), reason="g++ not installed")
def test_header_compiles_cpp11(tmp_path):
    src = tmp_path / "t.cpp"
    src.write_text('#include "golden_vectors.h"\nint main(){return af_golden::N_FRAMES==2000?0:1;}\n')
    out = tmp_path / "t"
    subprocess.run(["g++", "-std=c++11", "-Wall", "-Werror", "-I", os.path.dirname(HDR), str(src), "-o", str(out)], check=True)
    assert subprocess.run([str(out)]).returncode == 0


def test_golden_ambiguity_malformed_and_heartbeat_loss_vectors():
    g = json.load(open(GOLD))
    amb = [r for r in g["oracle_matrix"] if r["ambiguity"]]
    assert amb and all(r["cls"] == "BAD_HEADER" and r["outcome"] == "AMBIGUOUS" for r in amb)
    assert not any(r["outcome"] == "AMBIGUOUS" and not r["ambiguity"] for r in g["oracle_matrix"])
    # transport fault outranks ambiguity; non-BAD_HEADER classes at an 0xA5 SEQ are not ambiguous
    assert all(r["outcome"] == "TRANSPORT_ERROR" for r in g["oracle_matrix"] if r["reply"] == "TRANSPORT_FAULT")
    assert all(r["outcome"] == "UNEXPECTED_REPLY" for r in g["oracle_matrix"]
               if r["reply"] == "MALFORMED_INVALID" and not r["ambiguity"])
    assert "AMBIGUOUS" in g["oracle_outcomes"] and len(g["oracle_outcomes"]) == 11
    hl = {h["name"]: h for h in g["heartbeat_loss"]}
    assert hl["reset_grace_ends_no_edge_loss"]["loss"] and not hl["reset_in_grace_no_loss"]["loss"]
    assert hl["reset_in_grace_no_loss"]["in_grace"] and not hl["reset_grace_ends_no_edge_loss"]["in_grace"]
    assert not hl["never_seen_no_loss"]["loss"] and not hl["reset_before_any_edge_no_loss"]["loss"]
    assert not hl["overflow_suppresses_loss"]["loss"] and not hl["reset_returns_alive"]["loss"]
    assert hl["reset_returns_then_silent_loss"]["loss"]
