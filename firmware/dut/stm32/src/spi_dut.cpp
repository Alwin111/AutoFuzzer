// spi_dut.cpp -- Nucleo SPI slave DUT (spec 9.4.3, 9.6.3, 19.4, NC-07). SPI1: PA5=SCK, PA6=MISO, PA7=MOSI (AF5); PB6 = CS (D10).
//
// CS is NOT the hardware NSS pin (SPI1_NSS = PA4/PA15), so NSS is software (SSM=1, SSI=0 => "always selected") and PB6 raises an
// EXTI6 interrupt on BOTH edges:
//   CS falls : MISO (PA6) -> alternate-function push-pull; DR <- tx[0] (the RDY byte); RXNE/TXE interrupts on; SPE=1.
//   CS rises : MISO -> input (high-Z) FIRST; drain a pending RXNE; SPE=0 (this also resets the bit counter / shift logic, so a CS
//              pulse aborting a byte cannot leave the next transaction bit-shifted); then classify + parse + STAGE the reply (NC-07).
// Why gate MISO by GPIO mode: the line is shared with the ESP32 master's pulled-up MISO input and with the 10 k pull-up; a slave must
// not drive it while unselected. Window caveat (UNVERIFIED, derived): MISO can still be driven for the EXTI entry latency
// (~12 cycles + ISR prologue, i.e. well under 1 us at 180 MHz) after CS rises; the master must allow CS-fall -> first SCK >= 20 us
// (the controller uses 20 us setup; the Nucleo needs ~1-2 us: EXTI entry + register writes. NOT measured).
// PA5 is also on-board LED LD2 (D13): the LED + its series resistor loads SCK slightly (a few mA from the ESP32 GPIO18 when SCK is high,
// derived from the LD2 circuit, unmeasured); at 100 kHz this only slows the SCK edge slightly. Not modified in hardware.
// R/W classification, one-read staging, stale expiry (AF_SPI_STALE_US, 20 ms) and RDY/DIAG(12 bytes) are the unmodified, host-tested
// AfSpiSlaveModel from firmware/dut/avr/src (same model as the Uno-SPI extension). ISR byte pipeline: see af_stm32_logic.h.
#include "af_stm32_config.h"
#if AF_USE_SPI
#include "af_stm32_logic.h"
#include "stm32f4xx_hal.h"

static AfSpiPipe<AF_PAYLOAD_SPI> pipe(&g_af_state, AF_FAULT);
static SPI_HandleTypeDef hspi1;
static volatile bool     g_in_txn = false;
static volatile uint32_t g_ovr = 0, g_cs_glitch = 0;

#define MISO_MODER_MASK (3u << (6 * 2))
#define MISO_MODER_AF   (2u << (6 * 2))
static inline void miso_release() { GPIOA->MODER &= ~MISO_MODER_MASK; }                       // input = high-Z
static inline void miso_drive()   { GPIOA->MODER = (GPIOA->MODER & ~MISO_MODER_MASK) | MISO_MODER_AF; }

static inline void spi_off() {
    SPI1->CR2 &= (uint32_t)~(SPI_CR2_RXNEIE | SPI_CR2_TXEIE | SPI_CR2_ERRIE);
    SPI1->CR1 &= (uint32_t)~SPI_CR1_SPE;                 // SPE=0: resets the slave shift logic / bit counter
}
static inline void cs_rise_work() {
    miso_release();                                      // FIRST: stop driving MISO
    if (SPI1->SR & SPI_SR_RXNE) pipe.rxne((uint8_t)SPI1->DR);   // byte completed just before CS rose
    spi_off();
    (void)SPI1->DR; (void)SPI1->SR;                      // clear OVR / stale RXNE
    g_in_txn = false;
    pipe.cs_rise(micros());                              // parse + stage; effect is read via pending_effect() in the main loop
}
static inline void cs_fall_work() {
    g_in_txn = true;
    SPI1->DR = pipe.cs_fall();                           // tx[0] = RDY byte into the TX buffer before SPE (TXE=0)
    miso_drive();
    SPI1->CR2 |= (SPI_CR2_RXNEIE | SPI_CR2_TXEIE | SPI_CR2_ERRIE);
    SPI1->CR1 |= SPI_CR1_SPE;
}

extern "C" void SPI1_IRQHandler(void) {                  // byte level; keep tiny. NVIC priority 1
    const uint32_t sr = SPI1->SR;
    if (sr & SPI_SR_RXNE) pipe.rxne((uint8_t)SPI1->DR);  // read DR clears RXNE
    if ((sr & SPI_SR_TXE) && g_in_txn) SPI1->DR = pipe.txe();
    if (sr & SPI_SR_OVR) { (void)SPI1->DR; (void)SPI1->SR; ++g_ovr; }
}

