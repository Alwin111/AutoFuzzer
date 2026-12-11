// AutoFuzzer AVR DUT -- Arduino Uno R3 (ATmega328P) reference firmware (spec 9.4, 9.4.3, 19.1, NC-04/06/08).
// One source, three interface builds selected by -DAF_DUT_IF=UART|I2C|SPI (injected by tools/build_dut.py), plus
// -DAF_FAULT=0..5 and -DAF_BOARD=UNO|NANO. Fault builds are SYNTHETIC and disclosed (spec 9.4.2).
// STATUS: compiled only; NOT tested on hardware.
// AF_DUT_IF=SPI is an approved scope EXTENSION (decision_log DL-SPI01): NC-13 reserves SPI for the Stage 2
// Nucleo, so every Uno-SPI result must be labelled "extension". SPI slave pins: D10=SS(CS, active low),
// D11=MOSI, D12=MISO, D13=SCK, mode 0, MSB first; logic in src/af_spi_slave_model.h. D2/D3 unused (inputs).
//
// Pins (docs/hardware/pin_map.md 3.2): UART SoftwareSerial RX=D3 TX=D2 9600 8N1; heartbeat D4 (both builds);
// I2C slave 0x10 on A4/A5 (UART disabled, D2/D3 untouched = inputs, AVR pull-ups OFF). D0/D1 never used.
// Optional manual fault trigger (HW-12, default off): -DAF_MANUAL_TRIGGER=1 -> D7 to GND injects the
// documented trigger frame for AF_FAULT into the parser.
#include <Arduino.h>
#include <avr/wdt.h>
#include <avr/io.h>
#include <stdint.h>

#define AF_CAT_(a, b) a##b
#define AF_CAT(a, b) AF_CAT_(a, b)
#define AF_IFTOK_UART 1
#define AF_IFTOK_I2C 2
#define AF_IFTOK_SPI 3
#define AF_BDTOK_UNO 1
#define AF_BDTOK_NANO 2

#ifndef AF_FAULT
#error "AF_FAULT must be defined (-DAF_FAULT=0..5); build via tools/build_dut.py"
#endif
#ifndef AF_DUT_IF
#error "AF_DUT_IF must be defined (UART|I2C|SPI); build via tools/build_dut.py"
#endif
#ifndef AF_BOARD
#error "AF_BOARD must be defined (UNO|NANO); build via tools/build_dut.py"
#endif
#if (AF_FAULT < 0) || (AF_FAULT > 5)
#error "AF_FAULT must be 0..5"
#endif
#if AF_CAT(AF_IFTOK_, AF_DUT_IF) == 1
#define AF_IS_UART 1
#define AF_IS_I2C 0
#define AF_IS_SPI 0
#define AF_MAX_PAYLOAD 32          // UART profile (D-18)
#elif AF_CAT(AF_IFTOK_, AF_DUT_IF) == 2
#define AF_IS_UART 0
#define AF_IS_I2C 1
#define AF_IS_SPI 0
#define AF_MAX_PAYLOAD 16          // I2C profile (D-18)
#elif AF_CAT(AF_IFTOK_, AF_DUT_IF) == 3
#define AF_IS_UART 0
#define AF_IS_I2C 0
#define AF_IS_SPI 1
#define AF_MAX_PAYLOAD 32          // SPI profile (nucleo_spi 32/45); EXTENSION on the Uno
#else
#error "AF_DUT_IF must be UART, I2C or SPI for the AVR DUT"
#endif
#if !(AF_CAT(AF_BDTOK_, AF_BOARD) == 1 || AF_CAT(AF_BDTOK_, AF_BOARD) == 2)
#error "AF_BOARD must be UNO or NANO"
#endif

#ifndef DUT_DEBUG
#define DUT_DEBUG 0                // no serial printing anywhere in the frame path (spec 9.4.1)
#endif
#ifndef DUT_WDT
#define DUT_WDT 0                  // 1 = enable AVR WDT, 1 s, for optional reset-type tests
#endif
#ifndef AF_MANUAL_TRIGGER
#define AF_MANUAL_TRIGGER 0
#endif
#ifndef AF_FW_VERSION
#define AF_FW_VERSION "unknown"
#endif
#ifndef AF_GIT_HASH
#define AF_GIT_HASH "unknown"
#endif

