#!/usr/bin/env python3
"""AutoFuzzer hardware-validation runner: UART -> I2C -> SPI against a NUCLEO-F446RE (default, `--target nucleo`) or an Arduino Uno R3 (`--target uno`).

Records every item at FOUR separate evidence levels and never promotes one level on the strength of another:

  CONFIG_VERIFIED         source/configuration agree (pins.h vs the plan, profile exists, controller accepted BOARD/PROTO/PROFILE,
                          VERSION read, firmware capability audit). Says nothing about wires or voltages.
  ELECTRICAL_MEASURED     ONLY from a human confirmation record (typed answers + photo + DMM readings) written by `confirm`.
  COMMUNICATION_VERIFIED  >= N valid VALID-class frames answered ACK with matching sequence in VALID raw runs, gate passed.
  FUNCTIONAL_VERIFIED     every required test category executed with full coverage, enough trials, all outcomes as documented.

Safety gate: nothing that transmits to the DUT (START, DIAG, MODE wiring, DUTRST) is sent until a human confirmation record shows, for
every DUT->ESP32 line of the protocol, a measured maximum <= 3.3 V at the ESP32 pin, common grounds and NOT-joined rails. The Nucleo target
adds identity photo, ST-LINK CN2 / JP5 / IOREF answers, I2C pull-up + wiring-swap checks and the MISO pull-up status (see evaluate_electrical).
Missing / unknown / failed => that protocol is BLOCKED BY HARDWARE; other protocols may continue.

Modes: `--sim` runs a synthetic controller (SIM) and writes ONLY under results/simulation/hwval/. Real runs need `--port` and write
data/raw + data/MANIFEST.csv (spec 13.1) plus summaries under results/hardware_validation/. NOT yet exercised on hardware.

Subcommands: instructions | confirm | audit | run | env.   Exit: 0 ok | 2 usage/plan | 3 gate refused / hardware | 4 operator abort.
"""
from __future__ import annotations

import argparse
import copy
import csv
import datetime as _dt
import hashlib
import json
import math
import os
import platform
import re
import subprocess
import sys
import time

TOOLS = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(TOOLS)
sys.path.insert(0, TOOLS)
import analyze  # noqa: E402
import logger  # noqa: E402
import run_matrix  # noqa: E402

try:
    from af_model import profiles as _model_profiles  # noqa: E402
    from af_model.campaign import generate_campaign  # noqa: E402
    from af_model.frame import Expect  # noqa: E402
except ImportError:  # pragma: no cover
    _model_profiles = None

# ------------------------------------------------------------------------------------------------------------------ vocabulary
LEVELS = ("CONFIG_VERIFIED", "ELECTRICAL_MEASURED", "COMMUNICATION_VERIFIED", "FUNCTIONAL_VERIFIED")
LEVEL_STATES = ("NOT_TESTED", "PARTIAL", "VERIFIED", "FAILED")
RESULT_CLASSES = ("PASS", "REJECTED", "TIMEOUT", "COMMUNICATION_ERROR", "TARGET_RESET", "TARGET_HANG", "UNEXPECTED_RESPONSE", "UNCONFIRMED")
STATUSES = ("HARDWARE VERIFIED", "COMMUNICATION VERIFIED", "FUNCTIONAL TESTING COMPLETED", "PARTIALLY VALIDATED",
            "BLOCKED BY HARDWARE", "BLOCKED BY FIRMWARE")
PROTOCOLS = ("uart", "i2c", "spi")                       # execution order is fixed
MIN_3V3, MAX_3V3 = 3.0, 3.6                              # ESP32 3V3 rail window
MAX_VOLT_INTO_ESP32 = 3.3                                # the lead's limit (spec HW-02 target is 3.4 V; the stricter value is used)
MIN_HIGH_INTO_ESP32 = 2.5                                # spec HW-02: >= 2.5 V when high
UNO_VIH_FRACTION = 0.6                                   # spec HW-02: ESP32->Uno high >= 0.6 x measured Uno VCC
GROUND_MAX_OHM = 1.0
RAIL_ISOLATION_MIN_OHM = 100e3                           # unpowered resistance between Uno 5V and ESP32 3V3 must read open / >= 100 kOhm
CONFIRM_TOKEN = "I MEASURED THESE VALUES"
RECORD_SCHEMA = "hw_confirmation/1"
RECORD_MAX_AGE_H = 24.0
ELECTRICAL_NOTE = "software-observable only; NOT electrical verification"
PHOTO_DIR = os.path.join(REPO, "docs", "hardware", "photos")
HW_RESULTS = os.path.join(REPO, "results", "hardware_validation")
SIM_RESULTS = os.path.join(REPO, "results", "simulation", "hwval")
CONFIRM_DIR_NAME = "confirmations"
TARGETS = ("nucleo", "uno")
DEFAULT_TARGET = "nucleo"
TARGET_IDENTITY = {
    "nucleo": "NUCLEO-F446RE (lead-stated, UNVERIFIED until U-06 closes)",
    "uno": "Arduino Uno R3 (lead-stated plan, UNVERIFIED)",
}
# --- Nucleo-specific limits (working values; STM32 figures from memory, not read from a datasheet)
NUC_RAIL_MIN_V, NUC_RAIL_MAX_V = 3.0, 3.6                # Nucleo 3V3 and IOREF windows
NUC_BACKFEED_MAX_V = 0.5                                 # ESP32 3V3 pin with ONLY the Nucleo powered: must stay ~0 (rails independent)
NUC_VIH_FRACTION = 0.7                                   # ESP32->Nucleo high must be >= 0.7 x measured Nucleo 3V3 (conservative, from memory)
NUC_MAX_FROM_ESP = 3.6                                   # an ESP32 output above this is a fault
PULLUP_MIN_OHM, PULLUP_FAIL_OHM, PULLUP_MAX_OHM = 2e3, 1.5e3, 5e3     # NC-06: Req 2-5 kOhm, STOP < 1.5 kOhm
I2C_IDLE_MIN_V = 2.8                                     # NC-06: idle level with both boards powered
I2C_SWAP_TOKEN = "SDA GPIO21 PB9 D14 SCL GPIO22 PB8 D15"
JP5_OK = "U5V"
CN2_STATES = ("ON", "OFF")
JP5_STATES = ("U5V", "E5V", "NONE", "OTHER")
MISO_PULLUP_STATES = ("FITTED_10K", "NOT_FITTED", "OTHER")

# Wiring of the lead's validation plans (ESP32 GPIO <-> DUT pin). `safety`: a DUT-driven (or DUT-pulled-up) line into an ESP32 pin.
# These lines gate transmission. ESP32->DUT lines are measured for ELECTRICAL_MEASURED only (DUT VIH), they do not gate.
# `dir` keeps the legacy strings: "uno_to_esp" = DUT drives the ESP32 pin, "esp_to_uno" = ESP32 drives the DUT pin (both targets).
# LINES / PROTOCOL_CFG are the UNO tables (legacy names, kept); use lines_for(target) / protocol_cfg_for(target).
LINES = [
    dict(id="D4_GPIO26", uno="D4", esp="HEARTBEAT_IN", gpio=26, dir="uno_to_esp", protocols=["uart", "i2c", "spi"], safety=True,
         what="Uno D4 heartbeat -> ESP32 GPIO26 (needed for liveness in every protocol)"),
    dict(id="D2_GPIO16", uno="D2", esp="UART_RX2", gpio=16, dir="uno_to_esp", protocols=["uart"], safety=True,
         what="Uno D2 (SoftwareSerial TX) -> ESP32 GPIO16 (UART RX2)"),
    dict(id="D3_GPIO17", uno="D3", esp="UART_TX2", gpio=17, dir="esp_to_uno", protocols=["uart"], safety=False,
         what="ESP32 GPIO17 (UART TX2) -> Uno D3 (SoftwareSerial RX)"),
    dict(id="A4_GPIO21", uno="A4", esp="I2C_SDA", gpio=21, dir="bidir", protocols=["i2c"], safety=True,
         what="Uno A4 (SDA) <-> ESP32 GPIO21 (SDA); open-drain bus, idle level set by pull-ups"),
    dict(id="A5_GPIO22", uno="A5", esp="I2C_SCL", gpio=22, dir="bidir", protocols=["i2c"], safety=True,
         what="Uno A5 (SCL) <-> ESP32 GPIO22 (SCL); open-drain bus, idle level set by pull-ups"),
    dict(id="D12_GPIO19", uno="D12", esp="SPI_MISO", gpio=19, dir="uno_to_esp", protocols=["spi"], safety=True,
         what="Uno D12 (MISO) -> ESP32 GPIO19 (MISO)"),
    dict(id="GPIO23_D11", uno="D11", esp="SPI_MOSI", gpio=23, dir="esp_to_uno", protocols=["spi"], safety=False,
         what="ESP32 GPIO23 (MOSI) -> Uno D11"),
    dict(id="GPIO18_D13", uno="D13", esp="SPI_SCK", gpio=18, dir="esp_to_uno", protocols=["spi"], safety=False,
         what="ESP32 GPIO18 (SCK) -> Uno D13"),
    dict(id="GPIO5_D10", uno="D10", esp="SPI_CS", gpio=5, dir="esp_to_uno", protocols=["spi"], safety=False,
         what="ESP32 GPIO5 (CS) -> Uno D10 (SS)"),
]
for _l in LINES:
    _l["peer"] = _l["uno"]
LINE_BY_ID = {l["id"]: l for l in LINES}

LINES_NUCLEO = [
    dict(id="HB_PB5_GPIO26", peer="PB5 (D4)", esp="HEARTBEAT_IN", gpio=26, dir="uno_to_esp", protocols=["uart", "i2c", "spi"], safety=True,
         what="Nucleo PB5 (D4) heartbeat -> ESP32 GPIO26 (needed for liveness in every protocol)"),
    dict(id="PC10_GPIO16", peer="PC10 (USART3_TX)", esp="UART_RX2", gpio=16, dir="uno_to_esp", protocols=["uart"], safety=True,
         what="Nucleo PC10 (USART3_TX) -> ESP32 GPIO16 (UART RX2)"),
    dict(id="GPIO17_PC11", peer="PC11 (USART3_RX)", esp="UART_TX2", gpio=17, dir="esp_to_uno", protocols=["uart"], safety=False,
         what="ESP32 GPIO17 (UART TX2) -> Nucleo PC11 (USART3_RX)"),
    dict(id="GPIO21_PB9", peer="PB9 (D14, I2C1_SDA)", esp="I2C_SDA", gpio=21, dir="bidir", protocols=["i2c"], safety=True,
         what="ESP32 GPIO21 (SDA) <-> Nucleo PB9 (D14); open-drain bus, idle level set by pull-ups (CORRECTED wiring, not PB8)"),
    dict(id="GPIO22_PB8", peer="PB8 (D15, I2C1_SCL)", esp="I2C_SCL", gpio=22, dir="bidir", protocols=["i2c"], safety=True,
         what="ESP32 GPIO22 (SCL) <-> Nucleo PB8 (D15); open-drain bus, idle level set by pull-ups (CORRECTED wiring, not PB9)"),
    dict(id="PA6_GPIO19", peer="PA6 (D12, SPI1_MISO)", esp="SPI_MISO", gpio=19, dir="uno_to_esp", protocols=["spi"], safety=True,
         what="Nucleo PA6 (MISO) -> ESP32 GPIO19 (MISO)"),
    dict(id="GPIO23_PA7", peer="PA7 (D11, SPI1_MOSI)", esp="SPI_MOSI", gpio=23, dir="esp_to_uno", protocols=["spi"], safety=False,
         what="ESP32 GPIO23 (MOSI) -> Nucleo PA7"),
    dict(id="GPIO18_PA5", peer="PA5 (D13, SPI1_SCK, LD2)", esp="SPI_SCK", gpio=18, dir="esp_to_uno", protocols=["spi"], safety=False,
         what="ESP32 GPIO18 (SCK) -> Nucleo PA5 (also the LD2 LED pin)"),
    dict(id="GPIO5_PB6", peer="PB6 (D10, soft CS / EXTI)", esp="SPI_CS", gpio=5, dir="esp_to_uno", protocols=["spi"], safety=False,
         what="ESP32 GPIO5 (CS) -> Nucleo PB6 (GPIO input + EXTI)"),
]

PROTOCOL_CFG_NUCLEO = {
    "uart": dict(board="nucleo", profile="nucleo_uart_9600", iface="uart", rate=9600, interval_ms=100),
    "i2c": dict(board="nucleo", profile="nucleo_i2c", iface="i2c", rate=100000, interval_ms=50),
    "spi": dict(board="nucleo", profile="nucleo_spi", iface="spi", rate=100000, interval_ms=50),
}


def _check_target(target):
    if target not in TARGETS:
        raise ValueError("unknown target %r (expected one of %s)" % (target, ", ".join(TARGETS)))
    return target


def lines_for(target=DEFAULT_TARGET):
    return LINES_NUCLEO if _check_target(target) == "nucleo" else LINES


def protocol_cfg_for(target=DEFAULT_TARGET):
    return PROTOCOL_CFG_NUCLEO if _check_target(target) == "nucleo" else PROTOCOL_CFG


def peer_name(target=DEFAULT_TARGET):
    return "Nucleo" if _check_target(target) == "nucleo" else "Uno"


PROTOCOL_CFG = {
    "uart": dict(board="uno", profile="uno_uart", iface="uart", rate=9600, interval_ms=100),
    "i2c": dict(board="uno", profile="uno_i2c", iface="i2c", rate=100000, interval_ms=50),
    "spi": dict(board="uno", profile="uno_spi", iface="spi", rate=1000000, interval_ms=50),
}

