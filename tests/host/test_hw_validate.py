"""tools/hw_validate.py: confirmation record + gate, classification, promotion rules. SIM / synthetic inputs only.
No real serial port is ever opened (an autouse fixture makes opening one an error)."""
import copy, json, math, os
import pytest
import hw_validate as hv
import run_matrix as rm


@pytest.fixture(autouse=True)
def no_real_serial(monkeypatch):
    def boom(*a, **k):
        raise AssertionError("a real serial port was opened in a test")
    try:
        import serial
        monkeypatch.setattr(serial, "Serial", boom)
    except ImportError:
        pass
    monkeypatch.setattr(rm, "real_opener", boom)


GOOD = {"ground": "0.3", "rails_ohm": "OL", "uno5": "5.01", "esp3": "3.28", "token": hv.CONFIRM_TOKEN,
        "D4_GPIO26": ("3.1", "3.0"), "D2_GPIO16": ("3.2", "3.1"), "D3_GPIO17": ("3.3", "3.3"), "A4_GPIO21": ("3.3", "3.2"),
        "A5_GPIO22": ("3.3", "3.2"), "D12_GPIO19": ("3.2", "3.1"), "GPIO23_D11": ("3.3", "3.3"), "GPIO18_D13": ("3.3", "3.3"), "GPIO5_D10": ("3.3", "3.3")}


GOOD_NUC = {"ground": "0.3", "r33": "OL", "r53": "OL", "n5": "4.98", "n3": "3.29", "ioref": "3.29", "backfeed": "0.02", "esp3": "3.28",
            "cn2": "ON", "jp5": "U5V", "pull_sda": "3.3k", "pull_scl": "3.3k", "idle_sda": "3.25", "idle_scl": "3.25", "swap": hv.I2C_SWAP_TOKEN,
            "miso": "FITTED_10K", "ident": "id.jpg", "mcu": "STM32F446RET6", "token": hv.CONFIRM_TOKEN,
            "HB_PB5_GPIO26": ("3.1", "3.0"), "PC10_GPIO16": ("3.2", "3.1"), "GPIO17_PC11": ("3.3", "3.3"), "GPIO21_PB9": ("3.3", "3.2"),
            "GPIO22_PB8": ("3.3", "3.2"), "PA6_GPIO19": ("3.2", "3.1"), "GPIO23_PA7": ("3.3", "3.3"), "GPIO18_PA5": ("3.3", "3.3"), "GPIO5_PB6": ("3.3", "3.3")}

TARGETS = ("uno", "nucleo")
# logical line roles -> line id per target (the id names differ, the behaviour is the same)
ROLE = {"uno": dict(hb="D4_GPIO26", urx="D2_GPIO16", utx="D3_GPIO17", sda="A4_GPIO21", scl="A5_GPIO22", miso="D12_GPIO19", mosi="GPIO23_D11"),
        "nucleo": dict(hb="HB_PB5_GPIO26", urx="PC10_GPIO16", utx="GPIO17_PC11", sda="GPIO21_PB9", scl="GPIO22_PB8", miso="PA6_GPIO19", mosi="GPIO23_PA7")}


def role_over(target, **kw):
    """Translate role-keyed line overrides (hb=..., urx=...) to this target's line ids."""
    return {ROLE[target][k]: v for k, v in kw.items()}


def answers(tmp_path, target="uno", **over):
    """Typed answers in prompt order. SYNTHETIC test inputs, not measurements."""
    photo = tmp_path / "w1.jpg"
    photo.write_bytes(b"synthetic photo bytes")
    if target == "nucleo":
        a = copy.deepcopy(GOOD_NUC)
        a.update(over)
        (tmp_path / "id.jpg").write_bytes(b"synthetic identity photo")
        q = ["tester", a.get("rev", "W-TEST"), "synthetic-dmm", a.get("photo", "w1.jpg"), a["ident"], a["mcu"], a["ground"], a["r33"], a["r53"],
             a["n5"], a["n3"], a["ioref"], a["backfeed"], a["esp3"], a["cn2"], a["jp5"],
             a["pull_sda"], a["pull_scl"], a["idle_sda"], a["idle_scl"], a["swap"], a["miso"]]
        for l in hv.LINES_NUCLEO:
            q += list(a[l["id"]])
        q.append(a["token"])
        return q
    a = copy.deepcopy(GOOD)
    a.update(over)
    q = ["tester", a.get("rev", "W-TEST"), "synthetic-dmm", a.get("photo", "w1.jpg"), a["ground"], a["rails_ohm"], a["uno5"], a["esp3"]]
    for l in hv.LINES:
        mx, hi = a[l["id"]]
        q += [mx, hi]
    q.append(a["token"])
    return q