#include "af_dut_protocol.h"
#include "af_trigger_frames.h"

#if AF_IS_UART
#include <SoftwareSerial.h>
#elif AF_IS_I2C
#include <Wire.h>
static_assert(BUFFER_LENGTH >= 32, "Wire buffer smaller than expected");
#else
#include "af_spi_slave_model.h"
#endif

static const uint8_t  PIN_UART_RX = 3, PIN_UART_TX = 2, PIN_HEARTBEAT = 4, PIN_TRIGGER = 7;
static const uint8_t  I2C_ADDR = 0x10;
static const uint32_t UART_BAUD = 9600;                      // NC-04: fixed, no 115200 on AVR SoftwareSerial

// ---- WDT release before main (avoids the classic WDT boot loop after F5's wdt_enable reset) -------------------
// `used` is REQUIRED: PlatformIO's atmelavr build uses LTO, which otherwise drops this .init3 function (verified
// by avr-nm: without it the symbol is absent). Reset cause is not logged (DIAG has no field for it).
void af_wdt_release(void) __attribute__((naked, used, section(".init3")));
void af_wdt_release(void) { MCUSR = 0; wdt_disable(); }

// ---- .noinit ground-truth state (D-19). Retention is NOT assumed (HW-13); see build tag below ------------------
static AfState af_state __attribute__((section(".noinit")));
static uint32_t af_build_tag __attribute__((section(".noinit")));

#define AF_STR2_(x) #x
#define AF_STR_(x) AF_STR2_(x)
static uint32_t build_tag() {            // FNV-1a over build identity (no __TIME__: keeps builds reproducible)
    static const char id[] = "AFUNO" AF_FW_VERSION "|" AF_GIT_HASH "|IF" AF_STR_(AF_DUT_IF) "|F" AF_STR_(AF_FAULT);
    uint32_t h = 2166136261u;
    for (uint8_t i = 0; id[i]; ++i) { h ^= (uint8_t)id[i]; h *= 16777619u; }
    return h;
}

#if !AF_IS_SPI
static AfDutParser<AF_MAX_PAYLOAD> parser(&af_state, AF_FAULT,
    af_dut::discard_gap_us(AF_IS_UART ? UART_BAUD : 0));        // I2C: no character time -> 3 ms floor
#endif
static AfHeartbeat heartbeat;

// DIAG flags bit1 = hardware watchdog enabled (set by glue, spec 9.4.1); XOR over bytes 1..9 recomputed.
static void patch_diag(uint8_t* r, uint8_t len) {
    if (DUT_WDT && len == af_dut::MAX_REPLY_BYTES && r[0] == af_dut::DIAG_SYNC) {
        r[6] |= 2; uint8_t x = 0; for (uint8_t i = 1; i <= 9; ++i) x ^= r[i]; r[10] = x;
    }
}

static void do_effect(uint8_t fx) {      // seeded-fault effects; the fault is already recorded (D-19)
    switch (fx) {
        case AF_FX_HANG:  for (;;) { __asm__ __volatile__(""); }            // while(1); interrupts stay enabled
        case AF_FX_STALL_2000MS: { uint32_t t = millis(); while ((uint32_t)(millis() - t) < af_dut::STALL_MS_F2) { } break; }
        case AF_FX_RESET: wdt_enable(WDTO_15MS); for (;;) { __asm__ __volatile__(""); }   // reset in ~15 ms
        default: break;
    }
}

static void state_setup() {
    if (af_build_tag != build_tag()) { af_state.magic = 0; af_build_tag = build_tag(); }   // different firmware: reinit
    af_state_boot(af_state);
}

static void heartbeat_service() {
    if (heartbeat.update(millis())) digitalWrite(PIN_HEARTBEAT, heartbeat.level ? HIGH : LOW);
}

#if AF_IS_UART
// ============================== UART build ==============================
static SoftwareSerial sw(PIN_UART_RX, PIN_UART_TX);

static void handle(AfResult& r) {
    if (r.effect != AF_FX_NONE) do_effect(r.effect);         // HANG/RESET never return; STALL returns, reply follows
    if (r.reply_len) { patch_diag(r.reply, r.reply_len); sw.write(r.reply, r.reply_len); }
}