COV_FULL, COV_PARTIAL, COV_NONE = "FULL", "PARTIAL", "NONE"
# Lead's test categories -> controller mutation class. Coverage is what the CURRENT controller CLI can express (no firmware edits).
CATEGORIES = [
    dict(id="valid", cls="VALID", coverage=COV_FULL, how="class VALID (valid_only / fuzz BASELINE)"),
    dict(id="invalid_cmd", cls=None, coverage=COV_NONE,
         how="no class sets CMD outside {0x01,0x02}; BAD_HEADER corrupts SYNC, BAD_LEN corrupts LEN. GAP: needs `TX <hex>`"),
    dict(id="zero_length", cls="EMPTY", coverage=COV_FULL, how="class EMPTY (LEN=0)"),
    dict(id="max_length", cls="MAX_LEN", coverage=COV_FULL, how="class MAX_LEN (LEN = profile max payload)"),
    dict(id="oversize", cls="OVERLENGTH", coverage=COV_FULL, how="class OVERLENGTH (profile overlength_len, bounded by spec 20/19.4)"),
    dict(id="truncated", cls="TRUNCATED", coverage=COV_FULL, how="class TRUNCATED (LEN=12 frame, first 9 bytes sent)"),
    dict(id="bad_checksum", cls="BAD_CHECKSUM", coverage=COV_FULL, how="class BAD_CHECKSUM (checksum bit flipped)"),
    dict(id="repeat", cls=None, coverage=COV_PARTIAL,
         how="only the determinism variant: same seed re-run, tx byte streams compared. GAP: same-frame repeat needs `TX <hex> <count>`"),
    dict(id="back_to_back", cls=None, coverage=COV_PARTIAL,
         how="consecutive frames at the profile interval (100 ms UART / 50 ms I2C,SPI) only. GAP: minimum-gap needs `INTERVAL <ms>`"),
    dict(id="random", cls="RANDOM", coverage=COV_FULL, how="class RANDOM (random valid payload) + MODE random_bytes run"),
]
CATEGORY_BY_ID = {c["id"]: c for c in CATEGORIES}
EXTRA_CLASSES = ("BAD_HEADER", "BAD_LEN", "SEQ_JUMP")    # executed by fuzz runs, recorded, not required by the lead's list

FIRMWARE_CLI_GAPS = [
    dict(id="GAP-TX", command="TX <hex-bytes> [<count>]",
         why="send one operator-specified raw frame (optionally repeated) through the active transport and report the outcome as a "
             "normal tx/rx/outcome event sequence. Needed for: invalid CMD byte, same-frame repeat, exact boundary lengths per request."),
    dict(id="GAP-INTERVAL", command="INTERVAL <ms>",
         why="override profile interval_ms (min 0 = back-to-back) for the next START. Needed for a true back-to-back / minimum-gap test."),
    dict(id="GAP-CLASS", command="CLASS <VALID|EMPTY|MAX_LEN|OVERLENGTH|BAD_CHECKSUM|TRUNCATED|RANDOM|BAD_HEADER|BAD_LEN|SEQ_JUMP>",
         why="force a single mutation class for the next START (MODE fuzz draws classes by phase weights, so per-category trial counts "
             "are only reached statistically)."),
    dict(id="GAP-PREFLIGHT", command="PREFLIGHT <uart|i2c|spi>",
         why="report transport.begin() status and, for I2C, the endTransmission() code of an address probe to 0x10, WITHOUT sending a "
             "test frame. Today the only transport status visible is the first START/DIAG, which transmits and is therefore gated."),
    dict(id="GAP-HBWINDOW", command="HBRAW <window_ms>",
         why="edge count and min/max interval within a window, so heartbeat period can be checked without two timed HBRAW polls."),
    dict(id="GAP-CLI-HASH", command="VERSION (extend)",
         why="add the firmware image sha256 / build id to the VERSION reply so the test environment can record a binary hash, not only git+flags."),
]


class GateRefused(Exception):
    def __init__(self, protocol, reasons):
        super().__init__("transmit to Uno refused for %s: %s" % (protocol, "; ".join(reasons)))
        self.protocol, self.reasons = protocol, reasons


# ------------------------------------------------------------------------------------------------------------------ small helpers
def utc_now():
    return _dt.datetime.now(_dt.timezone.utc)


def stamp(t=None):
    return (t or utc_now()).strftime("%Y%m%dT%H%M%SZ")


def sha256_bytes(b):
    return hashlib.sha256(b).hexdigest()


def canon(obj):
    return json.dumps(obj, sort_keys=True, separators=(",", ":"), ensure_ascii=True).encode()


def write_unique(directory, base, ext, text):
    """Create `<base><ext>`; on collision append _1, _2 .. Never overwrites ('x' mode). Returns the path."""
    os.makedirs(directory, exist_ok=True)
    for k in range(10000):
        p = os.path.join(directory, "%s%s%s" % (base, "" if k == 0 else "_%d" % k, ext))
        try:
            with open(p, "x", newline="\n") as f:
                f.write(text)
            return p
        except FileExistsError:
            continue
    raise RuntimeError("cannot allocate unique file for %s" % base)


def wilson(k, n, z=1.959964):
    if n <= 0:
        return None
    p = k / n
    d = 1 + z * z / n
    c = (p + z * z / (2 * n)) / d
    h = z * math.sqrt(p * (1 - p) / n + z * z / (4 * n * n)) / d
    return (max(0.0, c - h), min(1.0, c + h))


# ------------------------------------------------------------------------------------------------------------------ pin map check
def parse_pins_h(path=None):
    path = path or os.path.join(REPO, "firmware", "esp32", "src", "config", "pins.h")
    out = {}
    with open(path) as f:
        for line in f:
            if line.strip().startswith("constexpr uint8_t"):
                for name, val in re.findall(r"([A-Z][A-Z0-9_]*)\s*=\s*(\d+)", line.split("//")[0]):
                    out[name] = int(val)
    return out


def check_pin_consistency(pins_h=None, target=DEFAULT_TARGET):
    """Compare the plan's ESP32 GPIO per signal with firmware config/pins.h. Software only. -> list of check dicts."""
    try:
        pins = parse_pins_h(pins_h)
    except OSError as e:
        return [dict(id="PINMAP-FILE", result="UNKNOWN", detail="cannot read pins.h: %s" % e, note=ELECTRICAL_NOTE)]
    res = []
    for l in lines_for(target):
        have = pins.get(l["esp"])
        ok = have == l["gpio"]
        res.append(dict(id="PINMAP-%s" % l["id"], line=l["id"], result="OK" if ok else "MISMATCH",
                        detail="plan GPIO%d vs pins.h %s=%s" % (l["gpio"], l["esp"], have), protocols=l["protocols"], note=ELECTRICAL_NOTE))
    return res


def firmware_audit(repo=REPO, target=DEFAULT_TARGET):
    """Static source audit: what the current controller/DUT sources can do per protocol. Pure reading of files. -> {proto: [blockers]}"""
    def rd(*p):
        try:
            with open(os.path.join(repo, *p), errors="replace") as f:
                return f.read()
        except OSError:
            return None
    out = {p: [] for p in PROTOCOLS}
    cfgs = protocol_cfg_for(target)
    bid = "NUCLEO" if target == "nucleo" else "UNO_R3"
    bp = rd("firmware", "esp32", "src", "config", "board_profile.cpp")
    uno_row = ""
    if bp is not None:
        m = re.search(r'\{\s*BoardId::%s.*?\}\s*\},' % bid, bp, re.S)
        uno_row = m.group(0) if m else ""
    else:
        for p in PROTOCOLS:
            out[p].append("cannot read firmware/esp32/src/config/board_profile.cpp")
    for p in PROTOCOLS:
        pid = cfgs[p]["profile"]
        if bp is not None and ('"%s"' % pid) not in uno_row:
            out[p].append("controller firmware has no '%s' profile for board %s (config/board_profile.cpp)" % (pid, cfgs[p]["board"]))
        if _model_profiles is not None and pid not in _model_profiles.PROFILES:
            out[p].append("host model tools/af_model/profiles.py has no '%s' profile" % pid)
        hdr = rd("firmware", "esp32", "src", "transport", "%s_transport.h" % p) or ""
        src = rd("firmware", "esp32", "src", "transport", "%s_transport.cpp" % p) or ""
        if not hdr and not src:
            out[p].append("no %s transport source found" % p)
        elif "NOT_IMPLEMENTED" in hdr + src and "bus_" not in hdr + src:      # heuristic: a bus-backed class (SpiTransport(SpiBus&)) is not a pure stub
            out[p].append("%s transport is a stub (returns NOT_IMPLEMENTED)" % p)
    if target == "uno":
        avr = rd("firmware", "dut", "avr", "src", "main.cpp") or ""
        if "SPI" not in avr.upper():
            out["spi"].append("Uno DUT firmware has no SPI slave build")
    else:
        d = os.path.join(repo, "firmware", "dut", "stm32", "src")
        txt = ""
        if os.path.isdir(d):
            for fn in sorted(os.listdir(d)):
                if fn.endswith((".cpp", ".c", ".h")):
                    txt += (rd("firmware", "dut", "stm32", "src", fn) or "").lower() + "\n" + fn.lower() + "\n"
        for p in PROTOCOLS:
            if not txt:
                out[p].append("no Nucleo DUT firmware sources found (firmware/dut/stm32/src)")
            elif p not in txt:
                out[p].append("Nucleo DUT firmware has no %s build/source (firmware/dut/stm32/src)" % p.upper())
    return out


# ------------------------------------------------------------------------------------------------------------------ human confirmation
def measurement_instructions(protocols=PROTOCOLS, target=DEFAULT_TARGET):
    return _instructions_nucleo(protocols) if _check_target(target) == "nucleo" else _instructions_uno(protocols)


def _instructions_nucleo(protocols=PROTOCOLS):
    L = ["", "=" * 78, "ELECTRICAL PREFLIGHT - NUCLEO-F446RE target (3.3 V both sides; DMM, DC volts; each board on its OWN USB, GND common ONLY)", "=" * 78,
         "The tool cannot measure anything. It only records what YOU type, with hash-checked photos. Without a passing record, no frame is",
         "transmitted to the Nucleo for that protocol (BLOCKED BY HARDWARE). UNKNOWN is legal and blocks only the affected protocol. A measured",
         "violation is a safety failure. Target identity stays UNVERIFIED until U-06 closes: the photos are evidence for the human, not proof.",
         "Every Nucleo limit below is from memory (UM1724 / datasheet not read): verify.", "",
         "Common steps (once):",
         "  P. Photos (save under docs/hardware/photos/, give the filenames; files are sha256-hashed, a missing file is rejected):",
         "       (1) wiring + DMM photo; (2) IDENTITY photo: board sticker AND the MCU marking (expect NUCLEO-F446RE / STM32F446RET6).",
         "     Also type the MCU marking you read.",
         "  G. Grounds: both boards UNPOWERED, ohms between Nucleo GND and ESP32 GND (<= %.1f ohm)." % GROUND_MAX_OHM,
         "  R. Rails NOT joined, both UNPOWERED, ohms mode: (a) Nucleo 3V3 <-> ESP32 3V3, (b) Nucleo 5V <-> ESP32 3V3. Each must read OL or >= 100 kOhm.",
         "     Then power ONLY the Nucleo (own USB): Nucleo 5V pin, Nucleo 3V3 pin, IOREF pin (CN6) vs GND; ESP32 3V3 pin vs GND must stay ~0 V",
         "     (<= %.1f V; the ESP32 is unpowered: anything else means the rails are joined or the I/O lines back-feed it). Nucleo 5V must be >= 1 V" % NUC_BACKFEED_MAX_V,
         "     away from the ESP32 3V3 level once the ESP32 is powered. Nucleo 3V3 and IOREF must read %.1f-%.1f V." % (NUC_RAIL_MIN_V, NUC_RAIL_MAX_V),
         "     Then power the ESP32 from its own USB and read ESP32 3V3 vs GND (%.1f-%.1f V)." % (MIN_3V3, MAX_3V3),
         "  J. Jumpers (typed): ST-LINK jumper CN2 state (ON/OFF) and power jumper JP5 (U5V = powered from its own USB; E5V/NONE block).",
         "  M. Each ESP32 INPUT pin (DUT->ESP32 lines) with the Nucleo powered ALONE, ESP32 end of the wire at the ESP32 pin, DMM MAX hold:",
         "     max_v must be <= %.1f V; high_v >= %.1f V and <= max_v. Measurement is still required even though 3.3 V is expected." % (MAX_VOLT_INTO_ESP32, MIN_HIGH_INTO_ESP32), ""]
    if "i2c" in protocols:
        L += ["  I2C (NC-06 and wiring swap), BEFORE the I2C gate can open:",
              "     - Pull-up: with both boards UNPOWERED, ohms from the SDA net to 3V3 and from the SCL net to 3V3 (OLED fitted, wires connected). Accept",
              "       %.0f-%.0f kOhm; < %.1f kOhm is a safety failure (STOP); open/unmeasured blocks I2C." % (PULLUP_MIN_OHM / 1e3, PULLUP_MAX_OHM / 1e3, PULLUP_FAIL_OHM / 1e3),
              "     - Idle level: both boards powered, bus idle: SDA and SCL vs GND must be >= %.1f V." % I2C_IDLE_MIN_V,
              "     - Wiring swap: confirm by looking at the wires that GPIO21 (SDA) goes to PB9 (D14) and GPIO22 (SCL) goes to PB8 (D15) (the lead's",
              "       original table had them swapped). Type exactly:  %s   (anything else blocks I2C)." % I2C_SWAP_TOKEN, ""]
    if "spi" in protocols:
        L += ["  SPI: MISO (Nucleo PA6 -> GPIO19) 10 kOhm pull-up to ESP32 3V3 (spec A6): type FITTED_10K / NOT_FITTED / OTHER (UNKNOWN blocks SPI;",
              "     NOT_FITTED/OTHER cannot reach ELECTRICAL VERIFIED). PA5 (SCK) also drives LD2: note the idle level on SCK.", ""]
    L.append("Per line:")
    for p in protocols:
        L.append("Protocol %s:" % p.upper())
        for l in LINES_NUCLEO:
            if p in l["protocols"] and (l["safety"] or l["dir"] != "uno_to_esp"):
                if l["dir"] == "esp_to_uno":
                    L.append("  - %-13s %s\n      measure at the NUCLEO pin %s with the ESP32 driving it high: expect >= %.1f x Nucleo 3V3; record max_v/high_v"
                             % (l["id"], l["what"], l["peer"], NUC_VIH_FRACTION))
                else:
                    L.append("  - %-13s %s\n      red probe on ESP32 pin GPIO%d (ESP32 side), black on GND; Nucleo powered alone; MAX hold; record max_v and high_v%s"
                             % (l["id"], l["what"], l["gpio"], "  [GATES transmission]" if l["safety"] else ""))
    L += ["", "Then run:  python tools/hw_validate.py confirm --target nucleo   and type the readings. Typed token: '%s'." % CONFIRM_TOKEN, "=" * 78]
    return "\n".join(L)


