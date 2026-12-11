# Build information (Stage 0, step 0.5)

Recorded on the Stage 0 development host. Everything below was observed with
commands on this host; items marked **NOT VERIFIED** were not tested.
Raw logs: `results/test_evidence/ST0-04/`.

## 1. Host environment

| Item | Value |
|---|---|
| OS | Ubuntu 24.04.4 LTS, kernel 7.0.0-42-generic x86_64 |
| System Python | 3.12.3 (`/usr/bin/python3`); spec requires >= 3.10 |
| Repo venv | `AutoFuzzer/.venv` (Python 3.12.3) exists but contains NO pytest/platformio (only numpy, pyserial, fonttools, etc.). Not used for the builds below |
| Host python packages (user site / system) | pytest 9.1.1, pyserial 3.5, numpy 1.26.4, SciPy 1.11.4, matplotlib 3.6.3, jsonschema 4.10.3, PyYAML 6.0.1, rich 13.7.1 (pandas not checked) |
| gcc / g++ (native tests) | 13.3.0 (Ubuntu 13.3.0-6ubuntu2~24.04.1) |
| avrdude (system) | 7.1 (PlatformIO also bundles tool-avrdude 1.60300.200527 = avrdude 6.3) |
| openocd (system) | 0.12.0 (PlatformIO bundles tool-openocd 3.1200.7) |
| sigrok-cli | 0.7.2 |

## 2. PlatformIO Core: multiple copies (canonical choice)

`which -a pio` shows many duplicate PATH entries (`~/.local/bin` repeated) plus
`/usr/bin/pio`. Distinct installations found:

| Path | Version | Notes |
|---|---|---|
| `~/.platformio/penv/bin/pio` (penv, Python 3.12) | **6.1.19** | PlatformIO's own managed environment |
| `~/.local/bin/pio` (pip user install, `~/.local/lib/python3.12/site-packages/platformio`) | 6.1.13 | first on `PATH`; prints "Obsolete PIO Core v6.1.13 is used (previous was 6.2.0). Please remove multiple PIO Cores" on every call |
| `/usr/bin/pio` (apt, 2022 package) | 6.1.13 | shadowed |

**Canonical: `~/.platformio/penv/bin/pio` 6.1.19.** All Stage 0 logs were made with
it. `tools/build_dut.py` prefers it (then `$AF_PIO`, then `PATH`). Nothing was
deleted; the warning is cosmetic but the old copies should be removed by the
owner (or kept off `PATH`). CI pins `platformio==6.1.19`.

## 3. Pinned PlatformIO platforms and packages (installed cache)

`pio pkg list -g` (full: `pio_pkg_list_global.log`):

| Platform | Version | Use |
|---|---|---|
| espressif32 | 6.7.0 (also 6.5.0, 6.12.0, and a pioarduino 55.3.311 copy cached) | controller; spec pin `espressif32@6.7.0` |
| atmelavr | 5.3.0 | AVR DUT |
| ststm32 | 19.7.1 | Nucleo DUT |
| native | 1.2.1 | host Unity tests |

| Package | Version |
|---|---|
| framework-arduinoespressif32 | 3.20016.0 (Arduino-ESP32 2.0.16) with 6.7.0 |
| toolchain-xtensa-esp32 | 8.4.0+2021r2-patch5 |
| tool-esptoolpy | 1.40501.0 (esptool 4.5.1) |
| framework-arduino-avr | 5.4.0 |
| toolchain-atmelavr | 1.70300.191015 (avr-gcc 7.3.0) |
| framework-arduinoststm32 | 4.21200.0 (STM32duino 2.12.0) |
| framework-cmsis / -dsp | 2.60300.0 (6.3.0) / 1.16.2 |
| toolchain-gccarmnoneeabi | 1.120301.0 (arm-none-eabi-gcc 12.3.1) |
| tool-scons | 4.40801.0 (pulled by PIO 6.1.19; previously cached 4.40600.0) |