#if AF_MANUAL_TRIGGER
static void manual_trigger() {
    static bool armed = true;
    const bool low = (digitalRead(PIN_TRIGGER) == LOW);
    if (low && armed) {
        armed = false;
        uint8_t f[64]; uint8_t n = af_build_trigger(AF_FAULT, AF_MAX_PAYLOAD, 0x1234, f);
        for (uint8_t i = 0; i < n; ++i) { AfResult r = parser.feed(f[i], micros()); handle(r); }
    } else if (!low) armed = true;
}
#endif

void setup() {
    pinMode(PIN_HEARTBEAT, OUTPUT); digitalWrite(PIN_HEARTBEAT, LOW);   // initial LOW
#if AF_MANUAL_TRIGGER
    pinMode(PIN_TRIGGER, INPUT_PULLUP);
#endif
    state_setup();
#if DUT_WDT
    wdt_enable(WDTO_1S);
#endif
    sw.begin(UART_BAUD);                                     // 8N1; RX on D3 via pin-change interrupt
}

void loop() {
#if DUT_WDT
    wdt_reset();
#endif
    heartbeat_service();
    while (sw.available() > 0) {
        const uint8_t b = (uint8_t)sw.read();
        AfResult r = parser.feed(b, micros()); handle(r);
        heartbeat_service();
    }
    AfResult t = parser.tick(micros()); handle(t);
#if AF_MANUAL_TRIGGER
    manual_trigger();
#endif
}

#elif AF_IS_I2C
// ============================== I2C build ===============================
// Parsing runs inside the TWI onReceive callback (STOP) rather than loop(): the controller issues the
// reply read ~100 us after STOP and a loop() poll cannot guarantee a staged reply by then. Fault EFFECTS are
// still executed from loop(). While an effect is pending/running (g_busy) incoming frames are ignored and reads
// return FF FF FF FF, as a hung/stalled main loop would. The TWI hardware still ACKs the address.
static volatile bool    g_busy = false;
static volatile uint8_t g_fx = AF_FX_NONE;
static uint8_t          g_def_reply[af_dut::MAX_REPLY_BYTES];
static volatile uint8_t g_def_len = 0;
static uint8_t          g_reply[af_dut::MAX_REPLY_BYTES];
static volatile uint8_t g_reply_len = 0;

static void absorb(const AfResult& r) {                      // call with interrupts masked (ISR or critical section)
    if (r.effect != AF_FX_NONE) {
        g_busy = true; g_fx = r.effect; g_def_len = r.reply_len;
        for (uint8_t i = 0; i < r.reply_len; ++i) g_def_reply[i] = r.reply[i];
    } else if (r.reply_len) {
        g_reply_len = 0; for (uint8_t i = 0; i < r.reply_len; ++i) g_reply[i] = r.reply[i];
        patch_diag(g_reply, r.reply_len); g_reply_len = r.reply_len;
    }
}

static void on_receive(int n) {                              // ISR context
    uint8_t buf[32]; uint8_t got = 0;
    while (Wire.available() > 0) { int c = Wire.read(); if (got < sizeof(buf)) buf[got++] = (uint8_t)c; }
    (void)n;
    if (g_busy) return;
    g_reply_len = 0;                                         // an unread reply from an older frame is stale
    const uint32_t now = micros();
    for (uint8_t i = 0; i < got && !g_busy; ++i) { AfResult r = parser.feed(buf[i], now); absorb(r); }
}

static void on_request() {                                   // ISR context; the master reads 4 (or 11 for DIAG)
    static const uint8_t none[4] = {0xFF, 0xFF, 0xFF, 0xFF};
    if (!g_busy && g_reply_len) { Wire.write(g_reply, g_reply_len); g_reply_len = 0; }
    else Wire.write(none, 4);
}

#if AF_MANUAL_TRIGGER
static void manual_trigger() {
    static bool armed = true;
    const bool low = (digitalRead(PIN_TRIGGER) == LOW);
    if (low && armed) {
        armed = false;
        uint8_t f[64]; uint8_t n = af_build_trigger(AF_FAULT, AF_MAX_PAYLOAD, 0x1234, f);
        noInterrupts();
        const uint32_t now = micros();
        for (uint8_t i = 0; i < n && !g_busy; ++i) { AfResult r = parser.feed(f[i], now); absorb(r); }
        interrupts();
    } else if (!low) armed = true;
}
#endif