def _instructions_uno(protocols=PROTOCOLS):
    L = ["", "=" * 78, "ELECTRICAL PREFLIGHT - what to measure and where (DMM, DC volts; ALL boards on their OWN USB, grounds common)", "=" * 78,
         "The tool cannot measure anything. It only records what YOU type, with a photo of the DMM/wiring. Without a passing record,",
         "no frame is transmitted to the Uno for that protocol (BLOCKED BY HARDWARE).",
         "", "WARNING: the plan wires 'grounds only' between the boards (no divider, no level shifter). An Uno output is 5 V logic; a",
         "direct wire into an ESP32 GPIO will read ~5 V and the line will FAIL this check. Measure with the ESP32 END OF THE WIRE",
         "DISCONNECTED first (wire end free or its ESP32 header pin empty). If any Uno->ESP32 reading is above 3.3 V: STOP, do not connect it.", "",
         "Common steps (once):",
         "  G. Grounds: both boards UNPOWERED, DMM continuity/ohms between Uno GND and ESP32 GND. Enter the ohms (<= %.1f)." % GROUND_MAX_OHM,
         "  R. Rails NOT joined: both boards UNPOWERED, DMM ohms between the Uno 5V pin and the ESP32 3V3 pin. Must read open (OL) or",
         "     >= 100 kOhm. NEVER use ohms mode on a powered board. Then power each board from its own USB and read:",
         "       Uno 5V pin vs GND (V)   and   ESP32 3V3 pin vs GND (V). The two must differ (a joined rail reads one value).",
         "  P. Photo: one sharp photo showing the DMM display, the probe positions and the wiring. Save it under docs/hardware/photos/",
         "     and give its filename. (The tool hashes the file; a missing file is rejected.)", "",
         "Per line (MAX: use the DMM Min/Max hold, Uno running its DUT sketch, observe >= 30 s incl. boot and a reply burst):",
         "  max_v  = highest steady/peak DC level seen at the ESP32 pin side   (<= 3.3 V required for Uno->ESP32 lines)",
         "  high_v = steady level with the line driven HIGH                      (>= 2.5 V and <= max_v)",
         "  Heartbeat D4 toggles every 100 ms: do not use the average reading; use MAX hold. Prefer firmware/tools/level_test/uno (30 s H / 30 s L).", ""]
    for p in protocols:
        L.append("Protocol %s:" % p.upper())
        for l in LINES:
            if p in l["protocols"] and (l["safety"] or l["dir"] != "uno_to_esp"):
                if l["dir"] == "esp_to_uno":
                    L.append("  - %-11s %s\n      measure at the UNO pin %s with the ESP32 driving it high: expect >= %.1f x Uno 5V reading; record max_v/high_v"
                             % (l["id"], l["what"], l["uno"], UNO_VIH_FRACTION))
                else:
                    L.append("  - %-11s %s\n      red probe on ESP32 pin GPIO%d (ESP32 side of the wire), black on common GND; MAX hold; record max_v and high_v%s"
                             % (l["id"], l["what"], l["gpio"], "  [GATES transmission]" if l["safety"] else ""))
    L += ["", "Then run:  python tools/hw_validate.py confirm   and type the readings (it asks for a wiring revision label). Typed token: '%s'." % CONFIRM_TOKEN, "=" * 78]
    return "\n".join(L)


def _num(s):
    s = str(s).strip().lower().replace("v", "").replace("ohm", "").replace("ω", "").strip()
    return float(s)


def _res_ohm(s):
    """'OL' / 'open' -> inf ; '4.7k' / '2M' / '0.4' -> ohms."""
    t = str(s).strip().lower().replace("ohm", "").replace("ω", "").strip()
    if t in ("ol", "open", "inf", "overload"):
        return math.inf
    mult = {"k": 1e3, "m": 1e6}.get(t[-1:], 1.0)
    return float(t[:-1] if t[-1:] in ("k", "m") else t) * mult


def _ask(input_fn, out, prompt, conv=None, allow_unknown=True):
    """Typed answer; 'UNKNOWN' (or blank) is a legal answer and is stored as None. Conversion errors re-ask."""
    while True:
        try:
            raw = input_fn(prompt + " > ").strip()
        except EOFError:
            raise run_matrix.OperatorAbort("no operator input (EOF) at: %s" % prompt)
        if raw.upper() == "ABORT":
            raise run_matrix.OperatorAbort("operator typed ABORT")
        if raw == "" or raw.upper() == "UNKNOWN":
            if allow_unknown:
                return None
            out("an answer is required")
            continue
        if conv is None:
            return raw
        try:
            return conv(raw)
        except ValueError:
            out("not understood: %r" % raw)


def _ask_photo(input_fn, out, photo_dirs, prompt):
    pf = _ask(input_fn, out, prompt)
    photo = {"filename": pf, "found": False, "sha256": None, "path": None}
    if pf:
        for c in [pf] + [os.path.join(d, pf) for d in photo_dirs]:
            if os.path.isfile(c):
                photo.update(found=True, path=os.path.abspath(c), sha256=logger.sha256_file(c))
                break
        if not photo["found"]:
            out("WARNING: photo file not found in %s - the record will NOT pass the gate until it exists" % photo_dirs)
    return photo


def _choice(allowed):
    def conv(raw):
        v = raw.strip().upper().replace(" ", "")
        if v not in allowed:
            raise ValueError(raw)
        return v
    return conv


def collect_confirmation(input_fn=input, out=print, photo_dirs=None, now=None, protocols=PROTOCOLS, target=DEFAULT_TARGET):
    """Interactive. Returns the record dict (not yet written). Only typed answers + file facts the tool computes itself."""
    _check_target(target)
    photo_dirs = photo_dirs or [PHOTO_DIR, os.getcwd()]
    out(measurement_instructions(protocols, target))
    rec = {"schema": RECORD_SCHEMA, "tool_written": True, "target": target, "utc": (now or utc_now()).strftime("%Y-%m-%dT%H:%M:%SZ"),
           "entered_by": "typed answers via tools/hw_validate.py confirm"}
    rec["operator"] = _ask(input_fn, out, "operator name")
    rec["wiring_rev"] = _ask(input_fn, out, "wiring revision label (e.g. W1-GROUNDS-ONLY)")
    rec["dmm_model"] = _ask(input_fn, out, "DMM make/model")
    rec["photo"] = _ask_photo(input_fn, out, photo_dirs, "photo filename (DMM + probes + wiring)")
    if target == "nucleo":
        return _collect_nucleo(rec, input_fn, out, photo_dirs, protocols)
    g = _ask(input_fn, out, "G. ohms Uno GND <-> ESP32 GND (both unpowered)", _res_ohm)
    rec["grounds"] = {"continuity_ohm": None if g is None else (None if math.isinf(g) else g), "open_circuit": g is not None and math.isinf(g)}
    r = _ask(input_fn, out, "R. ohms Uno 5V <-> ESP32 3V3 (both unpowered; OL = open)", _res_ohm)
    u5 = _ask(input_fn, out, "R. Uno 5V pin vs GND, powered (V)", _num)
    e3 = _ask(input_fn, out, "R. ESP32 3V3 pin vs GND, powered (V)", _num)
    rec["rails"] = {"resistance_5v_3v3_ohm": None if r is None else ("OL" if math.isinf(r) else r), "uno_5v_v": u5, "esp_3v3_v": e3}
    _collect_lines(rec, input_fn, out, protocols, "uno")
    return _attest(rec, input_fn, out)


def _collect_lines(rec, input_fn, out, protocols, target):
    lines = {}
    for l in lines_for(target):
        if not any(p in l["protocols"] for p in protocols):
            continue
        out("\nline %s: %s" % (l["id"], l["what"]))
        mx = _ask(input_fn, out, "  %s max_v (V, MAX hold) [UNKNOWN allowed]" % l["id"], _num)
        hi = _ask(input_fn, out, "  %s high_v (V, steady HIGH) [UNKNOWN allowed]" % l["id"], _num)
        lines[l["id"]] = {"max_v": mx, "high_v": hi, "measured_at": ("ESP32 pin GPIO%d" % l["gpio"]) if l["dir"] != "esp_to_uno" else ("%s pin %s" % (peer_name(target), l["peer"]))}
        if target == "nucleo" and l["dir"] != "esp_to_uno":
            lines[l["id"]]["condition"] = "Nucleo powered alone, ESP32 pin end of the wire"
    rec["lines"] = lines


def _attest(rec, input_fn, out):
    tok = _ask(input_fn, out, "type exactly '%s' to attest these are your own DMM readings" % CONFIRM_TOKEN)
    rec["attestation_token_ok"] = tok == CONFIRM_TOKEN
    rec["typed_attestation"] = tok
    return rec


def _ohm_or_none(g):
    return None if g is None else ("OL" if math.isinf(g) else g)


def _collect_nucleo(rec, input_fn, out, photo_dirs, protocols):
    """Nucleo prompt order: identity photo, MCU marking, ground ohms, rail ohms (3V3-3V3, 5V-3V3), Nucleo 5V/3V3/IOREF, ESP32 3V3 back-feed
    (Nucleo alone), ESP32 3V3 powered, CN2, JP5, [i2c: SDA/SCL pull-up ohms, SDA/SCL idle V, swap token], [spi: MISO pull-up status], lines, token."""
    rec["identity_photo"] = _ask_photo(input_fn, out, photo_dirs, "IDENTITY photo filename (board sticker + MCU marking)")
    rec["mcu_marking"] = _ask(input_fn, out, "MCU marking as read (e.g. STM32F446RET6)")
    g = _ask(input_fn, out, "G. ohms Nucleo GND <-> ESP32 GND (both unpowered)", _res_ohm)
    rec["grounds"] = {"continuity_ohm": None if g is None else (None if math.isinf(g) else g), "open_circuit": g is not None and math.isinf(g)}
    r33 = _ask(input_fn, out, "R. ohms Nucleo 3V3 <-> ESP32 3V3 (both unpowered; OL = open)", _res_ohm)
    r53 = _ask(input_fn, out, "R. ohms Nucleo 5V <-> ESP32 3V3 (both unpowered; OL = open)", _res_ohm)
    n5 = _ask(input_fn, out, "R. Nucleo 5V pin vs GND, Nucleo alone powered (V)", _num)
    n3 = _ask(input_fn, out, "R. Nucleo 3V3 pin vs GND, Nucleo alone powered (V)", _num)
    io = _ask(input_fn, out, "R. Nucleo IOREF pin vs GND, Nucleo alone powered (V)", _num)
    bf = _ask(input_fn, out, "R. ESP32 3V3 pin vs GND with ONLY the Nucleo powered (V, expect ~0)", _num)
    e3 = _ask(input_fn, out, "R. ESP32 3V3 pin vs GND, ESP32 powered from its own USB (V)", _num)
    rec["rails"] = {"resistance_n3v3_e3v3_ohm": _ohm_or_none(r33), "resistance_n5v_e3v3_ohm": _ohm_or_none(r53), "nucleo_5v_v": n5, "nucleo_3v3_v": n3,
                    "ioref_v": io, "esp_3v3_backfeed_v": bf, "esp_3v3_v": e3}
    rec["jumpers"] = {"cn2": _ask(input_fn, out, "ST-LINK jumper CN2 state (ON/OFF)", _choice(CN2_STATES)),
                      "jp5": _ask(input_fn, out, "power jumper JP5 (U5V/E5V/NONE/OTHER)", _choice(JP5_STATES))}
    if "i2c" in protocols:
        sd = _ask(input_fn, out, "I2C. ohms SDA net -> ESP32 3V3 (unpowered; OL = open)", _res_ohm)
        sc = _ask(input_fn, out, "I2C. ohms SCL net -> ESP32 3V3 (unpowered; OL = open)", _res_ohm)
        si = _ask(input_fn, out, "I2C. SDA idle level, both boards powered (V)", _num)
        ci = _ask(input_fn, out, "I2C. SCL idle level, both boards powered (V)", _num)
        sw = _ask(input_fn, out, "I2C. wiring confirmation, type '%s'" % I2C_SWAP_TOKEN)
        rec["i2c"] = {"sda_pullup_ohm": _ohm_or_none(sd), "scl_pullup_ohm": _ohm_or_none(sc), "sda_idle_v": si, "scl_idle_v": ci,
                      "swap_confirmation_typed": sw}
    if "spi" in protocols:
        rec["spi"] = {"miso_pullup": _ask(input_fn, out, "SPI. MISO 10 kOhm pull-up status (FITTED_10K/NOT_FITTED/OTHER)", _choice(MISO_PULLUP_STATES))}
    _collect_lines(rec, input_fn, out, protocols, "nucleo")
    return _attest(rec, input_fn, out)