def make_record(tmp_path, now=None, target="uno", **over):
    q = iter(answers(tmp_path, target, **over))
    rec = hv.collect_confirmation(lambda p: next(q), out=lambda *x: None, photo_dirs=[str(tmp_path)], now=now, target=target)
    return hv.seal_record(rec)


# -------------------------------------------------------------------------------------------------- gate
def test_no_record_blocks_everything():
    for p in hv.PROTOCOLS:
        e = hv.evaluate_electrical(None, p)
        assert not e["gate_allowed"] and e["electrical_state"] == "NOT_TESTED"
        with pytest.raises(hv.GateRefused):
            hv.require_gate(None, p)


@pytest.mark.parametrize("target", TARGETS)
def test_good_record_opens_all_gates_and_electrical_verified(tmp_path, target):
    rec = make_record(tmp_path, target=target)
    assert rec["target"] == target
    for p in hv.PROTOCOLS:
        e = hv.evaluate_electrical(rec, p)
        assert e["gate_allowed"], e["reasons"]
        assert e["electrical_state"] == "VERIFIED" and e["target"] == target
    assert rec["photo"]["found"] and len(rec["photo"]["sha256"]) == 64 and rec["tool_written"]
    if target == "nucleo":
        assert rec["identity_photo"]["found"] and len(rec["identity_photo"]["sha256"]) == 64 and rec["mcu_marking"] == "STM32F446RET6"


@pytest.mark.parametrize("target", TARGETS)
@pytest.mark.parametrize("role,proto", [("urx", "uart"), ("hb", "uart"), ("sda", "i2c"), ("scl", "i2c"), ("miso", "spi")])
def test_dut_to_esp_line_over_3v3_blocks_that_protocol_as_safety_failure(tmp_path, target, role, proto):
    line = ROLE[target][role]
    rec = make_record(tmp_path, target=target, **{line: ("5.02", "4.9")})
    e = hv.evaluate_electrical(rec, proto)
    assert not e["gate_allowed"] and e["safety_fail"] and e["electrical_state"] == "FAILED"
    assert any(line in r for r in e["reasons"])


@pytest.mark.parametrize("target", TARGETS)
def test_failure_on_one_protocol_does_not_block_the_others(tmp_path, target):
    rec = make_record(tmp_path, target=target, **role_over(target, urx=("5.0", "4.9")))            # UART RX line unsafe
    assert not hv.evaluate_electrical(rec, "uart")["gate_allowed"]
    assert hv.evaluate_electrical(rec, "i2c")["gate_allowed"] and hv.evaluate_electrical(rec, "spi")["gate_allowed"]


@pytest.mark.parametrize("target", TARGETS)
def test_heartbeat_line_gates_every_protocol(tmp_path, target):
    rec = make_record(tmp_path, target=target, **role_over(target, hb=("5.0", "5.0")))
    assert not any(hv.evaluate_electrical(rec, p)["gate_allowed"] for p in hv.PROTOCOLS)


@pytest.mark.parametrize("target", TARGETS)
def test_unknown_measurement_blocks_only_the_affected_protocol(tmp_path, target):
    rec = make_record(tmp_path, target=target, **role_over(target, miso=("UNKNOWN", "UNKNOWN")))
    assert not hv.evaluate_electrical(rec, "spi")["gate_allowed"]
    assert not hv.evaluate_electrical(rec, "spi")["safety_fail"]       # unknown is not a measured violation
    assert hv.evaluate_electrical(rec, "uart")["gate_allowed"] and hv.evaluate_electrical(rec, "i2c")["gate_allowed"]


@pytest.mark.parametrize("over,needle", [
    (dict(ground="12"), "grounds"), (dict(ground="UNKNOWN"), "grounds"), (dict(rails_ohm="470"), "rails"), (dict(rails_ohm="UNKNOWN"), "isolation"),
    (dict(uno5="3.3", esp3="3.3"), "joined"), (dict(esp3="UNKNOWN"), "rail voltages"), (dict(token="yes"), "attestation"), (dict(photo="nope.jpg"), "photo"),
    (dict(photo="UNKNOWN"), "photo")])
