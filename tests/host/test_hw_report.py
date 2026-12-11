"""tools/hw_report.py: stored data only; empty => NOT TESTED; SIM bannered."""
import os
import hw_report as hr
import hw_validate as hv
from test_hw_validate import make_record, no_real_serial  # noqa: F401
from test_hw_validate_pipeline import run_proto


def test_empty_store_is_all_not_tested(tmp_path):
    txt = hr.build_report(str(tmp_path))
    for h in "ABCDEF":
        assert "## %s." % h in txt
    assert txt.count("NOT TESTED") >= 6
    for st in hv.STATUSES:
        assert st not in txt
    assert "PASS" not in txt.replace("PASS/", "")


def test_report_from_sim_data_is_bannered_and_has_no_hardware_status(tmp_path, monkeypatch):
    monkeypatch.setattr(hv, "firmware_audit", lambda *a, **k: {"uart": [], "i2c": [], "spi": ["no uno_spi profile (test double)"]})
    rec = make_record(tmp_path)
    res = str(tmp_path / "results" / "simulation" / "hwval")
    hv.write_record(rec, os.path.join(res, hv.CONFIRM_DIR_NAME))
    for proto in ("uart", "spi"):
        s, _, _ = run_proto(tmp_path, proto, rec)
        hv.write_protocol_summary(s, res)
    hv.write_combined([s], res, hv.test_environment(sim=True))
    txt = hr.build_report(res)
    assert "SIM - SYNTHETIC" in txt
    for st in hv.STATUSES:
        assert "| %s |" % st not in txt                       # statuses appear only as sim_status text in rationale, never as the status column
    assert "SIM - NOT A HARDWARE STATUS" in txt
    assert "I2C" in txt and "NOT TESTED" in txt                # i2c has no stored summary
    assert "no uno_spi profile (test double)" in txt           # firmware blocker shown in E
    assert "GAP-TX" in txt and "HEARTBEAT-EDGES" in txt and "NOT electrical" in txt
    assert "HWC-" in txt                                       # confirmation record id in A


def test_report_main_write_never_overwrites(tmp_path, capsys):
    base = str(tmp_path)
    hr.main(["--base", base, "--write"])
    hr.main(["--base", base, "--write"])
    assert len([f for f in os.listdir(tmp_path / "combined") if f.startswith("report_")]) == 2


def _sim_store(tmp_path, target):
    rec = make_record(tmp_path, target=target)
    res = str(tmp_path / "results" / "simulation" / "hwval")
    hv.write_record(rec, os.path.join(res, hv.CONFIRM_DIR_NAME))
    s, _, _ = run_proto(tmp_path, "uart", rec, target=target)
    hv.write_protocol_summary(s, res)
    hv.write_combined([s], res, hv.test_environment(sim=True, target=target))
    return res


def test_report_nucleo_names_target_identity_unverified_and_shows_nucleo_checks(tmp_path):
    txt = hr.build_report(_sim_store(tmp_path, "nucleo"))
    assert "NUCLEO-F446RE (lead-stated, UNVERIFIED until U-06 closes)" in txt
    assert "SIM - SYNTHETIC" in txt and "SIM - NOT A HARDWARE STATUS" in txt
    for needle in ("ST-LINK jumper CN2", "JP5", "IOREF", "wiring-swap", "MISO 10 kOhm", "identity photo", "MCU marking", "PC10_GPIO16", "Nucleo image"):
        assert needle in txt, needle
    assert "Uno evidence" in txt
    for st in hv.STATUSES:
        assert "| %s |" % st not in txt


def test_report_uno_still_names_uno_target(tmp_path):
    txt = hr.build_report(_sim_store(tmp_path, "uno"))
    assert "Arduino Uno R3" in txt and "D2_GPIO16" in txt and "NUCLEO-F446RE (lead" not in txt
