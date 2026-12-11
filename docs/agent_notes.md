# Agent notes (Stage 0.1)
Questions / observations while reading the Master Specification are appended here.

## 2026-12-10 — Golden vectors available (model agent)
- `tests/vectors/golden.json` (1.4 MB), `tests/vectors/golden_vectors.h` (plain C++11, compiled OK with `g++ -std=c++11 -Wall`), generator `tests/vectors/gen_vectors.py`
  + `tools/gen_golden_header.py` (`--check` verifies the header is current). Regenerate: `.venv/bin/python tests/vectors/gen_vectors.py && .venv/bin/python tools/gen_golden_header.py`.
- PRNG version `xorshift32-reject-v2`; seed 0 REJECTED (no remap). See docs/decision_log.md DL-003 for 14 binding interpretations (draw order, 0xA5 redraw, wire_seq,
  outcome labels incl. EXPECTED_SILENCE, frame_xor convention, campaign `prng_before` includes selection draw).
- Header contents: PRNG streams (5 seeds, 100 values + sha256 of 10,000), prng_range v2+v1, prng_byte, xor cases, expected table, phase table + probes, 2000 frame vectors
  (10 classes x 100 seeds x {uno_uart, uno_i2c}), 2 campaigns (full cases) + 4 300 s stream digests (IT-01), oracle matrix (70 rows), heartbeat cases, ddmin case.
- Python model: `tools/af_model/` (import with `tools` on sys.path). Schemas in `schemas/` (run_start requires `prng` and `seed`).
- 2026-12-10: renamed to canonical BAD_CHECKSUM / NAK_LENGTH / NAK_CHECKSUM; SPI DIAG read = 12 bytes (DL-004). Re-pull golden_vectors.h.