def test_common_preconditions(tmp_path, over, needle):
    rec = make_record(tmp_path, **over)
    for p in hv.PROTOCOLS:
        e = hv.evaluate_electrical(rec, p)
        assert not e["gate_allowed"] and any(needle in r for r in e["reasons"]), e["reasons"]


@pytest.mark.parametrize("over,needle,safety", [
    (dict(ground="12"), "grounds", True), (dict(ground="UNKNOWN"), "grounds", False),
    (dict(r33="470"), "not isolated", True), (dict(r53="2k"), "not isolated", True), (dict(r33="UNKNOWN"), "isolation resistance not measured", False),
    (dict(n5="3.3", esp3="3.3"), "joined", True), (dict(backfeed="2.9"), "back-fed", True), (dict(esp3="UNKNOWN"), "rail voltages", False),
    (dict(n3="3.9"), "Nucleo 3V3", True), (dict(ioref="5.0"), "IOREF", True), (dict(ioref="UNKNOWN"), "rail voltages", False),
    (dict(token="yes"), "attestation", False), (dict(photo="nope.jpg"), "photo", False), (dict(photo="UNKNOWN"), "photo", False),
    (dict(ident="nope.jpg"), "identity photo", False), (dict(ident="UNKNOWN"), "identity photo", False), (dict(mcu="UNKNOWN"), "MCU marking", False),
    (dict(cn2="UNKNOWN"), "CN2", False), (dict(jp5="UNKNOWN"), "JP5", False), (dict(jp5="E5V"), "JP5 is E5V", True), (dict(jp5="NONE"), "JP5 is NONE", True)])
def test_nucleo_common_preconditions(tmp_path, over, needle, safety):
    rec = make_record(tmp_path, target="nucleo", **over)
    for p in hv.PROTOCOLS:
        e = hv.evaluate_electrical(rec, p)
        assert not e["gate_allowed"] and any(needle in r for r in e["reasons"]), e["reasons"]
        assert e["safety_fail"] is safety, e["reasons"]


def test_nucleo_cn2_off_is_advisory_only(tmp_path):
    e = hv.evaluate_electrical(make_record(tmp_path, target="nucleo", cn2="OFF"), "uart")
    assert e["gate_allowed"] and any("CN2" in a for a in e["advisories"])


def test_nucleo_unmeasured_input_pin_blocks_only_that_protocol_even_though_3v3_is_expected(tmp_path):
    rec = make_record(tmp_path, target="nucleo", PC10_GPIO16=("UNKNOWN", "3.2"))
    e = hv.evaluate_electrical(rec, "uart")
    assert not e["gate_allowed"] and not e["safety_fail"]
    assert hv.evaluate_electrical(rec, "spi")["gate_allowed"] and hv.evaluate_electrical(rec, "i2c")["gate_allowed"]


@pytest.mark.parametrize("over,needle,safety", [
    (dict(swap="UNKNOWN"), "wiring-swap", False), (dict(swap="SDA GPIO21 PB8 D15 SCL GPIO22 PB9 D14"), "wiring-swap", False),
    (dict(swap="sda gpio21 pb9 d14 scl gpio22 pb8 d15"), None, False),             # case-insensitive match is accepted
    (dict(pull_sda="UNKNOWN"), "SDA pull-up resistance not measured", False), (dict(pull_scl="OL"), "SCL pull-up", False),
    (dict(pull_sda="9k"), "SDA pull-up", False), (dict(pull_sda="1.8k"), None, False), (dict(pull_scl="1.2k"), "STOP", True),
    (dict(pull_sda="1.7k"), None, False), (dict(idle_sda="2.5"), "SDA idle", False), (dict(idle_scl="UNKNOWN"), "SCL idle level not measured", False),
    (dict(idle_scl="4.9"), "SCL idle", True)])
def test_nucleo_i2c_checks_block_i2c_only(tmp_path, over, needle, safety):
    rec = make_record(tmp_path, target="nucleo", **over)
    e = hv.evaluate_electrical(rec, "i2c")
    if needle is None:
        # 1.5-2 kOhm and 1.7 kOhm sit between the STOP limit and the accepted window: gate stays closed, but not as a safety failure
        if over.get("swap"):
            assert e["gate_allowed"], e["reasons"]
        else:
            assert not e["gate_allowed"] and not e["safety_fail"] and any("outside" in r for r in e["reasons"])
    else:
        assert not e["gate_allowed"] and any(needle in r for r in e["reasons"]), e["reasons"]
        assert e["safety_fail"] is safety
    assert hv.evaluate_electrical(rec, "uart")["gate_allowed"] and hv.evaluate_electrical(rec, "spi")["gate_allowed"]


