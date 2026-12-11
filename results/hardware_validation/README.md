# results/hardware_validation/

Output tree of `tools/hw_validate.py` (real runs). **This directory ships EMPTY of data.** Nothing here is a result until a human has
performed the measurements and a real run has written it. Simulation output never goes here (it goes to `results/simulation/hwval/`).

```
confirmations/        HWC-<utc>-<hash>.json   human confirmation records written by `hw_validate.py confirm` (typed answers + photo hash + DMM readings)
uart|i2c|spi/
    raw_logs/         <run_id>.link.json      pointer + sha256 to data/raw/<run_id>/ (raw folders are NOT copied or edited)
    failures/         <run_id>_seq<N>.json    one file per anomalous observation (tx bytes, result class, detail)
    replays/          (empty) replay needs a validated DUT reset path (HW-06); not run by this tool
    minimized/        (empty) same
    summaries/        <UTC>_<proto>_summary.json / .csv   per-protocol summary, unique names, never overwritten
combined/             campaign_summary_<UTC>.json / .csv, test_environment_<UTC>.json, report_<UTC>.md
```

Raw runs live in `data/raw/<run folder>/` and `data/MANIFEST.csv` (spec 13.1). Files here only reference run IDs.

Templates (not data): `templates/confirmation_record.TEMPLATE.json`, `templates/summary.TEMPLATE.json`. Procedure: `docs/hardware/validation_procedure.md`.

Target: records, summaries and environment files carry `target` (`nucleo` default, `uno`); files without it are Uno-era. Never pool them. Nucleo identity is 'NUCLEO-F446RE (lead-stated, UNVERIFIED until U-06 closes)'. Templates: `templates/confirmation_record.nucleo.TEMPLATE.json` (Nucleo), `templates/confirmation_record.TEMPLATE.json` (Uno).