## Stage 0.7 (C++ core) notes
- PlatformIO fetched Unity, platform `native`, and the three Adafruit libs from the registry during this work (global ~/.platformio changed; tool-scons was reinstalled). Later runs are cache-only.
- `pio run -e measurement` compiles core/config for xtensa but cannot link until src/main.cpp (setup/loop) exists (other agent's scope).
- UT-18 hazard: BAD_HEADER with 0xA5 in SEQ -> see decision_log DL-C01 item 7.

## ddmin / exact-replay engine (core/ddmin, core/replay) -- sub-agent note
- Files: `firmware/esp32/src/core/{ddmin,replay}.{h,cpp}`; tests `test/native/{test_ddmin,test_replay}.cpp`, generated `test/native/ddmin_trace_vectors.h`; `test_parity.cpp` ddmin check is now a true replay of DDMIN_*; `run_ddmin_tests/run_replay_tests` registered in `test_common.h`/`test_main.cpp` (one-line additions).
- API (callback form, no heap, fixed buffers): `afmin::minimise(orig, orig_len_bytes, MutClass, ProbeFn probe, ctx, target_signature, budget_probes=64) -> afmin::Result` (status OK / BUDGET_EXHAUSTED partial / REJECTED_BAD_INPUT; probes_used, reproductions, min_frame, kept_orig_index, removed ranges, ratio_permille). `ProbeFn` returns the observed failure signature (0 = none); a candidate is kept only if it equals the target. `afreplay::replay(stored, len, Mode::COLD|WARM, R, Callbacks{ctx,reset,transmit,failed}) -> {status,k,R,class}`; missing bytes / R=0 / len>64 / missing callbacks (cold needs reset) are REJECTED; the callback gets a fresh scratch copy of the stored bytes each iteration.
- Names are namespaced (`afmin`, `afreplay`) because `failure/ddmin.{h,cpp}` (stepper) and `failure/probe.h` `ReplayEngine` already exist from the concurrent firmware agent; they were not touched. Wiring the callback API to ProbeMachine is left to that agent (or the stepper can stay as is; both are parity-tested against the same Python reference).
- Deliberate deviation from Python: COLD replay without a reset callback is rejected (Python tolerates reset=None).
- Candidate-trace vectors were generated once with a throwaway script from `af_model.replay.ddmin` (7 scenarios: DDMIN_ORIG/7E, BAD_CHECKSUM always, BAD_HEADER never, BAD_LEN two-byte oracle, budget 5, 1-byte, empty payload), recording every candidate frame in order.
- Evidence: HOST_TESTED only, synthetic oracle; no hardware, no wire/analyzer evidence (EV-04 / HW-07 remain open).

## 2026-12-10 — AVR Uno DUT (AVR agent)
- Sources in firmware/dut/avr/src (main.cpp, af_trigger_frames.h); details, deviations and caveats in decision_log DL-A01. COMPILED ONLY.
- Spec problems seen: §19.7 fault list differs from §9.4.2 (implemented §9.4.2); §9.4.3 "parse in loop()" replaced by parse-in-onReceive for the I2C write->read race; §9.6.4 says requestFrom(0x10,4) but DIAG replies are 11 B so the controller must read 11 for DIAG; PlatformIO AVR LTO drops unreferenced `.init3` code unless marked `used`.

## Stage 0/1 controller firmware (application layer) — agent "firmware app" (2026-12-10)
Evidence: COMPILED for `-e measurement` and `-e test` (links; RAM 69.6 kB / 21.2 %, flash 320.8 kB / 24.5 % measurement). Logic HOST_TESTED (46 new Unity tests, 134 total, native). NOTHING has run on hardware.
Files: `src/main.cpp`, `src/campaign_runner/{app_main,app,runner}`, `src/logging/event_logger`, `src/ui/{cli_parser,indicators,oled_ui,ui_config}`, `src/monitoring/{heartbeat_ring,heartbeat_isr}`, `src/transport/{transport,transport_logic,uart_transport,i2c_transport,spi_transport,arduino_io}`, `src/faults/{dut_reset,diag_poller}`, `src/failure/{failure_record,store,ddmin,probe}`, `src/storage/nvs_index.h` (stub).
Tests: `test/native/test_{logger_fmt,logger_fmt_runner,cli,heartbeat_edges,heartbeat_edges_failure}.cpp` + `test_logger_fmt_sim.h`.

### Requests to other owners
1. **schemas/run.schema.json: add `cli_resp`** (`n`,`t_us`,`ev:"cli_resp"`,`cmd` string, plus free members such as `ok` bool). Command answers other than START/errors are emitted as `cli_resp` (spec 9.8: "each command answers with one JSON line"). Today the only schema-invalid line the firmware can emit is `cli_resp`. Also useful: an `instrumentation_invalid` event for heartbeat-ring overflow (currently only `run_end.hb_overflow` and the logger's internal invalid mask carry it) and a `stopped_by:"operator"` field on `run_end` (an operator STOP currently ends as COMPLETED/EVENTS_FOUND, the verdict vocabulary has no value for it).
2. **Idle (no run) output is '#'-prefixed** (`#{"n":..,"ev":"cli_resp",...}`) with its own counter, because tools/logger.py requires the first event to be `n=1` and rejects any other `{` line before it. Lines emitted inside a run are plain. START's response is the `run_start` event itself. Replay/minimise events are emitted after run_end, hence '#'-prefixed. A host tool must strip the '#'.
3. **test_main.cpp is not mine**: my suites are appended via `-Wl,--wrap=_Z16run_parity_testsv` in `[env:native]` (wrapper in `test_heartbeat_edges.cpp`). If the core agent adds `run_app_tests()` to `test_main.cpp`, delete the wrap flag and the two `extern "C"` lines.
4. core API wishes (none blocking): `clock_elapsed_ms()` exists in core/campaign.cpp but is not declared in campaign.h (runner.cpp forward-declares it). `Diag` has no SEQ field, so a DIAG reply cannot be matched to its request (a stale DIAG would be accepted).
5. core/ddmin.h (afmin) and core/replay.h (afreplay) appeared while I worked. I reuse `afmin::rebuild_candidate` and `afreplay::classify/class_name`. `failure/ddmin` is the non-blocking stepper needed by the hardware state machine (callback form cannot wait for a reset+observe); it is parity-tested against golden DDMIN_* (same 8 probes, same 7-byte result).

### Behaviour notes
- Hardware-facing code is behind adaptor interfaces (`transport::ByteIO`, `I2cBus`, `DutReset::Pin`, `evlog::Sink`), so UART/I2C transport logic, reset gate, runner, replay/minimise engines run on the host against a mock DUT built from `firmware/dut/common/af_dut_protocol.h`.
- Baseline DIAG is requested before the first frame (spec lists K=50 / after recovery / run end only): without a baseline a boot change in the first 5 s could not be detected. DIAG uses no PRNG draw, so the test-case stream is unaffected.
- Cold replay/minimise probes wait for the 2 s reset grace to end before observing (liveness is ignored during grace, 9.6.2), so a cold probe takes about 3 s; a 64-probe minimise is about 3 min.
- I2C DIAG reads 11 bytes (the spec defines only the 4-byte reply for I2C): ASSUMPTION, needs the DUT I2C firmware to agree.
- DUT liveness verdict EVENTS_FOUND = liveness loss, reset, UNEXPECTED_REPLY/WRONG_STATUS/WRONG_SEQUENCE (spec 7.1 line 373 lists "liveness loss, reset or unexpected reply"). SILENT_GAP and AMBIGUOUS do not by themselves give EVENTS_FOUND.
- `FAKEHB <0|1>` (test build) = synthetic 100 ms heartbeat pushed from the foreground (ISR detached while on); `SIMFAIL <0|1>` = stop that heartbeat (simulated stall). Argument semantics are my assumption; the spec names the commands only.
- `RESET` = clear controller configuration/abort run (not a DUT reset; `DUTRST` is the DUT pulse and is refused unless `-DAF_RESET_VALIDATED=1`).
- Log volume: tx lines up to ~330 B; at 115200 baud (11.5 kB/s) a 50 ms-interval profile with long frames can approach the pipe limit. Overflow is never silent: it invalidates the run. If needed raise `-DAF_LOG_BAUD` together with `logger.py --baud`.

## 2026-12-10 — Analysis tools (analysis agent)
- `tools/analyze.py` (rewritten, API-compatible with the skeleton), `tools/run_matrix.py`, `tools/la_decode.py`, `tools/make_figures.py`, `tools/plans/{_cells,ev00..ev04}.yaml`. Decisions: DL-AN01.
- Tests: `. .venv/bin/activate && python -m pytest tests -q --ignore=tests/vectors`. New: tests/host/{test_pl_pipeline,test_pl04_la_decode,test_run_matrix}.py (+ synth.py, recompute_independent.py), tests/model/test_analyze_stats.py. tests/model/test_analyze.py CLI test now uses flags MEASUREMENT and 5 frames (3 warm-up + 2 judged) because the validity filter and warm-up exclusion now apply.
- Needs the firmware agent: (a) a pause/resume event or paused time in the log (throughput "active" time is currently = controller span, paused_s = NA); (b) confirm the CLI reply format (`{"ok":true,...}` assumed) and WIRING_CHECK pass criterion; (c) `diagpoll` value in run_start would remove the experiment_id `_DP0/_DP1` convention; (d) fcount/boot behaviour across reset (U-14, NOINIT_REINIT) is assumed, not verified.
- Nothing analysed real data; data/ and results/ were not written by these tools or tests.

## SPI master transport (agent: SPI, 2026-12-10) — COMPILED / HOST_TESTED
Files: firmware/esp32/src/transport/spi_transport.{h,cpp}, arduino_spi.{h,cpp}; tests test/native/test_spi.cpp + test_spi_mock.h (mock NC-07 slave); platformio.ini native filter + wrap.
Slave timing contract (Uno/Nucleo SPI slave, mode 0, MSB first, SS active low, default SCK 100 kHz):
- W transaction: first byte of a frame is 0xA5; slave must (re)start frame hunting at each SS falling edge and discard any previously staged reply there. Stage the reply after the SS RISING edge of the W.
- Reply (or DIAG) must be staged and readable <= 1000 us after W SS-rise ideally, and in any case <= 4000 us (controller gives up on RDY=0 after 4000 us; reads at +1000, +2000, ... max 8). Not staging = "no reply" (Expect::NONE).
- R transaction: master clocks 5 (reply) or 12 (DIAG) bytes of 0x00 on MOSI; byte 0 on MISO = RDY (0x01 staged / 0x00 none), then 5A SEQ_L SEQ_H STATUS, or 5B ... XOR (11 bytes). RDY=0 reads must not disturb state; the bytes after RDY=0 should be 0x00. MOSI 0x00 bytes of an R must NOT be parsed as a frame (they are not 0xA5; do not let them reset a staged reply).
- Single-read semantics: clear the staged reply after one RDY=1 read; also clear on expiry (>= ~100 ms, must be >= 4 ms). Preflight verifies the second read is RDY=0.
- MISO must be high-Z or driven valid between transactions while SS is high; the controller has a 10 k pull-up, so a non-driving slave reads 0xFF (classified SLAVE_ABSENT).
- Controller CS timing: setup 20 us, hold 20 us, >= 50 us CS-high between transactions; a 64-byte W blocks the ESP32 loop ~5.2 ms at 100 kHz (45-byte overlength ~3.7 ms).
- AVR: SPI slave byte ISR at 100 kHz leaves ~1280 cycles/byte at 16 MHz; SPDR must be preloaded before the first SCK of each R (RDY byte) — the first byte after SS fall cannot be computed on the fly.
Open: profile rate (1 MHz) vs actual clock (100 kHz) in run_start log; no uno_spi profile; GPIO5 strapping; 5 V MISO into 3.3 V GPIO19 (DL-003.1).

## Uno SPI slave EXTENSION (agent: AVR DUT SPI, 2026-12-10) — COMPILED / HOST_TESTED, label all results "extension"
- New: firmware/dut/avr/src/af_spi_slave_model.h, test/test_uno_spi_model.cpp, `uno_spi` env, `AF_DUT_IF=SPI` branch in main.cpp, build_dut.py `--board uno --if spi`. Decisions/derivations/limits: DL-SPI01 in decision_log.md (read items 8-12 before wiring: 4 lines need level shifting, CS needs a pull-up, first SCK >= 20 us after CS fall, 100 kHz max until bench-checked).
- Host test: `cd firmware/dut/avr && g++ -std=c++11 -Wall -Wextra -Isrc -I../common -o /tmp/t test/test_uno_spi_model.cpp && /tmp/t` (73 checks). It is NOT part of the pio native suite (test_main.cpp belongs to the core agent).
- Open for the SPI master agent: R must clock 5 (data) / 12 (DIAG) zero bytes; frames with all-zero bytes are indistinguishable from reads.

## 2026-12-10 — Hardware-validation runner (agent: hw-validate) — HOST_TESTED on a SYNTHETIC (SIM) controller only; nothing ran on hardware
- Files: `tools/hw_validate.py`, `tools/hw_report.py`, `tools/plans/hwval/hwval_{uart,i2c,spi}.yaml`, `tests/host/test_hw_validate.py`, `test_hw_validate_pipeline.py`, `test_hw_report.py`,
  `docs/hardware/validation_procedure.md`, `results/hardware_validation/{README.md,templates/}`. Decision record: DL-HWV01. Firmware, run_matrix, logger, analyze, schemas were NOT edited.
- Plans live in `tools/plans/hwval/` (not `tools/plans/hwval_*.yaml`): `run_matrix.list_plans()` globs every non-underscore `tools/plans/*.yaml` and `test_run_matrix.py` loads/expands all of them
  (they must have `cells` from `_cells.yaml`, and `_cells.yaml` has no Uno-SPI cell). Lead options: skip `hwval_` in `list_plans()`, or add cells `U3` (uno_spi) so plans can sit beside the others.
- **Controller CLI gaps found (exact commands needed; firmware not edited):**
  1. `TX <hex-bytes> [<count>]` - send an operator-specified raw frame (optionally repeated). Needed for: invalid CMD byte (no mutation class changes CMD), same-frame repeat, exact length probes.
  2. `INTERVAL <ms>` - override `interval_ms` (0 = back-to-back) for the next START. Needed for a true back-to-back / minimum-gap test.
  3. `CLASS <VALID|EMPTY|MAX_LEN|OVERLENGTH|BAD_CHECKSUM|TRUNCATED|RANDOM|BAD_HEADER|BAD_LEN|SEQ_JUMP>` - force one class for the next START. Today per-category trial counts are only reached statistically via phase weights.
  4. `PREFLIGHT <uart|i2c|spi>` - report `transport.begin()` status (and for I2C the endTransmission() code of an address-0x10 probe) without a test frame. Today the first transport status appears only after START/DIAG, which transmits and is gated.
  5. `HBRAW <window_ms>` (extension) - edge count plus min/max interval in a window, to check heartbeat period without timed polls. 6. `VERSION` should include a firmware image sha256/build id (host cannot record a binary hash today).
- **`tools/run_matrix.py exchange()` cannot talk to the firmware as documented above**: idle command replies are `#`-prefixed (item 2 of the firmware-app notes) and `exchange()` does `json.loads(raw)` on the raw line, so every reply fails to parse and it raises "no reply" after 20 reads.
  `hw_validate.ControllerLink.exchange` strips the `#` and matches `cmd`. run_matrix real-mode (`pre_steps`, `config_commands`) should be fixed the same way; not touched (not my file).
- `exchange()`/`real_opener()` also open the port with default DTR/RTS, which resets an ESP32 DevKit; run_matrix does not wait for boot before sending config commands. hw_validate waits 2.5 s after each open and drops the input buffer.
- The Uno profile for SPI (`uno_spi`) does not exist yet in `board_profile.cpp` / `tools/af_model/profiles.py` (checked by `hw_validate.py audit`, which reads the sources at run time, so it will clear once the SPI agent lands the profile). SIM cannot generate SPI traffic until the model has the profile.
- Sequence caveat for results: `HARDWARE VERIFIED` here means the four levels in docs/hardware/validation_procedure.md section 4. It contains no logic-analyzer evidence, so it does not satisfy G1/G2 (spec 23) or HW-07/HW-10/HW-11 by itself.
- Not implemented: replay/minimise on hardware (needs validated reset HW-06), DIAG ground-truth/seeded-fault checks (HW-12/13), analyzer capture import (`la_decode.py` is separate), automatic Uno flashing (operator confirms), combined `campaign_summary.json` with a fixed (overwritable) name - timestamped files only.
- Deliverables A-F in `hw_report.py` are an ASSUMED mapping (the lead's letters were not in the task text): A environment+wiring, B electrical preflight, C software checks, D per-protocol results, E failures/gaps, F final status.

## 2026-12-10 - Nucleo target switch (config/profiles agent)
- See DL-NUC01. `nucleo_spi` nominal rate is now 100 kHz in C++ and Python (golden vectors regenerated). run_start `rate` for SPI is SpiTransport::clock_hz(). Wire the I2C pair as GPIO21(SDA)->PB9, GPIO22(SCL)->PB8 (lead's table swapped them; from memory, verify). USART3 PC10/PC11 replaces the spec's USART1 for the Nucleo: the DUT firmware must follow.
- Question for the transport owner: add `virtual uint32_t clock_hz() const` to `transport::Transport` so the runner needs no name check/static_cast.

## 2026-12-11 — Nucleo-F446RE DUT (STM32 agent) — COMPILED / HOST_TESTED, details in decision_log DL-N01
- I2C WIRING WARNING: peripheral-correct mapping is I2C1 SCL = PB8 (D15), SDA = PB9 (D14) (STM32duino F446 pin tables; ST datasheet not read: "from memory, verify"). Wire ESP32 GPIO21 (SDA) -> PB9 (D14) and GPIO22 (SCL) -> PB8 (D15). The lead's table (GPIO21 -> PB8, GPIO22 -> PB9) is swapped; fix pin_map/wiring docs before wiring.
- Build: `python3 tools/build_dut.py --board nucleo --if {uart,spi,i2c,all} --fault N`. Host test: `cd firmware/dut/stm32 && g++ -std=c++11 -Wall -Wextra -Isrc -I../common -I../avr/src -o /tmp/t test/test_stm32_logic.cpp && /tmp/t` (71 checks). Not in the pio native suite.
- Heartbeat is a gated TIM7 ISR by default (stops on main-loop hang/stall, matching 9.4.2); AF_HB_GATED=0 is non-spec. Spec 9.4.1 text ("no timer interrupt") differs; lead decision requested.
- nucleo_all is an extension; label combined-campaign results as such. NUCLEO-F446RE identity unverified (NC-01).

## 2026-12-11 - Controller CLI additions for the validation runner (agent: controller-cli) - HOST_TESTED + COMPILED only; nothing flashed
- Files: `ui/cli_parser.{h,cpp}`, `campaign_runner/{runner,app}.{h,cpp}`, `logging/event_logger.{h,cpp}`, `schemas/run.schema.json` (additive), `test/native/test_cli_ext.cpp` (+ `--wrap=_Z15run_ddmin_testsv` in platformio.ini), `tools/run_matrix.py` (exchange() only), tests `tests/host/test_run_matrix.py`, `tests/model/test_schema.py`.
- Grammar: `TX <hex> [<count>]` (1..64 bytes, count 1..100; TX lines may be up to 136 chars, all other commands stay 128), `EXPECT <ACK|NAK_LEN|NAK_CRC|NONE|UNKNOWN>` (NAK_LENGTH/NAK_CHECKSUM accepted), `INTERVAL <0..60000>`, `CLASS <VALID|EMPTY|MAX_LEN|OVERLENGTH|BAD_CHECKSUM|TRUNCATED|RANDOM|BAD_HEADER|BAD_LEN|SEQ_JUMP|BAD_CRC|ALL>`, `PREFLIGHT <uart|i2c|spi>`, `HBRAW [<100..10000>]`, `VERSION` (+`image`). `RESET` clears INTERVAL/CLASS/EXPECT.
- TX is a run with `mode:"manual"` (run_start seed 0, `manual_id`, `manual_expect`, `manual_len`, `manual_count`); tx events carry `cls/phase:"MANUAL"`, `manual:true`; no PRNG/campaign involved. Unique id = incrementing `manual_id` (per power cycle) plus the store record id. Failure records from a manual run have seed 0 and EXPORT prints `"seed":"manual"` (hw_validate must tolerate a string there).
  Declared EXPECT -> normal oracle outcome events. No EXPECT (UNKNOWN) -> NO outcome event, tx expect=UNKNOWN, counted in run_end `unconfirmed`. Repeats of one frame reuse one SEQ, so the correlation history is reset per repeat (no cross-repeat DUPLICATE/LATE detection). Manual runs still do the baseline/final DIAG unless `DIAGPOLL 0`.
- INTERVAL replaces Profile::interval_ms (run_start reports it). "Transport minima" are enforced structurally only: the next frame is never sent before the previous reply/timeout completed (UART tx_end, I2C/SPI blocking transactions); no additional per-transport floor was added (transport/ is not mine).
- CLASS: only with MODE fuzz (START refuses otherwise). The class-selection PRNG draw is still made and discarded, so `CLASS ALL` output is byte-identical to no CLASS (tested); a forced class's stream differs from the unforced one after the first frame.
- PREFLIGHT: SPI = begin() result (its built-in 3-try preflight) + spi_status/preflight_passed/clock_hz/boot. I2C and UART: begin() proves only that the port/bus opened; then ONE DIAG request (read-only, not a fuzz frame) is sent. I2C reports `addr_ack` (endTransmission code of that DIAG write; an address-only probe needs an I2cTransport change that I did not make) and `diag_reply`. UART has NO passive probe: `loop_free` is true unless >= 6 bytes echoed back with no DIAG reply; no reply does not prove the DUT absent - heartbeat/DIAG evidence is required.
- HBRAW window: pops the ISR ring itself for the window (non-blocking, busy for the duration): edges, isr_edges, overflow, first/last edge us, min/max interval us (0 if < 2 edges).
- VERSION `image` = FNV-1a32 of "fw|git|flags" (8 hex). It identifies the strings, not the binary; two different binaries with equal strings collide. No flash is read. Real sha256 of the binary must still be recorded by the host.
- Not done / unresolved: tests 2 in tests/host/test_hw_validate.py (`test_pin_consistency_detects_mismatch`, `test_firmware_audit_reports_blockers_from_sources`) fail; they read pin/profile sources changed outside my files (not caused by this work, not investigated further).

## 2026-12-11 hw-validate agent: Nucleo target adaptation (DL-HWV02)
- `tools/hw_validate.py` now has `--target nucleo|uno` (default nucleo) on instructions/confirm/audit/run; `tools/hw_report.py` reads `target` from the stored data (no field = Uno-era data). Uno path kept (`LINES`, `PROTOCOL_CFG` are still the Uno tables; Nucleo: `LINES_NUCLEO`, `PROTOCOL_CFG_NUCLEO`, helpers `lines_for/protocol_cfg_for`).
- New Nucleo record fields: `target`, `identity_photo`, `mcu_marking`, `rails.{resistance_n3v3_e3v3_ohm,resistance_n5v_e3v3_ohm,nucleo_5v_v,nucleo_3v3_v,ioref_v,esp_3v3_backfeed_v,esp_3v3_v}`, `jumpers.{cn2,jp5}`, `i2c.{sda_pullup_ohm,scl_pullup_ohm,sda_idle_v,scl_idle_v,swap_confirmation_typed}`, `spi.miso_pullup`. Prompt order is in `_collect_nucleo`; tests mirror it (`answers(..., target="nucleo")`).
- Plans: `tools/plans/hwval/hwval_nucleo_{uart,i2c,spi}.yaml` (nucleo_uart_9600 / nucleo_i2c / nucleo_spi, 100 kHz SPI). `load_hw_plan(proto, dir, target)` still DEFAULTS to "uno" (legacy callers); the CLI passes the target explicitly.
- SimStream takes `target`; BOARD must equal it and PROFILE must start with `<target>_`.
- Nucleo firmware audit is a text search of firmware/dut/stm32/src for the protocol name: as of 2026-12-11 the real audit finds no blockers for UART/I2C/SPI (a name match only, not proof the DUT code works).
- Working values NOT from the spec (flagged): ESP32->Nucleo VIH 0.7 x Nucleo 3V3, ESP32 3V3 back-feed <= 0.5 V, pull-up window 2-5 kOhm / STOP < 1.5 kOhm (NC-06 text), idle >= 2.8 V (NC-06), MISO pull-up NOT_FITTED = advisory (ELECTRICAL stays PARTIAL), CN2 OFF = advisory. All STM32 facts from memory.
- Not done: no hardware, no real serial port; identity (U-06), pull-up values (U-12) remain unmeasured; docs/hardware/{pin_map,wiring_tables,safety_checklist}.md untouched (not mine).