// PB6 both edges via the core's EXTI dispatcher (attachInterrupt): the core owns EXTI9_5_IRQHandler (a second definition would
// not link); it clears the pending bit, then calls this. Extra latency vs a bare handler = HAL_GPIO_EXTI_IRQHandler + table call
// (tens of cycles, ~0.3 us at 180 MHz, UNMEASURED). NVIC priority 2 (< SPI1 so a pending byte ISR runs first).
static void cs_isr(void) {
    const bool high = (GPIOB->IDR & (1u << 6)) != 0;     // act on the LEVEL: coalesced/glitched edges resolve to the right state
    if (high) { if (g_in_txn) cs_rise_work(); }
    else { if (g_in_txn) { cs_rise_work(); ++g_cs_glitch; } cs_fall_work(); }   // fall seen while still "in txn": missed rise
}

void af_spi_setup() {
    __HAL_RCC_GPIOA_CLK_ENABLE(); __HAL_RCC_GPIOB_CLK_ENABLE(); __HAL_RCC_SPI1_CLK_ENABLE();
    GPIO_InitTypeDef g = {};
    g.Mode = GPIO_MODE_AF_PP; g.Pull = GPIO_NOPULL; g.Speed = GPIO_SPEED_FREQ_HIGH; g.Alternate = GPIO_AF5_SPI1;
    g.Pin = GPIO_PIN_5 | GPIO_PIN_7; HAL_GPIO_Init(GPIOA, &g);      // SCK, MOSI as AF inputs (slave: SCK/MOSI are inputs)
    g.Pin = GPIO_PIN_6;              HAL_GPIO_Init(GPIOA, &g);      // MISO: AF number latched ...
    miso_release();                                                  // ... but the pin is an INPUT until CS falls
    hspi1.Instance = SPI1;
    hspi1.Init.Mode = SPI_MODE_SLAVE; hspi1.Init.Direction = SPI_DIRECTION_2LINES; hspi1.Init.DataSize = SPI_DATASIZE_8BIT;
    hspi1.Init.CLKPolarity = SPI_POLARITY_LOW; hspi1.Init.CLKPhase = SPI_PHASE_1EDGE;      // mode 0
    hspi1.Init.NSS = SPI_NSS_SOFT; hspi1.Init.FirstBit = SPI_FIRSTBIT_MSB;
    hspi1.Init.BaudRatePrescaler = SPI_BAUDRATEPRESCALER_2;          // ignored in slave mode
    hspi1.Init.TIMode = SPI_TIMODE_DISABLE; hspi1.Init.CRCCalculation = SPI_CRCCALCULATION_DISABLE;
    HAL_SPI_Init(&hspi1);                                            // does NOT set SPE; SSM=1, SSI=0 (slave "selected")
    spi_off();
    (void)SPI1->DR; (void)SPI1->SR;
    HAL_NVIC_SetPriority(SPI1_IRQn, 1, 0); HAL_NVIC_EnableIRQ(SPI1_IRQn);

    pinMode(AF_PIN_SPI_CS, AF_SPI_CS_PULLUP ? INPUT_PULLUP : INPUT);   // PB6 (D10)
    attachInterrupt(digitalPinToInterrupt(AF_PIN_SPI_CS), cs_isr, CHANGE);   // SYSCFG EXTICR + EXTI6 both edges
    HAL_NVIC_SetPriority(EXTI9_5_IRQn, 2, 0);                        // override the core default
    pipe.model().set_patch(af_patch_diag);
    if ((GPIOB->IDR & (1u << 6)) == 0) cs_fall_work();               // CS already low at boot: join the transaction
}

void af_spi_poll() {
    uint32_t p = af_irq_save();
    const bool in_txn = g_in_txn;
    if (!in_txn) pipe.model().tick(micros());                        // stale-response clearing (model ignores it in-txn)
    const uint8_t fx = pipe.model().pending_effect();
    af_irq_restore(p);
    if (fx != AF_FX_NONE) {
        af_do_effect(fx);                                            // HANG / RESET never return; STALL returns
        for (;;) {                                                   // stage the deferred reply only while CS is high
            p = af_irq_save();
            if (!g_in_txn) { pipe.model().effect_done(micros()); af_irq_restore(p); break; }
            af_irq_restore(p);
        }
    }
}

void af_spi_manual_trigger() {
#if AF_MANUAL_TRIGGER
    extern const uint8_t* af_trigger_bytes(uint8_t* n, uint8_t maxp);
    uint8_t n = 0; const uint8_t* f = af_trigger_bytes(&n, AF_PAYLOAD_SPI);
    const uint32_t p = af_irq_save();
    if (!g_in_txn) (void)pipe.model().inject_write(f, n, micros());
    af_irq_restore(p);
#endif
}
#else
void af_spi_setup() {}
void af_spi_poll() {}
void af_spi_manual_trigger() {}
#endif
