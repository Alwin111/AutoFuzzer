"""Schema validation with SYNTHETIC fixtures (see fixtures.py)."""
import copy, json, os
import jsonschema, pytest
from conftest import ROOT
import fixtures as fx

RUN = json.load(open(os.path.join(ROOT, "schemas", "run.schema.json")))
FAIL = json.load(open(os.path.join(ROOT, "schemas", "failure.schema.json")))
V = jsonschema.Draft7Validator(RUN)
FV = jsonschema.Draft7Validator(FAIL)


def test_schemas_are_valid_draft7():
    jsonschema.Draft7Validator.check_schema(RUN); jsonschema.Draft7Validator.check_schema(FAIL)


def test_good_events_validate():
    for e in fx.good_run():
        assert not list(V.iter_errors(e)), e
    extra = [{"n": 9, "ev": "diag", "boot": 1, "flags": 1, "fcount": 0, "fseq": 0},
             {"n": 10, "ev": "liveness_loss", "age_ms": 412, "last_seqs": [1, 2]},
             {"n": 11, "ev": "recovery", "ms": 890, "boot": 2},
             {"n": 12, "ev": "replay", "mode": "cold", "R": 5, "k": 5, "class": "DETERMINISTIC", "rec": 3},
             {"n": 13, "ev": "minimise", "rec": 3, "orig": 51, "min": 8, "probes": 23, "bytes": "A501"},
             {"n": 14, "ev": "transport_error", "code": 2, "consecutive": 1},
             {"n": 15, "ev": "cli_error", "msg": "unknown command"},
             dict(fx.tx(16, 1), host_t=1.5)]
    for e in extra:
        assert not list(V.iter_errors(e)), e


@pytest.mark.parametrize("mut", [
    lambda e: e.pop("seed"), lambda e: e.update(seed=0), lambda e: e.pop("prng"), lambda e: e.update(prng="xorshift32-v3"),
    lambda e: e.update(typo_field=1), lambda e: e.update(policy="maybe"), lambda e: e.pop("n"), lambda e: e.update(n=0)])
def test_bad_run_start_rejected(mut):
    e = fx.run_start(); mut(e)
    assert list(V.iter_errors(e))


@pytest.mark.parametrize("ev", [
    dict(fx.tx(2, 0), cls="BAD_CRC"), dict(fx.tx(2, 0), bytes="ZZ"), dict(fx.tx(2, 0), seq=70000), dict(fx.tx(2, 0), expect="NAK_LEN"),
    dict(fx.outcome(2, 0), outcome="PASS"), dict(fx.rx(2, 0), match="WHATEVER"), {"n": 2, "ev": "unknown_event"}, {"ev": "tx"},
    dict(fx.run_end(5), verdict="PASS"), dict(fx.run_end(5), counts={"BOGUS": 1}), "not an object"])
def test_bad_events_rejected(ev):
    assert list(V.iter_errors(ev))


def test_failure_schema():
    assert not list(FV.iter_errors(fx.failure()))
    for mut in (lambda f: f.pop("tx_bytes"), lambda f: f.update(tx_bytes=""), lambda f: f.update(cls="BAD_CRC"),
                lambda f: f.update(seed=0), lambda f: f.update(extra=1), lambda f: f.update(event_type="CONFORMS")):
        f = fx.failure(); mut(f)
        assert list(FV.iter_errors(f))
    d = fx.failure(); d.update(original_failure_id="synthetic-f1", removed_ranges=[[1, 4]], minimisation_ratio=0.2,
                               replay={"cold": {"R": 5, "k": 5, "class": "DETERMINISTIC"}})
    assert not list(FV.iter_errors(d))


def test_ambiguous_outcome_requires_reason():
    ok = dict(fx.outcome(2, 0x08A5, "AMBIGUOUS"), reason="SEQ_CONTAINS_SYNC")
    assert not list(V.iter_errors(ok))
    assert list(V.iter_errors(fx.outcome(2, 0x08A5, "AMBIGUOUS")))                      # reason mandatory
    assert list(V.iter_errors(dict(ok, reason="WHATEVER")))
    assert not list(V.iter_errors(dict(fx.run_end(5), counts={"AMBIGUOUS": 1})))


def test_manual_tx_extension_events_validate():
    rs = fx.run_start(); rs.update(mode="manual", seed=0, manual_id=1, manual_expect="UNKNOWN", manual_len=14, manual_count=3)
    assert not list(V.iter_errors(rs))
    for mut in (lambda e: e.update(seed=7), lambda e: e.pop("manual_id"), lambda e: e.update(manual_count=101)):
        bad = copy.deepcopy(rs); mut(bad); assert list(V.iter_errors(bad))
    ok = fx.run_start(); ok.update(force_class="EMPTY"); assert not list(V.iter_errors(ok))
    bad = fx.run_start(); bad.update(force_class="BAD_CRC"); assert list(V.iter_errors(bad))        # alias is CLI-only; the log uses the canonical name
    bad = fx.run_start(); bad.update(manual_id=1); assert list(V.iter_errors(bad))
    tx = dict(fx.tx(2, 1), cls="MANUAL", phase="MANUAL", expect="UNKNOWN", manual=True); assert not list(V.iter_errors(tx))
    end = {"n": 9, "ev": "run_end", "packets": 2, "counts": {}, "per_class": {}, "verdict": "COMPLETED", "log_overflow": 0, "hb_overflow": 0, "unconfirmed": 2}
    assert not list(V.iter_errors(end))
