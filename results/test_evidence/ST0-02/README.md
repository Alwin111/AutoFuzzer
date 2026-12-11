# ST0-02 — Independent rail verification (template)
Status: NOT TESTED / BLOCKED on U-02 meter sanity check and INV-01/04/06 identity. Spec §22 ST0-02.
Each board on its OWN USB supply, nothing else connected, DMM DC volts, black lead on that board's GND. One board at a time.
Pass: within the exact board documentation limits (limits UNVERIFIED until datasheet_values.md is filled, U-18). Stop on out-of-range; do not proceed to ST0-03.
Fill `rails.csv`. Photo of meter reading for each row.