def seal_record(rec):
    rec = dict(rec)
    rec.pop("record_sha256", None)
    rec["record_id"] = "HWC-" + re.sub(r"[^0-9A-Za-z]", "", rec["utc"]) + "-" + sha256_bytes(canon(rec))[:8]
    rec["record_sha256"] = sha256_bytes(canon(rec))
    return rec


def write_record(rec, directory):
    rec = seal_record(rec)
    p = write_unique(directory, rec["record_id"], ".json", json.dumps(rec, indent=1, sort_keys=True) + "\n")
    return rec, p


def load_record(path):
    with open(path) as f:
        rec = json.load(f)
    return rec


def latest_record(directory, wiring_rev=None, target=None):
    if not os.path.isdir(directory):
        return None, None
    best = None
    for fn in sorted(os.listdir(directory)):
        if fn.endswith(".json"):
            p = os.path.join(directory, fn)
            try:
                r = load_record(p)
            except (OSError, ValueError):
                continue
            if r.get("schema") == RECORD_SCHEMA and (wiring_rev is None or r.get("wiring_rev") == wiring_rev) \
                    and (target is None or (r.get("target") or "uno") == target):
                best = (r, p)
    return best if best else (None, None)


def record_integrity(rec):
    if not rec:
        return False
    body = dict(rec)
    h = body.pop("record_sha256", None)
    return h is not None and h == sha256_bytes(canon(body))


def _isnum(x):
    return isinstance(x, (int, float)) and not isinstance(x, bool) and math.isfinite(x)


def _nucleo_rails_and_extras(rec, protocol, reasons, adv, fails):
    """Nucleo-only preconditions. Returns (n3 reference voltage or None, extra_not_verified flag)."""
    not_verified = False
    idp = rec.get("identity_photo") or {}
    if not idp.get("filename") or not idp.get("found") or not idp.get("sha256"):
        reasons.append("identity photo (sticker / MCU marking) missing or file not found")
    if not rec.get("mcu_marking"):
        reasons.append("MCU marking not typed")
    rl = rec.get("rails") or {}
    for key, nm in (("resistance_n3v3_e3v3_ohm", "Nucleo 3V3 <-> ESP32 3V3"), ("resistance_n5v_e3v3_ohm", "Nucleo 5V <-> ESP32 3V3")):
        rr = rl.get(key)
        if rr is None:
            reasons.append("%s isolation resistance not measured" % nm)
        elif not (rr == "OL" or (_isnum(rr) and rr >= RAIL_ISOLATION_MIN_OHM)):
            reasons.append("5V/3V3 rails not isolated: %s unpowered resistance %r (need OL or >= 100 kOhm)" % (nm, rr))
            fails.append("rails")
    n5, n3, io, bf, e3 = (rl.get(k) for k in ("nucleo_5v_v", "nucleo_3v3_v", "ioref_v", "esp_3v3_backfeed_v", "esp_3v3_v"))
    if not all(_isnum(x) for x in (n5, n3, io, bf, e3)):
        reasons.append("rail voltages not measured (Nucleo 5V/3V3/IOREF, ESP32 3V3 back-feed and powered)")
    else:
        if abs(n5 - e3) < 1.0:
            reasons.append("Nucleo 5V (%.2f V) and ESP32 3V3 (%.2f V) read the same -> rails may be joined" % (n5, e3))
            fails.append("rails")
        if bf > NUC_BACKFEED_MAX_V:
            reasons.append("ESP32 3V3 reads %.2f V with only the Nucleo powered (> %.1f V): rails joined or back-fed" % (bf, NUC_BACKFEED_MAX_V))
            fails.append("rails")
        if not (MIN_3V3 <= e3 <= MAX_3V3):
            reasons.append("ESP32 3V3 rail %.2f V outside %.1f-%.1f V" % (e3, MIN_3V3, MAX_3V3))
            fails.append("rails")
        if not (NUC_RAIL_MIN_V <= n3 <= NUC_RAIL_MAX_V):
            reasons.append("Nucleo 3V3 rail %.2f V outside %.1f-%.1f V" % (n3, NUC_RAIL_MIN_V, NUC_RAIL_MAX_V))
            fails.append("rails")
        if not (NUC_RAIL_MIN_V <= io <= NUC_RAIL_MAX_V):
            reasons.append("IOREF %.2f V outside %.1f-%.1f V: Nucleo I/O is not 3.3 V, do not wire" % (io, NUC_RAIL_MIN_V, NUC_RAIL_MAX_V))
            fails.append("ioref")
        if n5 < 4.5 or n5 > 5.5:
            adv.append("Nucleo 5V rail %.2f V outside 4.5-5.5 V" % n5)
    jp = rec.get("jumpers") or {}
    if jp.get("cn2") not in CN2_STATES:
        reasons.append("ST-LINK jumper CN2 state not answered")
    elif jp["cn2"] == "OFF":
        adv.append("CN2 OFF: ST-LINK disconnected from the on-board target (state of the DUT image unknown)")
    if jp.get("jp5") not in JP5_STATES:
        reasons.append("power jumper JP5 state not answered")
    elif jp["jp5"] != JP5_OK:
        reasons.append("JP5 is %s (need %s: Nucleo powered from its own USB)" % (jp["jp5"], JP5_OK))
        fails.append("jp5")
    if protocol == "i2c":
        i2 = rec.get("i2c") or {}
        sw = re.sub(r"[^A-Z0-9]+", " ", str(i2.get("swap_confirmation_typed") or "").upper()).strip()
        if sw != I2C_SWAP_TOKEN:
            reasons.append("I2C wiring-swap confirmation (GPIO21->PB9/D14, GPIO22->PB8/D15) not typed correctly")
        for key, nm in (("sda_pullup_ohm", "SDA"), ("scl_pullup_ohm", "SCL")):
            v = i2.get(key)
            if v is None:
                reasons.append("I2C %s pull-up resistance not measured (NC-06)" % nm)
            elif v == "OL" or not _isnum(v) or v > PULLUP_MAX_OHM:
                reasons.append("I2C %s pull-up %r to 3V3 is open or > %.0f kOhm (NC-06: floating/weak bus)" % (nm, v, PULLUP_MAX_OHM / 1e3))
            elif v < PULLUP_FAIL_OHM:
                reasons.append("I2C %s pull-up %.0f ohm < %.1f kOhm (NC-06 STOP)" % (nm, v, PULLUP_FAIL_OHM / 1e3))
                fails.append("i2c_pullup")
            elif v < PULLUP_MIN_OHM:
                reasons.append("I2C %s pull-up %.0f ohm outside %.0f-%.0f kOhm" % (nm, v, PULLUP_MIN_OHM / 1e3, PULLUP_MAX_OHM / 1e3))
        for key, nm in (("sda_idle_v", "SDA"), ("scl_idle_v", "SCL")):
            v = i2.get(key)
            if not _isnum(v):
                reasons.append("I2C %s idle level not measured (NC-06)" % nm)
            elif v < I2C_IDLE_MIN_V:
                reasons.append("I2C %s idle level %.2f V < %.1f V (NC-06)" % (nm, v, I2C_IDLE_MIN_V))
            elif v > NUC_RAIL_MAX_V:
                reasons.append("I2C %s idle level %.2f V > %.1f V" % (nm, v, NUC_RAIL_MAX_V))
                fails.append("i2c_idle")
    if protocol == "spi":
        mp = (rec.get("spi") or {}).get("miso_pullup")
        if mp not in MISO_PULLUP_STATES:
            reasons.append("MISO 10 kOhm pull-up status not answered")
        elif mp != "FITTED_10K":
            adv.append("MISO pull-up status %s (spec A6 wants 10 kOhm): ELECTRICAL cannot be VERIFIED" % mp)
            not_verified = True
    return (n3 if _isnum(n3) else None), not_verified


def evaluate_electrical(rec, protocol, now=None, max_age_h=RECORD_MAX_AGE_H, wiring_rev=None, target=None):
    """Pure function. -> dict(gate_allowed, electrical_state, safety_fail, reasons[], advisories[], lines{id:{state,...}}).
    gate_allowed depends ONLY on safety items: record valid/fresh/attested/photo, grounds, rails, Uno->ESP32 lines of this protocol.
    electrical_state (the ELECTRICAL_MEASURED level) additionally needs the ESP32->Uno lines and the 2.5 V high-level margin.
    safety_fail = a measured value violates a limit (as opposed to a missing value, which only closes the gate)."""
    reasons, adv, fails = [], [], []
    rec_target = (rec or {}).get("target") or ("uno" if rec else None)        # records without a target field predate the Nucleo switch: Uno
    tgt = _check_target(target or rec_target or DEFAULT_TARGET)
    res = {"target": tgt, "gate_allowed": False, "electrical_state": "NOT_TESTED", "safety_fail": False, "reasons": reasons, "advisories": adv, "lines": {},
           "record_id": None}
    if not rec:
        reasons.append("no human confirmation record")
        return res
    res["record_id"] = rec.get("record_id")
    if rec_target != tgt:
        reasons.append("record is for target %r, requested %r" % (rec_target, tgt))
        return res
    if rec.get("schema") != RECORD_SCHEMA or not rec.get("tool_written"):
        reasons.append("record not written by this tool / wrong schema")
    if not record_integrity(rec):
        reasons.append("record hash mismatch (edited after writing?)")
    if not rec.get("attestation_token_ok") or rec.get("typed_attestation") != CONFIRM_TOKEN:
        reasons.append("typed attestation missing")
    if not rec.get("wiring_rev"):
        reasons.append("wiring_rev unknown")
    elif wiring_rev is not None and rec.get("wiring_rev") != wiring_rev:
        reasons.append("wiring_rev %r != requested %r (wiring change => repeat measurements)" % (rec.get("wiring_rev"), wiring_rev))
    try:
        age = ((now or utc_now()) - _dt.datetime.strptime(rec["utc"], "%Y-%m-%dT%H:%M:%SZ").replace(tzinfo=_dt.timezone.utc)).total_seconds() / 3600
        if age > max_age_h:
            reasons.append("record is %.1f h old (> %.0f h)" % (age, max_age_h))
        if age < -0.1:
            reasons.append("record timestamp is in the future")
    except (KeyError, ValueError):
        reasons.append("record timestamp unreadable")
    ph = rec.get("photo") or {}
    if not ph.get("filename") or not ph.get("found") or not ph.get("sha256"):
        reasons.append("photo filename missing or file not found")
    gr = rec.get("grounds") or {}
    g = gr.get("continuity_ohm")
    if not _isnum(g):
        reasons.append("grounds continuity not measured")
    elif g > GROUND_MAX_OHM:
        reasons.append("grounds not common (%.2f ohm > %.1f)" % (g, GROUND_MAX_OHM))
        fails.append("grounds")
    extra_not_verified = False
    if tgt == "uno":
        rl = rec.get("rails") or {}
        r5, r3, rr = rl.get("uno_5v_v"), rl.get("esp_3v3_v"), rl.get("resistance_5v_3v3_ohm")
        if rr is None:
            reasons.append("5V<->3V3 isolation resistance not measured")
        elif not (rr == "OL" or (_isnum(rr) and rr >= RAIL_ISOLATION_MIN_OHM)):
            reasons.append("5V/3V3 rails not isolated (unpowered resistance %r; need OL or >= 100 kOhm)" % (rr,))
            fails.append("rails")
        if not (_isnum(r5) and _isnum(r3)):
            reasons.append("rail voltages not measured")
        else:
            if abs(r5 - r3) < 1.0:
                reasons.append("Uno 5V (%.2f V) and ESP32 3V3 (%.2f V) read the same -> rails may be joined" % (r5, r3))
                fails.append("rails")
            if r3 > 3.6 or r3 < 3.0:
                reasons.append("ESP32 3V3 rail %.2f V outside 3.0-3.6 V" % r3)
                fails.append("rails")
            if r5 < 4.5 or r5 > 5.5:
                adv.append("Uno 5V rail %.2f V outside 4.5-5.5 V" % r5)
        vref, vih_frac, out_max = r5, UNO_VIH_FRACTION, 5.5
    else:
        vref, extra_not_verified = _nucleo_rails_and_extras(rec, protocol, reasons, adv, fails)
        vih_frac, out_max = NUC_VIH_FRACTION, NUC_MAX_FROM_ESP
    r5 = vref
    nonsafety_bad, margin_bad = False, False
    for l in lines_for(tgt):
        if protocol not in l["protocols"]:
            continue
        m = (rec.get("lines") or {}).get(l["id"]) or {}
        mx, hi = m.get("max_v"), m.get("high_v")
        st, why = "PASS", ""
        if l["dir"] == "esp_to_uno":
            if not (_isnum(mx) and _isnum(hi)):
                st, why = "UNKNOWN", "not measured at the Uno pin"
            elif _isnum(r5) and hi < vih_frac * r5:
                st, why = "FAIL_MARGIN", "high %.2f V < %.1f x %s VCC %.2f V" % (hi, vih_frac, peer_name(tgt), r5)
            elif mx > out_max:
                st, why = "FAIL", "max %.2f V" % mx
        else:
            if not _isnum(mx):
                st, why = "UNKNOWN", "max_v not measured at the ESP32 pin"
            elif mx > MAX_VOLT_INTO_ESP32 or mx < -0.3:
                st, why = "FAIL", "max %.2f V outside [-0.3, %.1f] V at the ESP32 pin" % (mx, MAX_VOLT_INTO_ESP32)
            elif not _isnum(hi):
                st, why = "UNKNOWN", "high_v not measured (needed for the 2.5 V margin)"
            elif hi < MIN_HIGH_INTO_ESP32 or hi > mx + 1e-9:
                st, why = "FAIL_MARGIN", "high_v %.2f V not in [%.1f V, max_v]" % (hi, MIN_HIGH_INTO_ESP32)
        res["lines"][l["id"]] = {"state": st, "detail": why, "safety": l["safety"], "max_v": mx, "high_v": hi}
        if l["safety"]:
            if st == "FAIL":
                fails.append(l["id"])
                reasons.append("%s: %s" % (l["id"], why))
            elif st == "UNKNOWN":
                reasons.append("%s: %s" % (l["id"], why))
        if st == "FAIL" and not l["safety"]:
            nonsafety_bad = True
        if st in ("FAIL_MARGIN", "UNKNOWN") or (st == "FAIL_MARGIN"):
            margin_bad = margin_bad or st == "FAIL_MARGIN"
    res["gate_allowed"] = not reasons
    res["safety_fail"] = bool(fails)
    lines = list(res["lines"].values())
    if fails or nonsafety_bad:
        res["electrical_state"] = "FAILED"
    elif margin_bad:
        res["electrical_state"] = "FAILED"            # a measured margin violation: electrical level failed (not a safety stop)
    elif res["gate_allowed"] and all(x["state"] == "PASS" for x in lines) and not extra_not_verified:
        res["electrical_state"] = "VERIFIED"
    elif any(x["max_v"] is not None for x in lines):
        res["electrical_state"] = "PARTIAL"
    else:
        res["electrical_state"] = "NOT_TESTED"
    return res


