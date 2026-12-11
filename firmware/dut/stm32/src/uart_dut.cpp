// uart_dut.cpp -- Nucleo UART DUT: USART3, PC10=TX / PC11=RX, AF7, 9600 8N1 (NC-04), 256 B interrupt RX ring.
// Uses the core HardwareSerial (HAL UART + IRQ ring) for the USART3 interrupt plumbing; the frame logic is the shared
// parser from firmware/dut/common. PC10/PC11 must be given as the *_ALT1 pin names: the plain names resolve to UART4 (AF8).
// Unlike SoftwareSerial, TX is buffered and RX keeps being received while a reply is sent. RX-ring overflow is not reported by
// the core (if the main loop is stalled by a fault effect the ring overruns silently: acceptable, the DUT is "hung").
#include "af_stm32_config.h"
#if AF_USE_UART
static HardwareSerial uart3(PC_11_ALT1, PC_10_ALT1);     // RX, TX  (-> USART3, GPIO_AF7_USART3)
static AfDutParser<AF_PAYLOAD_UART> parser(&g_af_state, AF_FAULT, af_dut::discard_gap_us(AF_UART_BAUD));

static void handle(AfResult& r) {
    if (r.effect != AF_FX_NONE) af_do_effect(r.effect);  // HANG/RESET never return; STALL returns, reply follows
    if (r.reply_len) { af_patch_diag(r.reply, r.reply_len); uart3.write(r.reply, r.reply_len); }
}

void af_uart_setup() { uart3.begin(AF_UART_BAUD, SERIAL_8N1); }

void af_uart_poll() {
    while (uart3.available() > 0) {
        const uint8_t b = (uint8_t)uart3.read();
        const uint32_t now = micros();                   // sampled with interrupts ENABLED (stale-tick hazard, DBG-003)
        const uint32_t p = af_irq_save();                // parser state / af_state are shared with SPI/I2C ISRs (ALL build)
        AfResult r = parser.feed(b, now);
        af_irq_restore(p);
        handle(r);
    }
    const uint32_t now_t = micros();
    const uint32_t p = af_irq_save();
    AfResult t = parser.tick(now_t);                  // inter-byte timeout, F3
    af_irq_restore(p);
    handle(t);
}

void af_uart_manual_trigger() {
#if AF_MANUAL_TRIGGER
    extern const uint8_t* af_trigger_bytes(uint8_t* n, uint8_t maxp);
    uint8_t n = 0; const uint8_t* f = af_trigger_bytes(&n, AF_PAYLOAD_UART);
    for (uint8_t i = 0; i < n; ++i) { AfResult r = parser.feed(f[i], micros()); handle(r); }
#endif
}
#else
void af_uart_setup() {}
void af_uart_poll() {}
void af_uart_manual_trigger() {}
#endif
