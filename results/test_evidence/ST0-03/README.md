# ST0-03 — Level shifter / divider verification (template)
Status: NOT TESTED / BLOCKED (needs ST0-02 pass, U-18 limits, U-20 Uno identity, a verified 3.3->5 V buffer part per NC-03). Spec §22 ST0-03, HW-02, §10.5.
No DUT GPIO connected to the ESP32 initially. Unpowered: resistance of each divider resistor and shifter pull-up (power OFF, resistance mode). Powered: Uno on its own USB, run level_test firmware (30 s HIGH / 30 s LOW), DMM at the pin side after the divider/shifter. ESP32 not connected to the divider output until the measured value is recorded and within limits.
Pass limits: from datasheet_values.md only (working values 3.4 V target max, 2.5 V min, 0.6*VCC for AVR VIH are UNVERIFIED).
Fill `levels.csv`; photo of circuit and meter for each row. Any out-of-limit value: STOP, fix circuit, repeat.