def require_gate(rec, protocol, **kw):
    """The ONLY door to anything that transmits to the DUT. Raises GateRefused."""
    ev = evaluate_electrical(rec, protocol, **kw)
    if not ev["gate_allowed"]:
        raise GateRefused(protocol, ev["reasons"])
    return ev


# ------------------------------------------------------------------------------------------------------------------ controller link
class ControllerLink:
    """CLI session over a serial-like stream (write/readline/close). Non-transmitting commands only unless a gate token is passed."""
    NON_TX = {"VERSION", "BOARD", "PROTO", "PROFILE", "HELP", "STATUS", "HBRAW", "DURATION", "SEED", "POLICY", "MODE", "ADAPTIVE",
              "DIAGPOLL", "RESULT", "EXPORT", "RESET"}

    def __init__(self, stream, gate_ok_fn=None, tries=20):
        self.s, self.gate_ok_fn, self.tries, self.cmd_log = stream, gate_ok_fn, tries, []

    def start_run(self):
        """Write START (transmits to the Uno). The only door, gated; the reply is the run_start event read by tools/logger.py."""
        if self.gate_ok_fn is None or not self.gate_ok_fn():
            raise GateRefused("?", ["START refused: no passing gate bound to this session"])
        self.s.write(b"START\n")
        self.cmd_log.append("START")

    def exchange(self, cmd):
        """-> dict(ok, reply). Replies may be '#'-prefixed (idle output, firmware app notes item 2); stale/other lines are skipped."""
        verb = cmd.split()[0].upper()
        if verb not in self.NON_TX:
            if self.gate_ok_fn is None or not self.gate_ok_fn():
                raise GateRefused("?", ["command %r would transmit to the Uno and no passing gate is bound to this session" % verb])
        self.s.write((cmd + "\n").encode())
        self.cmd_log.append(cmd)
        for _ in range(self.tries):
            raw = self.s.readline()
            if not raw:
                continue
            t = raw.decode("utf-8", "replace").strip()
            if t.startswith("#"):
                t = t[1:]
            if not t.startswith("{"):
                continue
            try:
                o = json.loads(t)
            except ValueError:
                continue
            if o.get("ev") == "cli_error":
                if o.get("cmd", "").upper() in (verb, ""):
                    return {"ok": False, "reply": o}
                continue
            if o.get("ev") == "cli_resp" and str(o.get("cmd", "")).upper() == verb:
                return {"ok": o.get("ok", True) is not False, "reply": o}
        return {"ok": None, "reply": None, "error": "no reply to %r" % cmd}


def software_checks(link, proto, cfg, sleep=time.sleep, hb_samples=4, hb_spacing_s=0.6):
    """Non-transmitting checks via the CLI. Every result is labelled software-observable. -> (checks[], cli_facts{})."""
    checks, facts = [], {"config_accepted": None, "version": None, "help_commands": None, "heartbeat_observed": None}

    def add(cid, ok, detail):
        checks.append(dict(id=cid, result={True: "OK", False: "FAIL", None: "UNKNOWN"}[ok], detail=detail, note=ELECTRICAL_NOTE))
    v = link.exchange("VERSION")
    if v["ok"]:
        facts["version"] = {k: v["reply"].get(k) for k in ("fw", "git", "flags", "prng")}
        add("CLI-VERSION", True, "fw=%s git=%s flags=%s prng=%s" % tuple(facts["version"].get(k) for k in ("fw", "git", "flags", "prng")))
    else:
        add("CLI-VERSION", None if v["ok"] is None else False, v.get("error") or json.dumps(v["reply"]))
    h = link.exchange("HELP")
    if h["ok"]:
        facts["help_commands"] = str(h["reply"].get("commands", "")).split()
    cfg_ok = True
    for c in ("BOARD %s" % cfg["board"], "PROTO %s" % cfg["iface"], "PROFILE %s" % cfg["profile"]):
        r = link.exchange(c)
        add("CLI-" + c.split()[0], r["ok"], "%s -> %s" % (c, json.dumps(r["reply"]) if r["reply"] else r.get("error")))
        if not r["ok"]:
            cfg_ok = False if r["ok"] is False else (cfg_ok if cfg_ok is False else None)
    facts["config_accepted"] = cfg_ok
    samples = []
    for i in range(hb_samples):
        r = link.exchange("HBRAW")
        if r["ok"]:
            samples.append((r["reply"].get("edges"), r["reply"].get("overflow")))
        if i + 1 < hb_samples:
            sleep(hb_spacing_s)
    if len(samples) >= 2 and all(isinstance(e, int) for e, _ in samples):
        d = samples[-1][0] - samples[0][0]
        ovf = max(o or 0 for _, o in samples)
        facts["heartbeat_observed"] = d > 0 and ovf == 0
        facts["heartbeat_detail"] = {"samples": samples, "edge_delta": d, "overflow": ovf}
        add("HEARTBEAT-EDGES", d > 0 and ovf == 0, "HBRAW edges %s over ~%.1f s, overflow %s (firmware sees edges on GPIO26; proves nothing about voltage)"
            % (samples, hb_spacing_s * (hb_samples - 1), ovf))
    else:
        add("HEARTBEAT-EDGES", None, "HBRAW unavailable")
    return checks, facts


# ------------------------------------------------------------------------------------------------------------------ classification
def map_outcome(outcome, expect, rx_status=None, reason=None, terr_code=None, hb_overflow=0):
    """Controller oracle vocabulary -> lead's result classes. -> (result, detail)."""
    exp_pass = expect == "ACK"
    if outcome == "CONFORMS":
        if exp_pass:
            return "PASS", "ACK matched"
        return "REJECTED", {2: "NAK_LENGTH", 3: "NAK_CHECKSUM"}.get(rx_status, expect or "NAK")
    if outcome == "EXPECTED_SILENCE":
        return "REJECTED", "SILENT_DISCARD"
    if outcome in ("UNEXPECTED_REPLY", "WRONG_STATUS", "WRONG_SEQUENCE"):
        return "UNEXPECTED_RESPONSE", outcome
    if outcome == "SILENT_GAP":
        return "TIMEOUT", "no reply within reply_timeout (a timeout is not a crash)"
    if outcome == "TRANSPORT_ERROR":
        return "COMMUNICATION_ERROR", terr_code or "transport_error"
    if outcome == "HEARTBEAT_LOSS":
        if hb_overflow:
            return "UNCONFIRMED", "HEARTBEAT_LOSS with ISR overflow (liveness evidence invalid)"
        return "TARGET_HANG", "heartbeat lost"
    if outcome == "RESET_DETECTED":
        return "TARGET_RESET", "boot counter changed"
    if outcome == "AMBIGUOUS":
        return "UNCONFIRMED", "AMBIGUOUS:%s" % (reason or "UNSPECIFIED")
    if outcome == "LOGGER_INVALID":
        return "UNCONFIRMED", "LOGGER_INVALID"
    return "UNCONFIRMED", "unmapped outcome %r" % outcome


def expected_result(expect):
    return "PASS" if expect == "ACK" else "REJECTED"


_TRANSPORT_PREFIXES = ("TRANSPORT_PREFLIGHT_FAILED", "TRANSPORT_ERRORS_CONSECUTIVE")      # every other invalidity is structural


def classify_run(events, run_invalid_extra=()):
    """-> dict(valid, invalid_reasons, structural, observations[], hb_overflow, verdict). One observation per tx event."""
    reasons = list(dict.fromkeys(analyze.validate_events(events) + list(run_invalid_extra)))
    structural = any(not r.startswith(_TRANSPORT_PREFIXES) for r in reasons)
    end = next((e for e in reversed(events) if e.get("ev") == "run_end"), {})
    hbo = end.get("hb_overflow", 0) or 0
    txs = [e for e in events if e.get("ev") == "tx"]
    rx_of = {}
    for e in events:
        if e.get("ev") == "rx" and e["seq"] not in rx_of:
            rx_of[e["seq"]] = e
    out_of = {}
    for e in events:
        if e.get("ev") == "outcome" and e["seq"] not in out_of:
            out_of[e["seq"]] = e
    terr_of = {}
    for e in events:
        if e.get("ev") == "transport_error" and e.get("seq") is not None:
            terr_of.setdefault(e["seq"], e)
    obs = []
    for t in txs:
        o = out_of.get(t["seq"])
        if structural:
            res, det, oc = "UNCONFIRMED", "RUN_INVALID:" + ";".join(reasons)[:120], o["outcome"] if o else None
        elif o is None:
            res, det, oc = "UNCONFIRMED", "no outcome event for this frame", None
        else:
            oc = o["outcome"]
            res, det = map_outcome(oc, t.get("expect"), rx_of.get(t["seq"], {}).get("status"), o.get("reason"),
                                   (terr_of.get(t["seq"]) or {}).get("code"), hbo)
        obs.append({"seq": t["seq"], "idx": t.get("idx"), "cls": t.get("cls"), "phase": t.get("phase"), "expect": t.get("expect"),
                    "outcome": oc, "result": res, "detail": det, "expected_result": expected_result(t.get("expect")),
                    "len_tx": t.get("len_tx"), "bytes": t.get("bytes"), "t_us": t.get("t_us")})
    return {"valid": not reasons, "invalid_reasons": reasons, "structural": structural, "observations": obs, "hb_overflow": hbo,
            "verdict": end.get("verdict"), "n_tx": len(txs)}


def category_evaluation(classified_runs, min_trials, repeat_pairs=None):
    """Aggregate observations of VALID-or-transport-only-invalid... only runs with structural==False contribute. -> {cat_id: dict}"""
    per = {}
    for c in CATEGORIES:
        per[c["id"]] = {"id": c["id"], "cls": c["cls"], "coverage": c["coverage"], "how": c["how"], "n": 0, "counts": {k: 0 for k in RESULT_CLASSES},
                        "expected": 0, "anomalies": 0, "unconfirmed": 0}
    extra = {k: {"n": 0, "counts": {r: 0 for r in RESULT_CLASSES}} for k in EXTRA_CLASSES}
    for cr in classified_runs:
        if cr["structural"]:
            continue
        for o in cr["observations"]:
            tgt = next((p for p in per.values() if p["cls"] and p["cls"] == o["cls"]), None)
            if tgt is None and o["cls"] in extra:
                extra[o["cls"]]["n"] += 1
                extra[o["cls"]]["counts"][o["result"]] += 1
                continue
            if tgt is None:
                continue
            tgt["n"] += 1
            tgt["counts"][o["result"]] += 1
            if o["result"] == "UNCONFIRMED":
                tgt["unconfirmed"] += 1
            elif o["result"] == o["expected_result"]:
                tgt["expected"] += 1
            else:
                tgt["anomalies"] += 1
        # back_to_back: consecutive-frame stream, any run with >= min_trials consecutive confirmed frames
        b = per["back_to_back"]
        b["n"] += len(cr["observations"])
        for o in cr["observations"]:
            b["counts"][o["result"]] += 1
            if o["result"] == "UNCONFIRMED":
                b["unconfirmed"] += 1
            elif o["result"] == o["expected_result"]:
                b["expected"] += 1
            else:
                b["anomalies"] += 1
    rp = per["repeat"]
    for pair in (repeat_pairs or []):
        rp["n"] += 1
        if pair["identical"]:
            rp["expected"] += 1
            rp["counts"]["PASS"] += 1
        else:
            rp["anomalies"] += 1
            rp["counts"]["UNCONFIRMED"] += 1
    for p in per.values():
        confirmed = p["n"] - p["unconfirmed"]
        if p["n"] == 0:
            p["state"] = "NOT_TESTED"
        elif p["anomalies"]:
            p["state"] = "ANOMALOUS"
        elif confirmed < (1 if p["id"] == "repeat" else min_trials):
            p["state"] = "INSUFFICIENT"
        else:
            p["state"] = "CLEAN"
        p["complete"] = p["coverage"] == COV_FULL and p["state"] == "CLEAN"
    return {"categories": per, "extra_classes": extra}