Controller libraries resolved during the legacy esp32 build (`^2.5.9` / `^1.11.9`
ranges): Adafruit SSD1306 **2.5.18**, Adafruit GFX Library **1.13.0**, Adafruit
BusIO **1.17.4**. Per spec 9.1 (U-16) the controller `platformio.ini` must pin
these exactly (`@2.5.18`, `@1.13.0`, `@1.17.4`); that file is owned by the
firmware/esp32 task, not this one.

DUT pins (`firmware/dut/{avr,stm32}/platformio.ini`) use exactly the versions above;
`pio project config` parses both files (`pio_project_config_{avr,stm32}.log`).

## 4. Legacy firmware clean builds (step 0.5; toolchain probe only, not evidence)

Built from copies in a scratch directory with `PLATFORMIO_BUILD_DIR` outside the
repo (no `.pio` in `legacy/`). Network WAS available and used by PlatformIO
(library and scons downloads), so this does not demonstrate offline builds.

| Project / env | Result | Resource use | Log |
|---|---|---|---|
| legacy/firmware/esp32 `esp32dev` | SUCCESS, 111 s (incl. library downloads) | RAM 8.2 %, flash 25.5 % | `legacy_esp32.log` |
| legacy/firmware/nano `nanoatmega328` | SUCCESS, 21 s | RAM 25.9 %, flash 20.6 % | `legacy_nano.log` |
| legacy/firmware/stm32 `nucleo_f446re` | SUCCESS, 2.7 s | RAM 1.2 %, flash 3.2 % | `legacy_stm32.log` |

No compile failures. See `known_issues.md` for observations.

## 5. DUT environment smoke builds (stub sources)

No DUT sources exist yet. To validate the pins, the two DUT projects were copied
to scratch, a trivial `main.cpp` was added (it `#error`s unless
`AF_FAULT/AF_DUT_IF/AF_BOARD` are defined; it prints `AF_FW_VERSION`), and
`tools/build_dut.py --fault 0` built all seven envs successfully
(`stub_dut_<board>_<if>.log`): uno_uart, uno_i2c, nano_uart, nano_i2c,
nucleo_uart, nucleo_spi, nucleo_i2c. Only compiler warnings: AVR framework core
`new.cpp` unused-parameter (from `-Wextra`, framework code). `inject_version`
warned `nogit` because the scratch copy has no git repository. This is a
toolchain check only; it does not test any DUT behaviour.

## 6. Reproduce

```
python3 -m venv .venv && . .venv/bin/activate
pip install -r tools/requirements.txt "platformio==6.1.19"
pytest tests/model -v
pio test -d firmware/esp32 -e native            # NOT VERIFIED here: firmware/esp32/platformio.ini absent at time of writing
pio run  -d firmware/esp32 -e measurement       # NOT VERIFIED (same reason)
python tools/build_dut.py --board uno --if uart --fault 0   # exits 3 until DUT sources exist
python tools/inject_version.py --print                       # shows version/hash that would be injected
```

First builds download packages (network required once); afterwards `~/.platformio`
caches them. A truly offline fresh install (empty `~/.platformio`) was **NOT
VERIFIED**. ST0-04 "fresh dependency install" for the real environments remains
open until the controller and DUT sources exist.

## 7. Scripts

- `tools/inject_version.py`: PlatformIO pre-script defining `AF_FW_VERSION`
  (env `AF_FW_VERSION`, else `VERSION` file, else `0.1.0-dev`) and `AF_GIT_HASH`
  (env, else `git rev-parse --short=12 HEAD`, `-dirty` suffix, else `nogit` with a
  warning; `AF_REQUIRE_GIT=1` makes it an error).
- `tools/build_dut.py`: wrapper per spec 9.1; fails with exit 2 (bad
  combination/args), 3 (pio missing or no DUT sources), else pio's status.
- `.github/workflows/ci.yml`: jobs model, native, esp32, dut (matrix). Not run
  (no CI runner here); YAML parse-checked only.