def test_nucleo_miso_pullup_status(tmp_path):
    e = hv.evaluate_electrical(make_record(tmp_path, target="nucleo", miso="UNKNOWN"), "spi")
    assert not e["gate_allowed"] and any("MISO" in r for r in e["reasons"]) and not e["safety_fail"]
    e = hv.evaluate_electrical(make_record(tmp_path, target="nucleo", miso="NOT_FITTED"), "spi")
    assert e["gate_allowed"] and e["electrical_state"] == "PARTIAL" and any("MISO" in a for a in e["advisories"])


def test_nucleo_ioref_must_be_measured_even_if_everything_else_passes(tmp_path):
    rec = make_record(tmp_path, target="nucleo", ioref="UNKNOWN")
    assert all(not hv.evaluate_electrical(rec, p)["gate_allowed"] for p in hv.PROTOCOLS)


def test_record_target_must_match_requested_target(tmp_path):
    uno, nuc = make_record(tmp_path), make_record(tmp_path, target="nucleo")
    assert not hv.evaluate_electrical(uno, "uart", target="nucleo")["gate_allowed"]
    assert not hv.evaluate_electrical(nuc, "uart", target="uno")["gate_allowed"]
    assert any("target" in r for r in hv.evaluate_electrical(nuc, "uart", target="uno")["reasons"])
    legacy = {k: v for k, v in uno.items() if k not in ("target", "record_sha256", "record_id")}
    assert hv.evaluate_electrical(hv.seal_record(legacy), "uart")["target"] == "uno"       # records without target are Uno records


@pytest.mark.parametrize("target", TARGETS)
def test_tampered_stale_and_wrong_wiring_rev_records_are_refused(tmp_path, target):
    rec = make_record(tmp_path, target=target)
    bad = copy.deepcopy(rec)
    bad["lines"][ROLE[target]["urx"]]["max_v"] = 1.0
    e = hv.evaluate_electrical(bad, "uart")
    assert not e["gate_allowed"] and any("hash" in r for r in e["reasons"])
    old = hv.utc_now() + __import__("datetime").timedelta(hours=30)
    assert any("old" in r for r in hv.evaluate_electrical(rec, "uart", now=old)["reasons"])
    assert any("wiring_rev" in r for r in hv.evaluate_electrical(rec, "uart", wiring_rev="W-OTHER")["reasons"])
    assert hv.evaluate_electrical(rec, "uart", wiring_rev="W-TEST")["gate_allowed"]


@pytest.mark.parametrize("target", TARGETS)
def test_esp_to_dut_margin_does_not_gate_but_electrical_not_verified(tmp_path, target):
    rec = make_record(tmp_path, target=target, **role_over(target, utx=("2.0", "1.9")))        # below 0.6 x 5 V (Uno) / 0.7 x 3.3 V (Nucleo)
    e = hv.evaluate_electrical(rec, "uart")
    assert e["gate_allowed"] and e["electrical_state"] == "FAILED" and not e["safety_fail"]
    rec2 = make_record(tmp_path, target=target, **role_over(target, utx=("UNKNOWN", "UNKNOWN")))
    e2 = hv.evaluate_electrical(rec2, "uart")
    assert e2["gate_allowed"] and e2["electrical_state"] == "PARTIAL"


def test_nucleo_esp_output_high_level_is_fine_at_3v3(tmp_path):
    e = hv.evaluate_electrical(make_record(tmp_path, target="nucleo", GPIO17_PC11=("3.3", "3.2")), "uart")
    assert e["lines"]["GPIO17_PC11"]["state"] == "PASS" and e["electrical_state"] == "VERIFIED"


def test_record_is_written_unique_and_readable(tmp_path):
    rec = make_record(tmp_path)
    r1, p1 = hv.write_record(rec, str(tmp_path / "c"))
    r2, p2 = hv.write_record(rec, str(tmp_path / "c"))
    assert p1 != p2 and os.path.isfile(p1) and os.path.isfile(p2)
    assert hv.record_integrity(hv.load_record(p1))
    got, path = hv.latest_record(str(tmp_path / "c"), "W-TEST")
    assert got and hv.latest_record(str(tmp_path / "c"), "OTHER")[0] is None
    assert hv.latest_record(str(tmp_path / "c"), "W-TEST", "uno")[0] and hv.latest_record(str(tmp_path / "c"), "W-TEST", "nucleo")[0] is None