def repeat_check(runs_info):
    """Same (profile, mode, seed) executed twice -> compare tx byte streams over the common prefix. runs_info: list of dict(key, events)."""
    by = {}
    for r in runs_info:
        by.setdefault(r["key"], []).append(r)
    pairs = []
    for k, rs in by.items():
        if len(rs) >= 2:
            a = [e["bytes"] for e in rs[0]["events"] if e.get("ev") == "tx"]
            b = [e["bytes"] for e in rs[1]["events"] if e.get("ev") == "tx"]
            m = min(len(a), len(b))
            pairs.append({"key": list(k), "frames_compared": m, "identical": m > 0 and a[:m] == b[:m], "runs": [rs[0]["run_id"], rs[1]["run_id"]]})
    return pairs


# ------------------------------------------------------------------------------------------------------------------ levels and status
def compute_levels(ev):
    """Promotion rules (docs/hardware/validation_procedure.md). Input `ev` is a plain dict of recorded evidence; output {level: {state, why}}.
    No level reads another level's evidence EXCEPT the two documented prerequisites: FUNCTIONAL needs COMMUNICATION and a valid gate."""
    L = {}
    # CONFIG
    pin = ev.get("pin_consistency")          # True / False / None
    cfg_acc, ver, blk = ev.get("cli_config_accepted"), ev.get("version_read"), ev.get("firmware_blockers") or []
    if pin is False or cfg_acc is False or blk:
        L["CONFIG_VERIFIED"] = ("FAILED", "pin map mismatch / controller rejected config / firmware blockers: %s" % "; ".join(blk))
    elif pin and cfg_acc and ver:
        L["CONFIG_VERIFIED"] = ("VERIFIED", "pins.h matches the plan, controller accepted BOARD/PROTO/PROFILE, VERSION read, no firmware blockers")
    elif pin or cfg_acc:
        L["CONFIG_VERIFIED"] = ("PARTIAL", "pin_consistency=%s cli_config_accepted=%s version_read=%s" % (pin, cfg_acc, ver))
    else:
        L["CONFIG_VERIFIED"] = ("NOT_TESTED", "no configuration evidence")
    # ELECTRICAL
    L["ELECTRICAL_MEASURED"] = (ev.get("electrical_state", "NOT_TESTED"), "from human confirmation record %s" % ev.get("record_id"))
    # COMMUNICATION
    nv, npass, nvalid_obs, need = ev.get("valid_exchanges", 0), ev.get("valid_pass", 0), ev.get("valid_obs", 0), ev.get("min_valid_exchanges", 100)
    gate_runs = ev.get("runs_with_gate", 0)
    if ev.get("sim"):
        L["COMMUNICATION_VERIFIED"] = ("NOT_TESTED", "SIM data never counts as hardware evidence")
    elif nvalid_obs == 0:
        L["COMMUNICATION_VERIFIED"] = ("NOT_TESTED", "no VALID-class exchange recorded")
    elif npass >= need and npass == nvalid_obs and gate_runs > 0:
        L["COMMUNICATION_VERIFIED"] = ("VERIFIED", "%d/%d VALID frames ACK with matching sequence (need >= %d, no loss)" % (npass, nvalid_obs, need))
    else:
        L["COMMUNICATION_VERIFIED"] = ("PARTIAL", "%d/%d VALID frames PASS (need >= %d and zero loss, with a gated run)" % (npass, nvalid_obs, need))
    # FUNCTIONAL
    cats = ev.get("categories") or {}
    comm_ok = L["COMMUNICATION_VERIFIED"][0] == "VERIFIED"
    complete = [c for c, v in cats.items() if v.get("complete")]
    tested = [c for c, v in cats.items() if v.get("state") not in (None, "NOT_TESTED")]
    incomplete = [c for c in cats if c not in complete]
    if ev.get("sim") or not tested:
        L["FUNCTIONAL_VERIFIED"] = ("NOT_TESTED", "no category executed on hardware")
    elif comm_ok and not incomplete and ev.get("heartbeat_observed"):
        L["FUNCTIONAL_VERIFIED"] = ("VERIFIED", "all %d categories executed with full coverage, enough trials, outcomes as documented, heartbeat observed" % len(cats))
    else:
        why = "not complete: %s" % ", ".join("%s(%s/%s)" % (c, cats[c].get("coverage"), cats[c].get("state")) for c in incomplete)
        if not comm_ok:
            why += "; COMMUNICATION not verified"
        if not ev.get("heartbeat_observed"):
            why += "; heartbeat edges not observed (liveness channel blind)"
        L["FUNCTIONAL_VERIFIED"] = ("PARTIAL", why)
    return {k: {"state": v[0], "why": v[1]} for k, v in L.items()}


def compute_status(levels, gate_allowed, firmware_blockers, safety_fail, any_tx_evidence):
    """-> (status, rationale). Exactly one of STATUSES. Inputs are recorded facts only."""
    st = {k: v["state"] for k, v in levels.items()}
    if safety_fail:
        return "BLOCKED BY HARDWARE", "a measured safety limit failed (DUT->ESP32 level > 3.3 V, grounds, rails, jumpers or I2C pull-up/idle)"
    if not gate_allowed and not any_tx_evidence:
        return "BLOCKED BY HARDWARE", "no passing human confirmation record: transmission to the DUT is refused"
    if firmware_blockers and st["COMMUNICATION_VERIFIED"] != "VERIFIED":
        return "BLOCKED BY FIRMWARE", "; ".join(firmware_blockers)
    if st["CONFIG_VERIFIED"] == "FAILED" and st["COMMUNICATION_VERIFIED"] != "VERIFIED":
        return "BLOCKED BY FIRMWARE", "controller rejected the configuration: %s" % levels["CONFIG_VERIFIED"]["why"]
    c, e, m, f = (st[k] for k in ("CONFIG_VERIFIED", "ELECTRICAL_MEASURED", "COMMUNICATION_VERIFIED", "FUNCTIONAL_VERIFIED"))
    if c == e == m == f == "VERIFIED":
        return "HARDWARE VERIFIED", "all four levels verified"
    if c == m == f == "VERIFIED":
        return "FUNCTIONAL TESTING COMPLETED", "config+communication+functional verified; ELECTRICAL_MEASURED is %s" % e
    if c == m == "VERIFIED":
        return "COMMUNICATION VERIFIED", "config+communication verified; electrical=%s functional=%s" % (e, f)
    return "PARTIALLY VALIDATED", "levels: " + ", ".join("%s=%s" % (k, v) for k, v in st.items())


# ------------------------------------------------------------------------------------------------------------------ SIM controller
class SimStream:
    """SIM ONLY - synthetic controller. Uses the golden Python model to generate frames; outcomes follow the documented oracle unless a
    scenario injects behaviour. NOT data. scenario keys: silent_classes, hang_at, reset_at, unexpected_at, transport_error_from,
    hb_stalled, reject_proto, edges_per_poll, flags."""
    eof = False

    def __init__(self, scenario=None, target="uno"):
        self.sc = scenario or {}
        self.target = _check_target(target)
        self.cfg, self.out, self.cmds, self.idle_n, self.edges = {"MODE": "fuzz", "DURATION": "60"}, [], [], 0, 0

    def _idle(self, cmd, **kw):
        self.idle_n += 1
        self.out.append(("#" + json.dumps(dict({"n": self.idle_n, "t_us": self.idle_n * 1000, "ev": "cli_resp", "cmd": cmd}, **kw)) + "\n").encode())

    def _err(self, cmd, msg):
        self.idle_n += 1
        self.out.append(("#" + json.dumps({"n": self.idle_n, "t_us": 1, "ev": "cli_error", "msg": msg, "cmd": cmd}) + "\n").encode())

    def write(self, b):
        c = b.decode().strip()
        self.cmds.append(c)
        verb, _, arg = c.partition(" ")
        verb = verb.upper()
        if verb == "START":
            self.out += self._run()
        elif verb == "VERSION":
            self._idle("VERSION", ok=True, fw="SIM-0", git="SIM", flags="SIM", prng="xorshift32-reject-v2")
        elif verb == "HELP":
            self._idle("HELP", ok=True, commands="START STOP PAUSE STATUS EXPORT REPLAY MINIMISE RESET RESULT HBRAW HELP VERSION BOARD PROTO PROFILE DURATION SEED POLICY MODE ADAPTIVE DIAGPOLL DIAG DUTRST")
        elif verb == "HBRAW":
            self.edges += 0 if self.sc.get("hb_stalled") else self.sc.get("edges_per_poll", 6)
            self._idle("HBRAW", ok=True, edges=self.edges, overflow=0, depth=0, level=0, last_edge_us=1)
        elif verb == "BOARD" and arg.lower() != self.target:
            self._err("BOARD", "SIM target is %s" % self.target)
        elif verb == "PROTO" and self.sc.get("reject_proto") == arg.lower():
            self._err("PROTO", "no profile for this board/protocol")
        elif verb == "PROFILE" and (arg.lower() in self.sc.get("unknown_profiles", ()) or _model_profiles is None or arg.lower() not in _model_profiles.PROFILES
                                or not arg.lower().startswith(self.target + "_")):
            self._err("PROFILE", "unknown profile")
        else:
            self.cfg[verb] = arg
            self._idle(verb, ok=True)
        return len(b)

    def readline(self):
        if self.out:
            return self.out.pop(0)
        return b""

    def close(self):
        pass

    def _run(self):
        sc = self.sc
        prof = _model_profiles.PROFILES[self.cfg["PROFILE"]]
        seed, mode = int(self.cfg["SEED"]), self.cfg.get("MODE", "fuzz")
        dur = int(self.cfg.get("DURATION", "60"))
        cases = generate_campaign(seed, prof, dur * 1000)
        ev, n = [], [0]

        def add(e):
            n[0] += 1
            ev.append((json.dumps(dict(e, n=n[0])) + "\n").encode())
        add({"ev": "run_start", "t_us": 1000, "fw": "SIM-0", "git": "SIM", "flags": sc.get("flags", "MEASUREMENT,SIM"), "profile": prof.id,
             "board": self.cfg.get("BOARD", self.target), "if": prof.iface, "rate": prof.rate, "interval_ms": prof.interval_ms,
             "reply_timeout_ms": prof.reply_timeout_ms, "t_hb_ms": 350, "seed": seed, "prng": "xorshift32-reject-v2", "policy": "continue",
             "mode": mode, "adaptive": 0, "duration_s": dur, "fault_build": "F0"})
        from af_model.oracle import ambiguity_reason
        counts, per = {}, {}
        for i, tc in enumerate(cases):
            if mode == "valid_only":
                from af_model.mutation import mutation_build
                from af_model.frame import MutClass
                from af_model.prng import Prng
                tc = mutation_build(Prng(seed + i + 1), MutClass.VALID, i, prof, idx=i, phase="BASELINE")
            cname = tc.cls.name
            t = 1000 + prof.interval_ms * 1000 * (i + 1)
            add({"ev": "tx", "t_us": t, "seq": tc.seq, "wire_seq": tc.wire_seq, "idx": i, "cls": cname, "phase": tc.phase, "expect": tc.expect.name,
                 "len_tx": tc.len_tx, "bytes": tc.tx_bytes.hex().upper(), "prng_before": tc.prng_before or 1, "prng_after": tc.prng_after or 2})
            tef = sc.get("transport_error_from")
            amb = ambiguity_reason(tc)
            if tef is not None and i >= tef:
                add({"ev": "transport_error", "t_us": t + 10, "seq": tc.seq, "code": "addr_nack", "consecutive": i - tef + 1})
                o = "TRANSPORT_ERROR"
            elif sc.get("hang_at") == i:
                add({"ev": "liveness_loss", "t_us": t + 400000, "age_ms": 400, "last_seqs": [tc.seq]})
                o = "HEARTBEAT_LOSS"
            elif sc.get("reset_at") == i:
                o = "RESET_DETECTED"
            elif sc.get("unexpected_at") == i:
                add({"ev": "rx", "t_us": t + 5000, "seq": tc.seq, "status": 3, "lat_us": 5000, "match": "MATCHED"})
                o = "WRONG_STATUS"
            elif amb:
                o = "AMBIGUOUS"
            elif cname in sc.get("silent_classes", ()) and tc.expect.name != "NONE":
                o = "SILENT_GAP"
            elif tc.expect.name == "NONE":
                o = "EXPECTED_SILENCE"
            else:
                st = {"ACK": 0, "NAK_LENGTH": 2, "NAK_CHECKSUM": 3}[tc.expect.name]
                add({"ev": "rx", "t_us": t + 5000, "seq": tc.wire_seq, "status": st, "lat_us": 5000, "match": "MATCHED"})
                o = "CONFORMS"
            e = {"ev": "outcome", "t_us": t + 6000, "seq": tc.seq, "outcome": o}
            if o == "AMBIGUOUS":
                e["reason"] = amb
            add(e)
            counts[o] = counts.get(o, 0) + 1
            per.setdefault(cname, {"n": 0})["n"] += 1
            per[cname][o] = per[cname].get(o, 0) + 1
        add({"ev": "run_end", "t_us": 2000 + prof.interval_ms * 1000 * (len(cases) + 2), "packets": len(cases), "counts": counts, "per_class": per,
             "verdict": "COMPLETED", "log_overflow": 0})
        return ev


