# Technical contribution assessment

## What the system is (verified in source)
- **Controller (ESP32):** seeded xorshift PRNG; frame builder; 10 mutation classes (VALID, EMPTY, MAX_LEN, OVERLENGTH, BAD_CHECKSUM, TRUNCATED, RANDOM, BAD_HEADER, BAD_LEN, SEQ_JUMP) in `core/mutation.cpp`; time-phased weighted scheduler (`core/campaign.cpp`: BASELINE 0-5 s, BOUNDARY 5-10 s, OVERLENGTH, CHECKSUM, MALFORMED, RANDOM up to 30 s, then FREEFORM); expected-reply oracle; heartbeat-pin liveness monitor; DIAG boot/fault counters; recovery; replay and delta-debugging minimiser (`core/ddmin.cpp`, `core/replay.cpp`, `failure/`); JSONL logging.
- **Target (STM32 NUCLEO-F446RE):** one shared frame parser (`firmware/dut/common/af_dut_protocol.h`) behind UART, SPI-slave and I2C-slave front ends, with seeded faults F1-F5 and an optional IWDG.
- **Interfaces:** UART 9600 8N1, SPI mode 0 at 100 kHz, I2C 100 kHz address 0x10, one DUT at a time.

## What problem it addresses
Cheap, standalone, hardware-in-the-loop robustness testing of serial-protocol parsers in microcontroller firmware, without an emulator, a PC fuzzing host, or instrumentation of the target.

## Honest novelty assessment
| Element | Novel? | Comment |
|---|---|---|
| Standalone ESP32 as fuzzing master over UART+SPI+I2C | Engineering novelty, modest | A PC with a USB-serial/SPI/I2C adapter running a generic protocol fuzzer can do the same; the point is cost, portability and standalone operation. A fair related-work comparison must address this. |
| Phase-weighted mutation scheduling | Not novel as an idea | Staged/weighted generation is common. Its value here is unproven because there is no ablation. |
| Mutation classes | Not novel | Standard boundary/malformed-field classes for a length-prefixed, XOR-checked frame. |
| Heartbeat + DIAG-counter liveness oracle with outcome taxonomy (hang vs reset vs comm error vs silence) | Reasonable contribution | The distinction between "no reply", "hang" and "reset" using an independent heartbeat pin and a boot counter is practical, and it is where the bring-up exposed real traps. Needs a false-positive/negative study to be defended. |
| Deterministic seeded replay | Good practice, not novel | Value is reproducibility. Hardware evidence: same seed gives identical per-sequence results (3 protocols). |
| Delta-debugging minimiser | Not novel (a known technique) | Application to a hardware target is the contribution, and no hardware minimisation result exists yet. |
| Bring-up lessons (unsigned timestamp wrap, ISR/sample ordering, clock accuracy, BUSY latching, wiring crossings) | Useful empirical content | Genuine, documented, reproducible. Strongest "experience" section; frame as lessons for HIL fuzzing, not as an algorithm. |

## Is the mutation engine sufficiently developed?
It is competent but small: structure-aware mutations of a single fixed frame format. It does not do coverage guidance, state-machine modelling, multi-frame sequences or payload-content-aware mutation. This is why F4 (payload[0]==0x7E with length>=16) and F5 (max-length payload[0]==0xFF) were never triggered: random payload bytes make a specific first-byte pattern rare. That is a measured limitation and a good experimental hook (a payload-prefix mutator).

## Is the scheduling technically interesting?
Only if shown to matter. A fixed time-phase table is a design choice, not a finding. An ablation (phase schedule vs uniform weights vs adaptive weights, measured as time-to-detection over seeded faults) would turn it into evidence. Without it, describe it as the implemented design.

## Does automatic failure detection give a useful contribution?
Yes, with a caveat. Hang and reset detection worked on seeded F1, F2 (long runs) and F3: heartbeat loss, reset detection through the boot counter, and recovery, with one recovery per loss (no blind repeated resets). Caveats: tiny n, author-designed faults, and a false-positive rate that is only measured as 0 in 2,750 clean tests after a bug fix; a long clean-DUT control is missing.

## Replay and minimisation
Meaningful in principle (reproducing and shrinking a failing input is what makes fuzzing results actionable), but there is currently no hardware evidence. Do not present it as validated.

## Does it demonstrate robustness testing or only communication testing?
Both, in different parts. The fault-free campaign is predominantly communication/conformance testing (about 60% VALID frames; baseline and boundary phases only). Robustness testing (malformed-input hangs and resets) is demonstrated only in the seeded-fault runs.

## Strongest defensible contribution
"A low-cost, standalone, reproducible hardware-in-the-loop fuzzing testbed with a liveness oracle that separates silence, hang and reset, evaluated on a real MCU with seeded faults, together with the hazards that this class of testbed exposes." Do not claim a new fuzzing algorithm, state-of-the-art detection, or superiority over existing tools.