# -------------------------------------------------------------------------------------------------- transmit guard
class Echo:
    def __init__(self):
        self.w, self.q = [], []
    def write(self, b):
        self.w.append(b.decode().strip())
        v = self.w[-1].split()[0].upper()
        self.q.append(('#{"n":1,"ev":"cli_resp","cmd":"%s","ok":true,"edges":5,"overflow":0}\n' % v).encode())
    def readline(self):
        return self.q.pop(0) if self.q else b""
    def close(self): pass


def test_link_refuses_transmitting_commands_without_gate_and_never_writes_them():
    s = Echo()
    link = hv.ControllerLink(s, gate_ok_fn=lambda: False)
    for c in ("START", "DIAG", "DUTRST", "MODE wiring", "REPLAY 1 cold 5"):
        if c.startswith("MODE"):
            link.exchange(c)                       # configuration only: allowed, but START afterwards is not
            continue
        with pytest.raises(hv.GateRefused):
            link.exchange(c)
    with pytest.raises(hv.GateRefused):
        link.start_run()
    assert "START" not in s.w and "DIAG" not in s.w and "DUTRST" not in s.w
    assert link.exchange("HBRAW")["ok"] and link.exchange("VERSION")["ok"]      # '#'-prefixed idle replies are understood


def test_link_allows_start_only_with_open_gate():
    s = Echo()
    link = hv.ControllerLink(s, gate_ok_fn=lambda: True)
    link.start_run()
    assert s.w == ["START"]


# -------------------------------------------------------------------------------------------------- classification
@pytest.mark.parametrize("outcome,expect,status,reason,terr,hbo,res,det", [
    ("CONFORMS", "ACK", 0, None, None, 0, "PASS", None),
    ("CONFORMS", "NAK_LENGTH", 2, None, None, 0, "REJECTED", "NAK_LENGTH"),
    ("CONFORMS", "NAK_CHECKSUM", 3, None, None, 0, "REJECTED", "NAK_CHECKSUM"),
    ("EXPECTED_SILENCE", "NONE", None, None, None, 0, "REJECTED", "SILENT_DISCARD"),
    ("SILENT_GAP", "ACK", None, None, None, 0, "TIMEOUT", None),
    ("UNEXPECTED_REPLY", "NONE", 0, None, None, 0, "UNEXPECTED_RESPONSE", "UNEXPECTED_REPLY"),
    ("WRONG_STATUS", "ACK", 3, None, None, 0, "UNEXPECTED_RESPONSE", "WRONG_STATUS"),
    ("WRONG_SEQUENCE", "ACK", 0, None, None, 0, "UNEXPECTED_RESPONSE", "WRONG_SEQUENCE"),
    ("TRANSPORT_ERROR", "ACK", None, None, "addr_nack", 0, "COMMUNICATION_ERROR", "addr_nack"),
    ("HEARTBEAT_LOSS", "ACK", None, None, None, 0, "TARGET_HANG", None),
    ("HEARTBEAT_LOSS", "ACK", None, None, None, 3, "UNCONFIRMED", None),
    ("RESET_DETECTED", "ACK", None, None, None, 0, "TARGET_RESET", None),
    ("AMBIGUOUS", "NONE", None, "SEQ_CONTAINS_SYNC", None, 0, "UNCONFIRMED", "AMBIGUOUS:SEQ_CONTAINS_SYNC"),
    ("LOGGER_INVALID", "ACK", None, None, None, 0, "UNCONFIRMED", "LOGGER_INVALID"),
    ("SOMETHING_NEW", "ACK", None, None, None, 0, "UNCONFIRMED", None)])
def test_map_outcome(outcome, expect, status, reason, terr, hbo, res, det):
    r, d = hv.map_outcome(outcome, expect, status, reason, terr, hbo)
    assert r == res and r in hv.RESULT_CLASSES
    if det:
        assert d == det


def test_every_oracle_outcome_is_mapped_to_a_known_class():
    from af_model.oracle import OUTCOMES
    for o in OUTCOMES:
        r, d = hv.map_outcome(o, "ACK")
        assert r in hv.RESULT_CLASSES and d


def test_timeout_is_not_a_crash():
    assert hv.map_outcome("SILENT_GAP", "ACK")[0] == "TIMEOUT"
    assert hv.map_outcome("SILENT_GAP", "ACK")[0] not in ("TARGET_HANG", "TARGET_RESET")


