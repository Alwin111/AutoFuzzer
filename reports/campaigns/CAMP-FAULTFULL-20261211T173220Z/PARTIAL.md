# PARTIAL campaign - stopped by the user before completion
Seeded-fault matrix, 60 s runs, 10 seeds per cell, DUT with IWDG. Stopped manually.
Completed: UART F1 (10 seeds), UART F2 (10 seeds), UART F3 (8 of 10 seeds).
Not run: UART F3 remainder, UART F4, UART F5, all I2C faults.
`faults/fault_results.json` was not written (the driver writes it only at the end); the per-run controller summaries are in `faults/progress_log.txt` and the raw JSONL per run is in `raw/`.
Do not cite this campaign as a complete matrix. F4 and F5 were not reached.
