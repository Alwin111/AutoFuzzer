
## DBG-001 — apparent boot-loop in first serial capture (2026-12-10)
- Symptom: first capture (`results/test_evidence/ST0-01/controller_boot_smoke.log`) shows hundreds of ROM `rst:ets` banners before the application banner.
- Hypothesis: artefact of my capture script opening the port with `dtr=False; rts=True` and holding EN low while pyserial toggled lines, not a firmware boot loop.
- Test: three clean captures (open without pulse; two single 100 ms EN pulses), 6 s each.
- Result: exactly 1 `rst:` banner and the application banner `AutoFuzzer fw=0.1.0-dev ... flags=MEASUREMENT` in each. Not reproduced.
- Status: closed as capture artefact; root cause of the first burst not proven (no logged trace of what pyserial did to DTR/RTS). Re-check on first hardware gate run.