# -------------------------------------------------------------------------------------------------- promotion rules
def ev_full(**kw):
    cats = {c["id"]: {"coverage": hv.COV_FULL, "state": "CLEAN", "complete": True} for c in hv.CATEGORIES}
    d = dict(sim=False, pin_consistency=True, cli_config_accepted=True, version_read=True, firmware_blockers=[], electrical_state="VERIFIED",
             record_id="HWC-x", valid_obs=100, valid_pass=100, min_valid_exchanges=100, runs_with_gate=2, categories=cats, heartbeat_observed=True)
    d.update(kw)
    return d


def levels_status(ev, gate=True, safety_fail=False, tx=True):
    lv = hv.compute_levels(ev)
    return lv, hv.compute_status(lv, gate, ev.get("firmware_blockers") or [], safety_fail, tx)[0]


def test_all_four_verified_is_hardware_verified():
    lv, st = levels_status(ev_full())
    assert all(v["state"] == "VERIFIED" for v in lv.values()) and st == "HARDWARE VERIFIED"


def test_functional_without_electrical_never_reaches_hardware_verified():
    for es in ("NOT_TESTED", "PARTIAL", "FAILED"):
        lv, st = levels_status(ev_full(electrical_state=es))
        assert st == "FUNCTIONAL TESTING COMPLETED" and lv["ELECTRICAL_MEASURED"]["state"] == es


def test_communication_only():
    cats = {c["id"]: {"coverage": hv.COV_PARTIAL, "state": "CLEAN", "complete": False} for c in hv.CATEGORIES}
    lv, st = levels_status(ev_full(categories=cats, electrical_state="PARTIAL"))
    assert st == "COMMUNICATION VERIFIED" and lv["FUNCTIONAL_VERIFIED"]["state"] == "PARTIAL"


def test_one_incomplete_category_blocks_functional():
    ev = ev_full()
    ev["categories"]["invalid_cmd"] = {"coverage": hv.COV_NONE, "state": "NOT_TESTED", "complete": False}
    lv, st = levels_status(ev)
    assert lv["FUNCTIONAL_VERIFIED"]["state"] == "PARTIAL" and st == "COMMUNICATION VERIFIED" and "invalid_cmd" in lv["FUNCTIONAL_VERIFIED"]["why"]


def test_functional_needs_heartbeat_observation():
    lv, st = levels_status(ev_full(heartbeat_observed=None))
    assert lv["FUNCTIONAL_VERIFIED"]["state"] == "PARTIAL" and st == "COMMUNICATION VERIFIED"


def test_communication_needs_all_valid_frames_and_minimum_count():
    assert levels_status(ev_full(valid_pass=99))[0]["COMMUNICATION_VERIFIED"]["state"] == "PARTIAL"            # one lost frame
    assert levels_status(ev_full(valid_obs=40, valid_pass=40))[0]["COMMUNICATION_VERIFIED"]["state"] == "PARTIAL"   # too few
    assert levels_status(ev_full(valid_obs=0, valid_pass=0))[0]["COMMUNICATION_VERIFIED"]["state"] == "NOT_TESTED"
    assert levels_status(ev_full(runs_with_gate=0))[0]["COMMUNICATION_VERIFIED"]["state"] == "PARTIAL"


def test_levels_do_not_promote_each_other():
    lv, st = levels_status(ev_full(electrical_state="VERIFIED", valid_obs=0, valid_pass=0))
    assert lv["ELECTRICAL_MEASURED"]["state"] == "VERIFIED" and lv["COMMUNICATION_VERIFIED"]["state"] == "NOT_TESTED"
    assert lv["FUNCTIONAL_VERIFIED"]["state"] == "PARTIAL" and st == "PARTIALLY VALIDATED"
    lv, st = levels_status(ev_full(electrical_state="NOT_TESTED", pin_consistency=None, cli_config_accepted=None, version_read=False))
    assert lv["CONFIG_VERIFIED"]["state"] == "NOT_TESTED"                      # comm evidence does not create config evidence
    lv2, _ = levels_status(ev_full(pin_consistency=True, cli_config_accepted=None, version_read=False, electrical_state="VERIFIED", valid_obs=0, valid_pass=0))
    assert lv2["CONFIG_VERIFIED"]["state"] == "PARTIAL"


def test_sim_evidence_never_counts_as_hardware():
    lv, st = levels_status(ev_full(sim=True))
    assert lv["COMMUNICATION_VERIFIED"]["state"] == "NOT_TESTED" and lv["FUNCTIONAL_VERIFIED"]["state"] == "NOT_TESTED"
    assert st not in ("HARDWARE VERIFIED", "FUNCTIONAL TESTING COMPLETED", "COMMUNICATION VERIFIED")