# ------------------------------------------------------------------------------------------------------------------ plans
def load_hw_plan(proto, plans_dir=None, target="uno"):
    """target "uno" -> hwval_<proto>.yaml (legacy file names kept); "nucleo" -> hwval_nucleo_<proto>.yaml."""
    plans_dir = plans_dir or os.path.join(TOOLS, "plans", "hwval")   # subdir: run_matrix.list_plans() globs tools/plans/*.yaml
    path = os.path.join(plans_dir, "hwval_%s%s.yaml" % ("nucleo_" if _check_target(target) == "nucleo" else "", proto))
    if not os.path.isfile(path):
        raise run_matrix.PlanError("plan not found: %s" % path)
    import yaml
    with open(path) as f:
        plan = yaml.safe_load(f)
    for k in ("plan_id", "protocol", "board", "profile", "interface", "min_valid_exchanges", "min_trials_per_category", "runs"):
        if k not in plan:
            raise run_matrix.PlanError("%s: missing key %r" % (path, k))
    if plan["protocol"] != proto:
        raise run_matrix.PlanError("%s: protocol mismatch" % path)
    for r in plan["runs"]:
        if r.get("mode") not in ("valid_only", "fuzz", "random_bytes"):
            raise run_matrix.PlanError("%s: run %r has bad mode (wiring mode is never planned: it transmits)" % (path, r.get("id")))
        if int(r["seed"]) == 0:
            raise run_matrix.PlanError("%s: seed 0 rejected (19.2)" % path)
    return plan


# ------------------------------------------------------------------------------------------------------------------ execution
def _assert_sim_path(p):
    if os.path.join("results", "simulation") not in os.path.normpath(os.path.abspath(p)):
        raise run_matrix.PlanError("SIM output must stay under results/simulation/ (got %s)" % p)


def _assert_real_path(p):
    if "simulation" in os.path.normpath(os.path.abspath(p)).split(os.sep):
        raise run_matrix.PlanError("real hardware-validation output must not be written under results/simulation/")


def execute_protocol(proto, plan, rec, opener, raw_dir, manifest_path, res_base, operator, sim, log=print, sleep=time.sleep,
                     wiring_rev=None, dut_fw="UNKNOWN", prompter=None, now_fn=utc_now, target=None):
    """Run one protocol phase. Returns the summary dict (also persisted). Never raises on a refused gate: a refused gate IS a result."""
    target = _check_target(target or plan.get("board") or DEFAULT_TARGET)
    cfg = protocol_cfg_for(target)[proto]
    audit = firmware_audit(target=target)[proto]
    pin_checks = [c for c in check_pin_consistency(target=target) if proto in c.get("protocols", [proto])]
    elec = evaluate_electrical(rec, proto, now=now_fn(), wiring_rev=wiring_rev, target=target)
    summary = {"schema": "hw_validate_summary/1", "target": target, "target_identity": TARGET_IDENTITY[target], "protocol": proto, "sim": bool(sim), "utc": now_fn().strftime("%Y-%m-%dT%H:%M:%SZ"),
               "plan_id": plan["plan_id"], "operator": operator, "wiring_rev": (rec or {}).get("wiring_rev", "UNKNOWN"),
               "confirmation_record": elec["record_id"], "gate": {"allowed": elec["gate_allowed"], "reasons": elec["reasons"],
                                                                 "advisories": elec["advisories"], "lines": elec["lines"]},
               "firmware_blockers": audit, "software_checks": [], "run_ids": [], "run_results": [], "failures": [], "repeat_pairs": [],
               "gaps": [g["id"] for g in FIRMWARE_CLI_GAPS], "dut_fw": dut_fw}
    summary["software_checks"] += pin_checks
    ev = {"sim": sim, "pin_consistency": all(c["result"] == "OK" for c in pin_checks) if pin_checks else None,
          "firmware_blockers": list(audit), "min_valid_exchanges": plan["min_valid_exchanges"], "record_id": elec["record_id"],
          "electrical_state": elec["electrical_state"]}
    classified, runs_info, link_facts = [], [], {}
    stream = None
    try:
        # ---- software checks (no transmission). Needs the controller; blocked-by-firmware protocols still ask the controller what it says.
        stream = opener()
        gate_box = {"ok": False}
        link = ControllerLink(stream, gate_ok_fn=lambda: gate_box["ok"])
        checks, facts = software_checks(link, proto, cfg, sleep=sleep)
        summary["software_checks"] += checks
        link_facts = facts
        ev["cli_config_accepted"] = facts["config_accepted"]
        ev["version_read"] = bool(facts["version"])
        ev["heartbeat_observed"] = facts["heartbeat_observed"]
        summary["controller_version"] = facts["version"]
        summary["help_commands"] = facts["help_commands"]
        if facts["config_accepted"] is False:
            audit = audit + ["controller CLI rejected BOARD/PROTO/PROFILE for %s/%s" % (cfg["board"], proto)]
            ev["firmware_blockers"] = audit
        # ---- gate
        try:
            require_gate(rec, proto, now=now_fn(), wiring_rev=wiring_rev, target=target)
            gate_box["ok"] = True
        except GateRefused as g:
            log("GATE REFUSED for %s: %s" % (proto.upper(), "; ".join(g.reasons)))
            summary["gate_refused"] = g.reasons
        if gate_box["ok"] and not audit:
            if prompter is not None:
                prompter._ask("\nDUT CHECK: the %s must carry the %s DUT build (F0, no seeded fault). Flash it yourself, e.g.:\n"
                              "   python tools/build_dut.py --board %s --if %s --fault 0 --upload\nType   CONFIRM DUT %s   when the %s runs it."
                              % (peer_name(target), proto.upper(), cfg["board"], proto, proto, peer_name(target)), "CONFIRM DUT %s" % proto)
            stream.close()
            for k, r in enumerate(plan["runs"]):
                spec = {"cell": "HWV%s" % proto.upper(), "profile": cfg["profile"], "board": cfg["board"], "interface": cfg["iface"], "rate": cfg["rate"],
                        "fault": 0, "baseline": r["id"], "mode": r["mode"], "adaptive": 0, "seed": int(r["seed"]), "duration_s": int(r["duration_s"]),
                        "policy": "continue", "diagpoll": 1, "experiment_id": "HWVAL-%s-%s" % (proto.upper(), r["id"]), "analyzer_capture": False,
                        "pre_steps": []}
                s2 = opener()
                lk = ControllerLink(s2, gate_ok_fn=lambda: gate_box["ok"])
                for c in run_matrix.config_commands(spec):
                    rr = lk.exchange(c)
                    if not rr["ok"]:
                        summary["failures"].append({"run": r["id"], "cmd": c, "error": rr.get("error") or rr["reply"]})
                        break
                else:
                    require_gate(rec, proto, now=now_fn(), wiring_rev=wiring_rev, target=target)           # re-check immediately before START
                    run_dir = run_matrix.new_run_dir(raw_dir, spec)
                    _write_notes(run_dir, spec, rec, operator, sim, dut_fw)
                    code = logger.capture(s2, run_dir, spec["duration_s"] + 20.0, idle_timeout_s=10.0, on_start=lk.start_run)
                    s2.close()
                    row = run_matrix.build_row(spec, run_dir, code, operator, dut_fw if not sim else "SIM")
                    if sim:
                        run_matrix._append_sim_index(raw_dir, row)
                    else:
                        run_matrix.append_manifest(manifest_path, row)
                    events = analyze.read_events(os.path.join(run_dir, "run.jsonl")) if os.path.isfile(os.path.join(run_dir, "run.jsonl")) else []
                    cr = classify_run(events, [x for x in row["validity_reason"].split(";") if x])
                    cr["run_id"], cr["plan_run"] = row["run_id"], r["id"]
                    classified.append(cr)
                    runs_info.append({"key": (cfg["profile"], r["mode"], int(r["seed"])), "events": events, "run_id": row["run_id"]})
                    summary["run_ids"].append(row["run_id"])
                    summary["run_results"].append({"run_id": row["run_id"], "plan_run": r["id"], "valid": cr["valid"], "invalid_reasons": cr["invalid_reasons"],
                                                   "verdict": cr["verdict"], "n_tx": cr["n_tx"], "manifest_validity": row["validity"]})
                    _persist_run_artifacts(res_base, proto, row["run_id"], run_dir, cr, summary)
                    continue
                s2.close()
        else:
            stream.close()
    except GateRefused as g:                     # defence in depth: a transmit attempted without a gate is a refusal, not a crash
        summary["gate_refused"] = g.reasons
    finally:
        try:
            if stream is not None:
                stream.close()
        except Exception:  # noqa: BLE001
            pass
    # ---- evidence
    rp = repeat_check(runs_info)
    summary["repeat_pairs"] = rp
    catev = category_evaluation(classified, plan["min_trials_per_category"], rp)
    summary["categories"], summary["extra_classes"] = catev["categories"], catev["extra_classes"]
    vobs = [o for cr in classified if not cr["structural"] for o in cr["observations"] if o["cls"] == "VALID"]
    ev["valid_obs"] = len([o for o in vobs if o["result"] != "UNCONFIRMED"])
    ev["valid_pass"] = len([o for o in vobs if o["result"] == "PASS"])
    ev["runs_with_gate"] = len([c for c in classified if c["valid"]]) if elec["gate_allowed"] else 0
    ev["categories"] = catev["categories"]
    summary["valid_exchange_wilson95"] = wilson(ev["valid_pass"], ev["valid_obs"])
    summary["valid_exchange_counts"] = {"pass": ev["valid_pass"], "n": ev["valid_obs"]}
    summary["levels"] = compute_levels(ev)
    any_tx = bool(classified)
    summary["status"], summary["status_rationale"] = compute_status(summary["levels"], elec["gate_allowed"], ev["firmware_blockers"], elec.get("safety_fail", False), any_tx)
    summary["result_counts"] = {k: 0 for k in RESULT_CLASSES}
    for cr in classified:
        for o in cr["observations"]:
            summary["result_counts"][o["result"]] += 1
    if sim:
        summary["sim_status"], summary["status"] = summary["status"], "SIM - NOT A HARDWARE STATUS"
        summary["SIM"] = "SIM: SYNTHETIC controller; not measurement data"
    return summary


def _write_notes(run_dir, spec, rec, operator, sim, dut_fw):
    ph = ((rec or {}).get("photo") or {}).get("filename", "UNKNOWN")
    with open(os.path.join(run_dir, "notes.md"), "w") as f:
        f.write("# Run notes%s\n\nwiring photo: %s\nconfirmation record: %s\nwiring_rev: %s\nchannel plan: not captured (no analyzer in this procedure)\n"
                "ambient: UNKNOWN\nsupply: UNKNOWN\noperator: %s\nDUT firmware: %s\nhw_validate: %s %s\n"
                % (" (SIM - SYNTHETIC, NOT DATA)" if sim else "", ph, (rec or {}).get("record_id"), (rec or {}).get("wiring_rev"), operator, dut_fw,
                   spec["experiment_id"], spec["profile"]))
    if sim:
        with open(os.path.join(run_dir, "SIM_NOTICE.txt"), "w") as f:
            f.write("SIM: synthetic stream from tools/hw_validate.py --sim. Not measurement data. Never goes into data/ or MANIFEST.csv.\n")


def _persist_run_artifacts(res_base, proto, run_id, run_dir, cr, summary):
    """raw_logs/<run_id>.link.json (pointer + hashes, raw data are NOT copied or edited); failures/ for every anomalous observation."""
    d = os.path.join(res_base, proto)
    link = {"run_id": run_id, "raw_run_dir": os.path.abspath(run_dir), "run_jsonl_sha256": logger.sha256_file(os.path.join(run_dir, "run.jsonl"))
            if os.path.isfile(os.path.join(run_dir, "run.jsonl")) else None, "valid": cr["valid"], "invalid_reasons": cr["invalid_reasons"]}
    write_unique(os.path.join(d, "raw_logs"), run_id, ".link.json", json.dumps(link, indent=1) + "\n")
    for o in cr["observations"]:
        if o["result"] != o["expected_result"] and not (o["result"] == "UNCONFIRMED" and str(o["detail"]).startswith("AMBIGUOUS")):
            rec = dict(o, run_id=run_id, protocol=proto, note="candidate for replay/minimise; both need a validated reset path (HW-06) - NOT RUN")
            p = write_unique(os.path.join(d, "failures"), "%s_seq%s" % (run_id, o["seq"]), ".json", json.dumps(rec, indent=1) + "\n")
            summary["failures"].append({"run_id": run_id, "seq": o["seq"], "cls": o["cls"], "result": o["result"], "detail": o["detail"], "file": os.path.relpath(p, res_base)})
    for sub in ("replays", "minimized", "summaries"):
        os.makedirs(os.path.join(d, sub), exist_ok=True)