void setup() {
    pinMode(PIN_HEARTBEAT, OUTPUT); digitalWrite(PIN_HEARTBEAT, LOW);
#if AF_MANUAL_TRIGGER
    pinMode(PIN_TRIGGER, INPUT_PULLUP);
#endif
    state_setup();
#if DUT_WDT
    wdt_enable(WDTO_1S);
#endif
    Wire.begin(I2C_ADDR);
    digitalWrite(A4, LOW); digitalWrite(A5, LOW);            // NC-06: internal pull-ups OFF (Wire.begin enabled them)
    Wire.onReceive(on_receive);
    Wire.onRequest(on_request);
}

void loop() {
#if DUT_WDT
    wdt_reset();
#endif
    heartbeat_service();
    noInterrupts();
    AfResult t = parser.tick(micros());                      // inter-byte timeout / F3 (shares parser with the ISR)
    absorb(t);
    interrupts();
#if AF_MANUAL_TRIGGER
    manual_trigger();
#endif
    if (g_busy) {
        const uint8_t fx = g_fx;
        do_effect(fx);                                       // HANG / RESET never return; STALL returns
        noInterrupts();
        if (g_def_len) { for (uint8_t i = 0; i < g_def_len; ++i) g_reply[i] = g_def_reply[i]; patch_diag(g_reply, g_def_len); g_reply_len = g_def_len; g_def_len = 0; }
        g_fx = AF_FX_NONE; g_busy = false;
        interrupts();
    }
}
#else
// ============================== SPI build (EXTENSION, DL-SPI01) ==============================
// Hardware facts used (ATmega328P datasheet, SPI slave mode; UNVERIFIED on the board): SPDR is single-buffered
// on transmit, double-buffered on receive; the SPI logic is only active while SS is low; MISO is tri-stated by
// the hardware while SS is high. We do NOT rely on that alone: DDRB4 (MISO) is switched to OUTPUT only inside
// the CS-fall handler and back to INPUT (high-Z) FIRST THING in the CS-rise handler, so MISO is never driven
// as an output while CS is high (the line is shared with a level-shifted ESP32 input). Consequence: the master
// must allow CS-fall -> first SCK >= AF_SPI_CS_SETUP_US (see docs / decision log) for the PCINT handler to run.
// Timeline: SPI_STC ISR = byte-level (read SPDR, load next SPDR); PCINT0 ISR = CS edges (classify, parse the W
// frame, STAGE the reply at CS rise, preload RDY byte); loop() = heartbeat, fault effects, stale expiry.
// While a fault effect is pending/running (model.busy()) frames are ignored and reads return RDY=0 + zeros,
// as a hung/stalled main loop would; the SPI hardware itself keeps answering (interrupts stay enabled).
static const uint8_t AF_PIN_CS = 10, AF_PIN_MOSI = 11, AF_PIN_MISO = 12, AF_PIN_SCK = 13;   // D10..D13 = PB2..PB5
#define AF_SPI_SS_MASK   _BV(PB2)
#define AF_SPI_MISO_MASK _BV(PB4)

static AfSpiSlaveModel<AF_MAX_PAYLOAD> model(&af_state, AF_FAULT);

ISR(SPI_STC_vect) {                                          // keep tiny: SPDR is loaded BEFORE the bookkeeping
    const uint8_t rx = SPDR;
    SPDR = model.next_tx();                                  // lookahead byte precomputed by the previous ISR
    __asm__ __volatile__("" ::: "memory");                   // keep the SPDR store ahead of byte_rx()
    model.byte_rx(rx);
}

