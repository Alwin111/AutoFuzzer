# ST0-01 — Physical inventory (template)
Status: NOT TESTED. Spec §22 ST0-01, §20.1. Master record: `docs/hardware/inventory.csv`.
Pass criterion: all IDs recorded; unknowns remain explicitly BLOCKED. Photos go in `docs/hardware/photos/` and are referenced here.
Record fields (§22): ID, software commit, board SKU/MCU, instrument model/config, operator, UTC timestamp, outcome, reviewer. Unavailable field = UNKNOWN + reason.
Required photos (front and back, markings legible): ESP32 module shield + DevKit; Uno (both sides, MCU, USB chip); Nucleo (sticker, MCU, jumpers CN2/JP5); logic analyzer (body label + software "about"); multimeter (model); buzzer; level-shifter/buffer ICs; resistor values.
