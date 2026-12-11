#!/usr/bin/env python3
"""Build (and optionally flash) a DUT firmware image (Spec 9.1).

  python tools/build_dut.py --board {uno,nano,nucleo} --if {uart,spi,i2c} --fault {0..5} [--upload]

Wraps `pio run -d firmware/dut/<avr|stm32> -e <board>_<if>` and injects
PLATFORMIO_BUILD_FLAGS="-DAF_FAULT=<n> -DAF_DUT_IF=<IF> -DAF_BOARD=<UNO|NANO|NUCLEO>".
Fails loudly (non-zero exit, message on stderr) on every problem; never
reports success unless pio returned 0.
Exit codes: 0 ok, 2 bad arguments / unsupported combination, 3 environment
problem (pio missing, no DUT sources yet), otherwise pio's own exit code.
"""
import argparse
import os
import shutil
import subprocess
import sys

REPO = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
BOARDS = {  # board -> (project subdir, allowed interfaces)
    "uno": ("avr", ("uart", "i2c", "spi")),   # uno+spi = approved EXTENSION (DL-SPI01), not spec-conformant (NC-13)
    "nano": ("avr", ("uart", "i2c")),
    "nucleo": ("stm32", ("uart", "spi", "i2c", "all")),   # nucleo+all = combined-campaign EXTENSION (DL-N01)
}
SRC_EXT = (".c", ".cpp", ".cc", ".ino")


def die(code, msg):
    sys.stderr.write("build_dut: ERROR: %s\n" % msg)
    sys.exit(code)


def find_pio():
    """Canonical PlatformIO: $AF_PIO, then ~/.platformio/penv/bin/pio, then PATH."""
    cands = [os.environ.get("AF_PIO"),
             os.path.expanduser("~/.platformio/penv/bin/pio"),
             shutil.which("pio")]
    for c in cands:
        if c and os.path.isfile(c) and os.access(c, os.X_OK):
            return c
    die(3, "PlatformIO ('pio') not found; install it (see docs/build_info.md) or set AF_PIO")


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--board", required=True, choices=sorted(BOARDS))
    ap.add_argument("--if", dest="iface", required=True, choices=("uart", "spi", "i2c", "all"))
    ap.add_argument("--fault", required=True, type=int, choices=range(0, 6), metavar="{0..5}")
    ap.add_argument("--upload", action="store_true", help="flash after build (-t upload)")
    ap.add_argument("--port", help="upload port, passed as --upload-port")
    ap.add_argument("--log", help="also write combined pio output to this file")
    a = ap.parse_args()

    sub, ifs = BOARDS[a.board]
    if a.iface not in ifs:
        die(2, "board %r does not support interface %r (allowed: %s)" % (a.board, a.iface, ", ".join(ifs)))
    proj = os.path.join(REPO, "firmware", "dut", sub)
    if not os.path.isfile(os.path.join(proj, "platformio.ini")):
        die(3, "missing %s/platformio.ini" % proj)
    srcdir = os.path.join(proj, "src")
    has_src = os.path.isdir(srcdir) and any(
        f.endswith(SRC_EXT) for _, _, fs in os.walk(srcdir) for f in fs)
    if not has_src:
        die(3, "no DUT sources under %s yet (implemented in Stage 1.3 / 2.x); nothing to build" % srcdir)

    envname = "%s_%s" % (a.board, a.iface)
    flags = "-DAF_FAULT=%d -DAF_DUT_IF=%s -DAF_BOARD=%s" % (a.fault, a.iface.upper(), a.board.upper())
    env = dict(os.environ)
    env["PLATFORMIO_BUILD_FLAGS"] = (env.get("PLATFORMIO_BUILD_FLAGS", "") + " " + flags).strip()

    cmd = [find_pio(), "run", "-d", proj, "-e", envname]
    if a.upload:
        cmd += ["-t", "upload"]
        if a.port:
            cmd += ["--upload-port", a.port]
    print("build_dut: env=%s PLATFORMIO_BUILD_FLAGS=%r" % (envname, env["PLATFORMIO_BUILD_FLAGS"]), flush=True)
    print("build_dut: " + " ".join(cmd), flush=True)
    logf = open(a.log, "w") if a.log else None
    p = subprocess.Popen(cmd, env=env, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    for line in p.stdout:
        sys.stdout.write(line)
        if logf:
            logf.write(line)
    rc = p.wait()
    if logf:
        logf.close()
    if rc != 0:
        die(rc, "pio exited with status %d" % rc)
    print("build_dut: OK (%s, fault=%d)" % (envname, a.fault))


if __name__ == "__main__":
    main()