// PCINT0 (SS edge). A naked stub flips MISO direction within a few cycles (sbis/cbi/sbi touch no register and
// no SREG), then jumps to the normal-prologue body. Result: MISO is released within ~12 cycles of CS rising
// instead of after the ~100-cycle register-save prologue. UNVERIFIED on the bench.
extern "C" void __vector_af_pcint0_body(void) __attribute__((signal, used, externally_visible));
ISR(PCINT0_vect, ISR_NAKED) {
    __asm__ __volatile__(
        "sbis %[pin], %[cs]\n\t"                             // skip next if CS high
        "rjmp 1f\n\t"
        "cbi  %[ddr], %[miso]\n\t"                           // CS high -> MISO input (high-Z)
        "jmp  __vector_af_pcint0_body\n"
        "1:\n\t"
        "sbi  %[ddr], %[miso]\n\t"                           // CS low  -> MISO output
        "jmp  __vector_af_pcint0_body\n\t"
        :: [pin] "I" (_SFR_IO_ADDR(PINB)), [ddr] "I" (_SFR_IO_ADDR(DDRB)), [cs] "I" (PB2), [miso] "I" (PB4));
}
extern "C" void __vector_af_pcint0_body(void) {
    if (PINB & AF_SPI_SS_MASK) {                             // CS rose: end of transaction (MISO already released)
        DDRB &= (uint8_t)~AF_SPI_MISO_MASK;                  // idempotent safety if the level changed again
        (void)model.cs_rise(micros());                       // classify + parse + stage; effect read via pending_effect()
        SPDR = model.preload();                              // RDY byte for the next read (allowed while SS high)
        TIMSK0 |= _BV(TOIE0);                                // Timer0 (millis) back on; one lost tick pending flag fires now
    } else {                                                 // CS fell: begin transaction
        TIMSK0 &= (uint8_t)~_BV(TOIE0);                      // no Timer0 ISR can delay the SPI byte ISR while CS is low
        model.cs_fall();
        DDRB |= AF_SPI_MISO_MASK;
    }
}

static inline void spi_reload() { if (PINB & AF_SPI_SS_MASK) SPDR = model.preload(); }   // call with irqs off

#if AF_MANUAL_TRIGGER
static void manual_trigger() {
    static bool armed = true;
    const bool low = (digitalRead(PIN_TRIGGER) == LOW);
    if (low && armed) {
        armed = false;
        uint8_t f[64]; uint8_t n = af_build_trigger(AF_FAULT, AF_MAX_PAYLOAD, 0x1234, f);
        noInterrupts();
        (void)model.inject_write(f, n, micros());
        interrupts();
    } else if (!low) armed = true;
}
#endif

void setup() {
    pinMode(PIN_HEARTBEAT, OUTPUT); digitalWrite(PIN_HEARTBEAT, LOW);
#if AF_MANUAL_TRIGGER
    pinMode(PIN_TRIGGER, INPUT_PULLUP);
#endif
    state_setup();
#if DUT_WDT
    wdt_enable(WDTO_1S);
#endif
    pinMode(AF_PIN_CS, INPUT); pinMode(AF_PIN_MOSI, INPUT); pinMode(AF_PIN_MISO, INPUT); pinMode(AF_PIN_SCK, INPUT);
    digitalWrite(AF_PIN_CS, LOW); digitalWrite(AF_PIN_MOSI, LOW); digitalWrite(AF_PIN_MISO, LOW); digitalWrite(AF_PIN_SCK, LOW); // pull-ups OFF
    model.set_patch(patch_diag);
    SPCR = (uint8_t)(_BV(SPE) | _BV(SPIE));                  // slave (MSTR=0), mode 0 (CPOL=CPHA=0), MSB first (DORD=0)
    SPDR = model.preload();
    PCMSK0 = AF_SPI_SS_MASK; PCIFR = _BV(PCIF0); PCICR |= _BV(PCIE0);
}

void loop() {
#if DUT_WDT
    wdt_reset();
#endif
    heartbeat_service();
    noInterrupts();
    if (model.tick(micros())) spi_reload();                  // stale-response clearing (bounded gap)
    interrupts();
#if AF_MANUAL_TRIGGER
    manual_trigger();
#endif
    noInterrupts();
    const uint8_t fx = model.pending_effect();
    interrupts();
    if (fx != AF_FX_NONE) {
        do_effect(fx);                                       // HANG / RESET never return; STALL returns
        noInterrupts();
        model.effect_done(micros()); spi_reload();           // deferred reply (F2 NAK) is staged after the stall
        interrupts();
    }
}
#endif
