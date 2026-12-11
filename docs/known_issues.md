# Known issues (toolchain / build)

| # | Issue | Status / mitigation |
|---|---|---|
| KI-01 | Three PlatformIO Core copies (6.1.19 penv, 6.1.13 pip-user first on PATH, 6.1.13 apt). `pio` on PATH prints "Obsolete PIO Core v6.1.13 is used ... remove multiple PIO Cores". | Use `~/.platformio/penv/bin/pio` (canonical, 6.1.19). `build_dut.py` does so automatically. Owner to remove old copies; not done by the agent. |
| KI-02 | `~/.local/bin` appears ~13 times in `PATH`. | Cosmetic; owner's shell profile. |
| KI-03 | PIO 6.1.19 prints "Tool Manager: Installing ... scons-local-4.8.1 ... tool-scons@4.40801.0 has been installed!" at the start of every build in these logs, including for already-built projects, and replaced the previously cached tool-scons 4.40600.0. Cause not determined (possibly the two PIO versions sharing `~/.platformio` fighting over tool-scons). | Observed only. Needs network on first run per package state; may break fully offline builds. Not verified offline. |
| KI-04 | In the legacy esp32 build, Adafruit SSD1306 2.5.18 declares an unpinned dependency on `Adafruit GFX Library`, so PlatformIO installed GFX **2.0.0** for it, then installed GFX 1.13.0 for the `^1.11.9` pin. `pio pkg list -e esp32dev` (`pio_pkg_list_legacy_esp32dev.log`) shows both (GFX 1.13.0 top-level, GFX 2.0.0 under SSD1306). The build dependency graph linked GFX 1.13.0 only. | Version conflict is latent. Pin exact versions of SSD1306, GFX and BusIO in the controller ini and re-check with `pio pkg list`. |
| KI-05 | Legacy builds needed network (library/scons download). Offline behaviour not tested. | ST0-04 fresh-install evidence still open. |
| KI-06 | Nucleo `board = nucleo_f446re` is an assumption (NC-01 open). Only compile success was shown. | Re-verify SKU and pin map before wiring or flashing. |
| KI-07 | Nano `board` (`nanoatmega328new` vs `nanoatmega328`) depends on the physical bootloader (U-13 open). Uno upload speed 115200 assumes Optiboot (U-20 open). | Confirm on hardware. |
| KI-08 | DUT sources (`firmware/dut/*/src`) do not exist; `build_dut.py` exits 3 and CI treats that as a skip. A genuine "pio missing" also exits 3 (locally distinguishable by message; in CI pio is installed). | Remove the skip once Stage 1.3 sources land. |
| KI-09 | Stub DUT builds with `-Wall -Wextra` show 4 unused-parameter warnings from the AVR framework `new.cpp` (not project code). | Ignore or filter; not errors. |
| KI-10 | `inject_version.py` initially failed under SCons (`__file__` undefined; seen in the first stub build attempt); fixed by locating the repo from `PROJECT_DIR`. Re-verified via the 7 stub builds. | Fixed. |
| KI-11 | `firmware/esp32/platformio.ini` did not exist when this was written, so `pio test -e native` and the controller builds in CI are untested. | Verify when the controller task lands. |
| KI-12 | `.venv` in the repo lacks pytest and platformio. | Create/refresh per `build_info.md` section 6. |