def test_blocked_statuses():
    ev = ev_full(electrical_state="NOT_TESTED", valid_obs=0, valid_pass=0)
    assert levels_status(ev, gate=False, tx=False)[1] == "BLOCKED BY HARDWARE"
    assert levels_status(ev_full(), gate=True, safety_fail=True)[1] == "BLOCKED BY HARDWARE"
    ev = ev_full(firmware_blockers=["transport is a stub"], valid_obs=0, valid_pass=0)
    lv, st = levels_status(ev)
    assert st == "BLOCKED BY FIRMWARE" and lv["CONFIG_VERIFIED"]["state"] == "FAILED"
    # hardware gate is reported first when both apply
    assert levels_status(ev, gate=False, tx=False)[1] == "BLOCKED BY HARDWARE"


def test_statuses_are_only_the_six_allowed():
    import itertools
    for es, gate, blk, vo in itertools.product(("NOT_TESTED", "PARTIAL", "VERIFIED", "FAILED"), (True, False), ([], ["x"]), (0, 100)):
        ev = ev_full(electrical_state=es, firmware_blockers=blk, valid_obs=vo, valid_pass=vo)
        assert levels_status(ev, gate=gate, tx=bool(vo))[1] in hv.STATUSES


# -------------------------------------------------------------------------------------------------- misc
@pytest.mark.parametrize("target", TARGETS)
def test_pin_consistency_detects_mismatch(tmp_path, target):
    p = tmp_path / "pins.h"
    p.write_text("constexpr uint8_t I2C_SDA = 21, I2C_SCL = 22;\nconstexpr uint8_t UART_TX2 = 17, UART_RX2 = 15;\nconstexpr uint8_t HEARTBEAT_IN = 26;\n"
                 "constexpr uint8_t SPI_SCK = 18, SPI_MISO = 19, SPI_MOSI = 23, SPI_CS = 5;\n")
    R = ROLE[target]
    res = {c["line"]: c["result"] for c in hv.check_pin_consistency(str(p), target)}
    assert res[R["urx"]] == "MISMATCH" and res[R["utx"]] == "OK" and res[R["sda"]] == "OK"
    assert all(c["result"] == "OK" for c in hv.check_pin_consistency(target=target))                 # the real pins.h
    assert hv.check_pin_consistency(str(tmp_path / "missing.h"), target)[0]["result"] == "UNKNOWN"


@pytest.mark.parametrize("target", TARGETS)
def test_pin_checks_are_labelled_not_electrical(target):
    assert all("NOT electrical" in c["note"] for c in hv.check_pin_consistency(target=target))


def test_firmware_audit_reports_blockers_from_sources(tmp_path):
    root = tmp_path
    for rel, txt in {"firmware/esp32/src/config/board_profile.cpp": '{ BoardId::UNO_R3, "uno", "x", 5000, false, 2, { "uno_uart", "uno_i2c", nullptr, nullptr } },',
                     "firmware/esp32/src/transport/spi_transport.h": "return Status::NOT_IMPLEMENTED;", "firmware/esp32/src/transport/uart_transport.cpp": "ok",
                     "firmware/esp32/src/transport/i2c_transport.cpp": "ok", "firmware/dut/avr/src/main.cpp": "// no s p i here"}.items():
        p = root / rel
        p.parent.mkdir(parents=True, exist_ok=True)
        p.write_text(txt)
    a = hv.firmware_audit(str(root), "uno")
    assert any("stub" in x for x in a["spi"]) and any("no 'uno_spi'" in x for x in a["spi"]) and any("SPI slave" in x for x in a["spi"])
    assert not [x for x in a["uart"] if "stub" in x]


def test_repeat_check():
    mk = lambda b: [{"ev": "tx", "bytes": x} for x in b]
    r = hv.repeat_check([{"key": ("p", "fuzz", 1), "events": mk(["A5", "B6"]), "run_id": "a"}, {"key": ("p", "fuzz", 1), "events": mk(["A5", "B6", "C7"]), "run_id": "b"},
                         {"key": ("p", "fuzz", 2), "events": mk(["A5"]), "run_id": "c"}])
    assert len(r) == 1 and r[0]["identical"] and r[0]["frames_compared"] == 2
    r = hv.repeat_check([{"key": ("p", "fuzz", 1), "events": mk(["A5"]), "run_id": "a"}, {"key": ("p", "fuzz", 1), "events": mk(["A6"]), "run_id": "b"}])
    assert not r[0]["identical"]