SUMMARY_FIELDS = ["protocol", "sim", "utc", "status", "status_rationale", "CONFIG_VERIFIED", "ELECTRICAL_MEASURED", "COMMUNICATION_VERIFIED",
                  "FUNCTIONAL_VERIFIED", "confirmation_record", "runs", "PASS", "REJECTED", "TIMEOUT", "COMMUNICATION_ERROR", "TARGET_RESET",
                  "TARGET_HANG", "UNEXPECTED_RESPONSE", "UNCONFIRMED", "firmware_blockers", "run_ids"]


def summary_row(s):
    row = {"protocol": s["protocol"], "sim": s["sim"], "utc": s["utc"], "status": s["status"], "status_rationale": s["status_rationale"],
           "confirmation_record": s.get("confirmation_record") or "NONE", "runs": len(s["run_ids"]),
           "firmware_blockers": " | ".join(s["firmware_blockers"]), "run_ids": " ".join(s["run_ids"])}
    for k in LEVELS:
        row[k] = s["levels"][k]["state"]
    row.update(s["result_counts"])
    return row


def write_protocol_summary(s, res_base, t=None):
    t = stamp(t)
    d = os.path.join(res_base, s["protocol"], "summaries")
    base = "%s_%s_summary" % (t, s["protocol"])
    pj = write_unique(d, base, ".json", json.dumps(s, indent=1, sort_keys=True, default=str) + "\n")
    import io
    buf = io.StringIO()
    w = csv.DictWriter(buf, fieldnames=SUMMARY_FIELDS, lineterminator="\n")
    w.writeheader()
    w.writerow(summary_row(s))
    pc = write_unique(d, base, ".csv", buf.getvalue())
    return pj, pc


def write_combined(summaries, res_base, env, t=None):
    import io
    t = stamp(t)
    d = os.path.join(res_base, "combined")
    camp = {"schema": "hw_validate_campaign/1", "utc": t, "sim": any(s["sim"] for s in summaries),
            "protocols": {s["protocol"]: {"status": s["status"], "levels": {k: s["levels"][k]["state"] for k in LEVELS}, "run_ids": s["run_ids"]} for s in summaries}}
    pj = write_unique(d, "campaign_summary_%s" % t, ".json", json.dumps(camp, indent=1, sort_keys=True) + "\n")
    buf = io.StringIO()
    w = csv.DictWriter(buf, fieldnames=SUMMARY_FIELDS, lineterminator="\n")
    w.writeheader()
    for s in summaries:
        w.writerow(summary_row(s))
    pc = write_unique(d, "campaign_summary_%s" % t, ".csv", buf.getvalue())
    pe = write_unique(d, "test_environment_%s" % t, ".json", json.dumps(env, indent=1, sort_keys=True) + "\n")
    return pj, pc, pe


# ------------------------------------------------------------------------------------------------------------------ environment
def tree_hash(paths):
    h = hashlib.sha256()
    n = 0
    for base in paths:
        if os.path.isfile(base):
            files = [base]
        else:
            files = sorted(os.path.join(dp, f) for dp, dn, fn in os.walk(base) for f in fn if "__pycache__" not in dp and ".pio" not in dp.split(os.sep))
        for p in files:
            h.update(os.path.relpath(p, REPO).encode() + b"\0" + logger.sha256_file(p).encode() + b"\0")
            n += 1
    return {"sha256": h.hexdigest(), "files": n}


def _git(args, cwd):
    try:
        return subprocess.check_output(["git"] + args, stderr=subprocess.DEVNULL, text=True, cwd=cwd).strip()
    except Exception:  # noqa: BLE001
        return None


def test_environment(controller_version=None, dut_fw="UNKNOWN", sim=False, target=DEFAULT_TARGET):
    def ver(mod):
        try:
            __import__(mod)
            from importlib import metadata
            return metadata.version({"serial": "pyserial", "yaml": "PyYAML"}.get(mod, mod))
        except ImportError:
            return "NOT INSTALLED"
        except Exception:  # noqa: BLE001
            return "UNKNOWN"
    head, dirty = _git(["rev-parse", "HEAD"], REPO), _git(["status", "--porcelain", "--", "tools"], REPO)
    pio_bins = []
    for dp, dn, fn in os.walk(os.path.join(REPO, "firmware")):
        if dp.endswith(os.path.join(".pio", "build")) or ("/.pio/build/" in dp and "firmware.bin" in fn):
            pass
        if "firmware.bin" in fn and ".pio" in dp:
            pio_bins.append(os.path.join(dp, "firmware.bin"))
    return {"schema": "hw_validate_environment/1", "utc": utc_now().strftime("%Y-%m-%dT%H:%M:%SZ"), "sim": sim, "target": target, "target_identity": TARGET_IDENTITY[target],
            "git_hash": head or "UNKNOWN (AutoFuzzer tree is not a git repository)", "git_available": head is not None,
            "tools_dirty": (bool(dirty) if dirty is not None else "UNKNOWN"),
            "python": sys.version.split()[0], "platform": platform.platform(),
            "libs": {"pyserial": ver("serial"), "jsonschema": ver("jsonschema"), "PyYAML": ver("yaml"), "pytest": ver("pytest")},
            "tool_hashes": {os.path.basename(p): logger.sha256_file(os.path.join(TOOLS, p)) for p in
                            ("hw_validate.py", "hw_report.py", "logger.py", "run_matrix.py", "analyze.py") if os.path.isfile(os.path.join(TOOLS, p))},
            "af_model_tree": tree_hash([os.path.join(TOOLS, "af_model")]),
            "schema_sha256": logger.sha256_file(logger.SCHEMA_PATH),
            "firmware_sources": {"esp32_controller_src": tree_hash([os.path.join(REPO, "firmware", "esp32", "src")]),
                                 "uno_dut_src": tree_hash([os.path.join(REPO, "firmware", "dut", "avr", "src")]),
                                 "nucleo_dut_src": tree_hash([os.path.join(REPO, "firmware", "dut", "stm32", "src")]),
                                 "dut_common": tree_hash([os.path.join(REPO, "firmware", "dut", "common")])},
            "firmware_binaries": {os.path.relpath(p, REPO): logger.sha256_file(p) for p in sorted(pio_bins)},
            "controller_version_reply": controller_version or "UNKNOWN (no controller session)",
            "flashed_controller_image": "UNKNOWN (VERSION has no image hash; see GAP-CLI-HASH)",
            "flashed_uno_image": dut_fw if (dut_fw != "UNKNOWN" and target == "uno") else "UNKNOWN (operator did not supply --dut-fw)" if target == "uno" else "n/a (target is nucleo)",
            "flashed_nucleo_image": dut_fw if (dut_fw != "UNKNOWN" and target == "nucleo") else "UNKNOWN (operator did not supply --dut-fw)" if target == "nucleo" else "n/a (target is uno)",
            "note": "source hashes identify the checked-out sources, not the flashed binaries"}


# ------------------------------------------------------------------------------------------------------------------ CLI
def _open_real(port, baud, settle_s=2.5):      # pragma: no cover - needs hardware
    """Opening a CP2102/CH340 port toggles DTR/RTS and resets the ESP32: wait for boot, then drop the ROM preamble."""
    ser = run_matrix.real_opener(port, baud)
    time.sleep(settle_s)
    ser.reset_input_buffer()
    return ser


def _res_base(sim):
    return SIM_RESULTS if sim else HW_RESULTS


def cmd_run(a, input_fn=input, opener_override=None):
    sim = a.sim
    target = _check_target(getattr(a, "target", DEFAULT_TARGET))
    res_base = a.results or _res_base(sim)
    try:
        (_assert_sim_path if sim else _assert_real_path)(res_base)
    except run_matrix.PlanError as e:
        print("hw_validate: %s" % e, file=sys.stderr)
        return run_matrix.EXIT_PLAN
    if not sim and not a.port:
        print("hw_validate: real runs need --port (or use --sim)", file=sys.stderr)
        return run_matrix.EXIT_PLAN
    if not sim and not a.operator:
        print("hw_validate: real runs need --operator", file=sys.stderr)
        return run_matrix.EXIT_PLAN
    protos = PROTOCOLS if a.protocol == "all" else (a.protocol,)
    rec_dir = a.record_dir or os.path.join(res_base, CONFIRM_DIR_NAME)
    rec, rp = (load_record(a.record), a.record) if a.record else latest_record(rec_dir, a.wiring_rev, target)
    raw_dir = a.raw or (os.path.join(res_base, "raw") if sim else os.path.join(REPO, "data", "raw"))
    manifest = None if sim else a.manifest
    prompter = None if sim else run_matrix.Prompter(input_fn=input_fn)
    summaries, ctl_ver = [], None
    if sim:
        print("*** SIM MODE (target %s): synthetic controller, output only under %s ***" % (target, res_base))
    try:
        for proto in PROTOCOLS:                  # fixed order UART -> I2C -> SPI
            if proto not in protos:
                continue
            plan = load_hw_plan(proto, a.plans, target)
            if sim:
                sc = json.loads(a.sim_scenario) if a.sim_scenario else {}
                opener = (lambda sc=sc: SimStream(sc, target))
            else:
                opener = opener_override or (lambda: _open_real(a.port, a.baud))
            s = execute_protocol(proto, plan, rec, opener, raw_dir, manifest, res_base, a.operator or "SIM", sim, wiring_rev=a.wiring_rev,
                                 dut_fw=a.dut_fw or "UNKNOWN", prompter=prompter, target=target,
                                 sleep=(lambda x: None) if sim else time.sleep)
            summaries.append(s)
            ctl_ver = ctl_ver or s.get("controller_version")
            pj, pc = write_protocol_summary(s, res_base)
            print("%-4s %-28s levels: %s" % (proto.upper(), s["status"], ", ".join("%s=%s" % (k.split("_")[0], s["levels"][k]["state"]) for k in LEVELS)))
            print("     summary: %s" % os.path.relpath(pj, REPO))
    except run_matrix.OperatorAbort as e:
        print("ABORTED by operator: %s" % e)
        return run_matrix.EXIT_ABORT
    except run_matrix.PlanError as e:
        print("hw_validate: plan error: %s" % e, file=sys.stderr)
        return run_matrix.EXIT_PLAN
    env = test_environment(ctl_ver, a.dut_fw or "UNKNOWN", sim, target)
    pj, pc, pe = write_combined(summaries, res_base, env)
    print("combined: %s" % os.path.relpath(pj, REPO))
    return 0


def main(argv=None, input_fn=input):
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    sp = ap.add_subparsers(dest="cmd", required=True)
    tgt_kw = dict(choices=TARGETS, default=DEFAULT_TARGET, help="DUT board (default %(default)s)")
    p = sp.add_parser("instructions")
    p.add_argument("--protocol", choices=PROTOCOLS + ("all",), default="all")
    p.add_argument("--target", **tgt_kw)
    p = sp.add_parser("confirm", help="interactive: write the human confirmation record")
    p.add_argument("--target", **tgt_kw)
    p.add_argument("--out", default=os.path.join(HW_RESULTS, CONFIRM_DIR_NAME))
    p = sp.add_parser("audit", help="static source audit (no controller needed)")
    p.add_argument("--target", **tgt_kw)
    p = sp.add_parser("env")
    r = sp.add_parser("run")
    r.add_argument("--protocol", choices=PROTOCOLS + ("all",), default="all")
    r.add_argument("--target", **tgt_kw)
    r.add_argument("--sim", action="store_true", help="synthetic controller; output only under results/simulation/hwval/")
    r.add_argument("--sim-scenario", default=None, help="JSON for the SIM controller")
    r.add_argument("--port", default=None)
    r.add_argument("--baud", type=int, default=115200)
    r.add_argument("--operator", default=None)
    r.add_argument("--record", default=None, help="confirmation record JSON (default: newest in the record dir)")
    r.add_argument("--record-dir", default=None)
    r.add_argument("--wiring-rev", default=None)
    r.add_argument("--dut-fw", default=None)
    r.add_argument("--plans", default=None)
    r.add_argument("--raw", default=None)
    r.add_argument("--results", default=None)
    r.add_argument("--manifest", default=os.path.join(REPO, "data", "MANIFEST.csv"))
    a = ap.parse_args(argv)
    if a.cmd == "instructions":
        print(measurement_instructions(PROTOCOLS if a.protocol == "all" else (a.protocol,), a.target))
        return 0
    if a.cmd == "confirm":
        try:
            rec = collect_confirmation(input_fn, target=a.target)
        except run_matrix.OperatorAbort as e:
            print("ABORTED: %s" % e)
            return run_matrix.EXIT_ABORT
        rec, p = write_record(rec, a.out)
        print("record written: %s" % p)
        for proto in PROTOCOLS:
            e = evaluate_electrical(rec, proto, target=a.target)
            print("  %-4s gate %s%s" % (proto.upper(), "OPEN" if e["gate_allowed"] else "CLOSED (BLOCKED BY HARDWARE)",
                                        "" if e["gate_allowed"] else ": " + "; ".join(e["reasons"])))
        return 0
    if a.cmd == "audit":
        for c in check_pin_consistency(target=a.target):
            print("%-24s %-9s %s" % (c["id"], c["result"], c["detail"]))
        for pr, b in firmware_audit(target=a.target).items():
            print("firmware %-4s %s" % (pr.upper(), "no blockers found in sources" if not b else "BLOCKERS: " + " | ".join(b)))
        print("CLI gaps (no firmware edited):")
        for g in FIRMWARE_CLI_GAPS:
            print("  %-14s %s" % (g["id"], g["command"]))
        return 0
    if a.cmd == "env":
        print(json.dumps(test_environment(), indent=1, sort_keys=True))
        return 0
    return cmd_run(a, input_fn)


if __name__ == "__main__":
    sys.exit(main())