def test_write_unique_never_overwrites(tmp_path):
    ps = {hv.write_unique(str(tmp_path), "x", ".json", "%d" % i) for i in range(5)}
    assert len(ps) == 5 and all(os.path.isfile(p) for p in ps)


@pytest.mark.parametrize("target", TARGETS)
def test_plan_files_load_and_are_safe(target):
    for p in hv.PROTOCOLS:
        plan = hv.load_hw_plan(p, None, target)
        assert plan["protocol"] == p and plan["min_valid_exchanges"] == 100 and plan["board"] == target
        assert all(r["mode"] != "wiring" and r["seed"] != 0 for r in plan["runs"])
        cfg = hv.protocol_cfg_for(target)[p]
        assert cfg["profile"] == plan["profile"] and cfg["board"] == plan["board"] and cfg["rate"] == plan["rate"] and cfg["interval_ms"] == plan["interval_ms"]
        seeds = [r["seed"] for r in plan["runs"]]
        assert len(seeds) - len(set(seeds)) == 1                       # exactly the repeat pair shares a seed


def test_gaps_and_categories_are_declared():
    assert {g["id"] for g in hv.FIRMWARE_CLI_GAPS} >= {"GAP-TX", "GAP-INTERVAL", "GAP-CLASS", "GAP-PREFLIGHT"}
    ids = [c["id"] for c in hv.CATEGORIES]
    assert ids == ["valid", "invalid_cmd", "zero_length", "max_length", "oversize", "truncated", "bad_checksum", "repeat", "back_to_back", "random"]
    assert hv.CATEGORY_BY_ID["invalid_cmd"]["coverage"] == hv.COV_NONE


def test_nucleo_profiles_match_the_host_model_and_the_lead_wiring():
    from af_model import profiles as mp
    c = hv.PROTOCOL_CFG_NUCLEO
    assert (c["uart"]["profile"], c["uart"]["rate"]) == ("nucleo_uart_9600", 9600)
    assert (c["spi"]["profile"], c["spi"]["rate"]) == ("nucleo_spi", 100000) and (c["i2c"]["profile"], c["i2c"]["rate"]) == ("nucleo_i2c", 100000)
    assert all(v["profile"] in mp.PROFILES for v in c.values())
    byid = {l["id"]: l for l in hv.LINES_NUCLEO}
    assert byid["GPIO21_PB9"]["gpio"] == 21 and "PB9" in byid["GPIO21_PB9"]["peer"] and byid["GPIO22_PB8"]["gpio"] == 22 and "PB8" in byid["GPIO22_PB8"]["peer"]
    assert byid["HB_PB5_GPIO26"]["gpio"] == 26 and byid["PC10_GPIO16"]["gpio"] == 16 and byid["GPIO17_PC11"]["gpio"] == 17
    assert [byid[i]["gpio"] for i in ("GPIO23_PA7", "PA6_GPIO19", "GPIO18_PA5", "GPIO5_PB6")] == [23, 19, 18, 5]


def test_nucleo_firmware_audit_reads_the_stm32_sources(tmp_path):
    root = tmp_path
    for rel, txt in {"firmware/esp32/src/config/board_profile.cpp": '{ BoardId::NUCLEO, "nucleo", "x", 3300, false, 4,\n { "nucleo_uart", "nucleo_uart_9600", "nucleo_spi", "nucleo_i2c" } },',
                     "firmware/dut/stm32/src/uart_dut.cpp": "// uart", "firmware/dut/stm32/src/spi_dut.cpp": "// spi"}.items():
        p = root / rel
        p.parent.mkdir(parents=True, exist_ok=True)
        p.write_text(txt)
    a = hv.firmware_audit(str(root), "nucleo")
    assert not [x for x in a["uart"] if "profile" in x or "DUT" in x] and not [x for x in a["spi"] if "DUT" in x]
    assert any("no I2C" in x for x in a["i2c"])


def test_instructions_are_target_specific():
    n, u = hv.measurement_instructions(hv.PROTOCOLS, "nucleo"), hv.measurement_instructions(hv.PROTOCOLS, "uno")
    assert "NUCLEO-F446RE" in n and "CN2" in n and "JP5" in n and "IOREF" in n and hv.I2C_SWAP_TOKEN in n and "10 kOhm" in n and "divider" not in n.lower()
    assert "Uno" in u and "CN2" not in u
