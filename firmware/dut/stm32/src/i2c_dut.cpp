// i2c_dut.cpp -- Nucleo I2C slave DUT (spec 9.4.3, 9.6.4, 19.4, NC-05/NC-06). I2C1, own address 0x10, 100 kHz, clock stretching ON.
//
// PIN MAPPING (peripheral-correct): I2C1_SCL = PB8 (AF4), I2C1_SDA = PB9 (AF4). Nucleo-64 Arduino header: D15 = PB8 = SCL,
// D14 = PB9 = SDA. Evidence: installed STM32duino pin tables PinMap_I2C_SDA {PB7, PB9} / PinMap_I2C_SCL {PB6, PB8} for I2C1 (see
// decision_log DL-N01 item 3); the printed ST datasheet table was NOT read. => ESP32 GPIO21 (SDA) -> PB9 (D14), GPIO22 (SCL) -> PB8 (D15).
// HAL usage: HAL_I2C_Init() configures timing/own address; the runtime byte handling is a REGISTER-LEVEL event/error ISR
// (deviation from "HAL slave API", DL-N01 item 5): the HAL IT slave receive of an UNKNOWN length ends with an AF error + ErrorCallback at
// STOP and a multi-state listen/abort machine, which is harder to bound than this ~50-line, fully-enumerated ISR.
// Pads: open drain, internal pull-ups OFF by default (NC-06; external 3.3 V pull-ups assumed, AF_I2C_INTERNAL_PULLUPS=1 is bench-only).
// Frame parsing runs in the ISR at STOP (not in loop()) for the same reason as the AVR DUT: the controller's reply read starts ~100 us
// after STOP. At 180 MHz the parse of <= 22 bytes takes microseconds (UNMEASURED). Fault effects run in loop(); while an effect is
// pending (busy) frames are ignored and reads return FF FF FF FF..., as a hung loop would; the peripheral still ACKs the address.
#include "af_stm32_config.h"
#if AF_USE_I2C
#include "af_stm32_logic.h"
#include "stm32f4xx_hal.h"

static AfI2cSlaveLogic<AF_PAYLOAD_I2C> logic(&g_af_state, AF_FAULT, af_dut::MIN_DISCARD_GAP_US);
static I2C_HandleTypeDef hi2c1;
enum { M_IDLE = 0, M_RX, M_TX };
static const uint8_t RX_CAP = 40;                        // > largest controller write (30 B, overlength profile frame)
static uint8_t           g_rx[RX_CAP];
static uint8_t           g_rx_n = 0;
static volatile uint8_t  g_mode = M_IDLE;
static const uint8_t*    g_tx = 0;
static uint8_t           g_tx_i = 0;
static volatile uint32_t g_rx_overflow = 0, g_bus_err = 0, g_nack_end = 0;

static inline void finish_write() {                      // STOP (or repeated START) after a write
    logic.on_write(g_rx, g_rx_n, micros());
    g_rx_n = 0;
}

static void i2c_isr() {                                  // NVIC priority 2 (EV and ER share this body)
    uint32_t sr1 = I2C1->SR1;
    if (sr1 & I2C_SR1_ADDR) {
        const uint32_t sr2 = I2C1->SR2;                  // SR1 read + SR2 read clears ADDR
        if (g_mode == M_RX) finish_write();              // repeated START without STOP ends the write
        if (sr2 & I2C_SR2_TRA) { g_tx = logic.on_read_start(); g_tx_i = 0; g_mode = M_TX; }
        else { g_rx_n = 0; g_mode = M_RX; }
    }
    if (sr1 & (I2C_SR1_BERR | I2C_SR1_ARLO | I2C_SR1_OVR)) {
        I2C1->SR1 = (uint16_t)~(I2C_SR1_BERR | I2C_SR1_ARLO | I2C_SR1_OVR);   // rc_w0: write 0 to clear
        ++g_bus_err; g_mode = M_IDLE; g_rx_n = 0;
    }
    if (sr1 & I2C_SR1_AF) {                              // master NACKed the last byte it read: normal end of a read
        I2C1->SR1 = (uint16_t)~I2C_SR1_AF; ++g_nack_end;
        if (g_mode == M_TX) g_mode = M_IDLE;
        sr1 &= ~(uint32_t)(I2C_SR1_TXE | I2C_SR1_BTF);
    }
    if (sr1 & I2C_SR1_RXNE) {
        const uint8_t b = (uint8_t)I2C1->DR;
        if (g_mode == M_RX) { if (g_rx_n < RX_CAP) g_rx[g_rx_n++] = b; else ++g_rx_overflow; }
    }
    if ((sr1 & (I2C_SR1_TXE | I2C_SR1_BTF)) && g_mode == M_TX) {
        I2C1->DR = g_tx[g_tx_i];                         // masters reading past 32 B get the last byte repeated
        if (g_tx_i < AfI2cSlaveLogic<AF_PAYLOAD_I2C>::TX_LEN - 1) ++g_tx_i;
    }
    if (sr1 & I2C_SR1_STOPF) {
        (void)I2C1->SR1; I2C1->CR1 |= I2C_CR1_PE;        // STOPF clear sequence: SR1 read then CR1 write
        if (g_mode == M_RX) finish_write();
        g_mode = M_IDLE;
    }
}
extern "C" void I2C1_EV_IRQHandler(void) { i2c_isr(); }
extern "C" void I2C1_ER_IRQHandler(void) { i2c_isr(); }

void af_i2c_setup() {
    __HAL_RCC_GPIOB_CLK_ENABLE(); __HAL_RCC_I2C1_CLK_ENABLE();
    GPIO_InitTypeDef g = {};
    {   // Bus recovery before the peripheral owns the pins (I2C spec 3.1.16): if SDA is held low, clock SCL up to 9 times, then STOP.
        g.Pin = GPIO_PIN_8 | GPIO_PIN_9; g.Mode = GPIO_MODE_OUTPUT_OD; g.Pull = GPIO_NOPULL; g.Speed = GPIO_SPEED_FREQ_LOW;
        HAL_GPIO_Init(GPIOB, &g);
        HAL_GPIO_WritePin(GPIOB, GPIO_PIN_8 | GPIO_PIN_9, GPIO_PIN_SET);
        for (int i = 0; i < 9 && HAL_GPIO_ReadPin(GPIOB, GPIO_PIN_9) == GPIO_PIN_RESET; ++i) {
            HAL_GPIO_WritePin(GPIOB, GPIO_PIN_8, GPIO_PIN_RESET); HAL_Delay(1);
            HAL_GPIO_WritePin(GPIOB, GPIO_PIN_8, GPIO_PIN_SET);   HAL_Delay(1);
        }
        HAL_GPIO_WritePin(GPIOB, GPIO_PIN_9, GPIO_PIN_RESET); HAL_Delay(1);   // STOP: SDA low->high while SCL high
        HAL_GPIO_WritePin(GPIOB, GPIO_PIN_8, GPIO_PIN_SET);   HAL_Delay(1);
        HAL_GPIO_WritePin(GPIOB, GPIO_PIN_9, GPIO_PIN_SET);   HAL_Delay(1);
    }
    __HAL_RCC_I2C1_FORCE_RESET(); __HAL_RCC_I2C1_RELEASE_RESET();
    g.Pin = GPIO_PIN_8 | GPIO_PIN_9;                     // PB8 = SCL, PB9 = SDA
    g.Mode = GPIO_MODE_AF_OD; g.Speed = GPIO_SPEED_FREQ_HIGH; g.Alternate = GPIO_AF4_I2C1;
    g.Pull = AF_I2C_INTERNAL_PULLUPS ? GPIO_PULLUP : GPIO_NOPULL;      // NC-06: OFF by default
    HAL_GPIO_Init(GPIOB, &g);
    hi2c1.Instance = I2C1;
    hi2c1.Init.ClockSpeed = 100000; hi2c1.Init.DutyCycle = I2C_DUTYCYCLE_2;
    hi2c1.Init.OwnAddress1 = (uint32_t)AF_I2C_ADDR << 1;               // HAL wants the 7-bit address shifted left by one
    hi2c1.Init.AddressingMode = I2C_ADDRESSINGMODE_7BIT; hi2c1.Init.DualAddressMode = I2C_DUALADDRESS_DISABLE;
    hi2c1.Init.OwnAddress2 = 0; hi2c1.Init.GeneralCallMode = I2C_GENERALCALL_DISABLE; hi2c1.Init.NoStretchMode = I2C_NOSTRETCH_DISABLE;
    HAL_I2C_Init(&hi2c1);                                // timing + OAR1; PE=1; ACK not yet set
    // BUSY latches if SDA/SCL were low when PE was set (bus not yet pulled up) and then masks real START conditions
    // (slave NACKs the address). If the lines are now idle-high, clear it with a full peripheral reset + re-init.
    for (int tries = 0; tries < 5 && (I2C1->SR2 & I2C_SR2_BUSY) &&
                         HAL_GPIO_ReadPin(GPIOB, GPIO_PIN_8) == GPIO_PIN_SET && HAL_GPIO_ReadPin(GPIOB, GPIO_PIN_9) == GPIO_PIN_SET; ++tries) {
        HAL_Delay(2);
        HAL_I2C_DeInit(&hi2c1);
        __HAL_RCC_I2C1_FORCE_RESET(); __HAL_RCC_I2C1_RELEASE_RESET();
        HAL_I2C_Init(&hi2c1);
    }
    logic.set_patch(af_patch_diag);
    I2C1->CR1 |= I2C_CR1_ACK;
    I2C1->CR2 |= (I2C_CR2_ITEVTEN | I2C_CR2_ITBUFEN | I2C_CR2_ITERREN);
    HAL_NVIC_SetPriority(I2C1_EV_IRQn, 2, 0); HAL_NVIC_EnableIRQ(I2C1_EV_IRQn);
    HAL_NVIC_SetPriority(I2C1_ER_IRQn, 2, 0); HAL_NVIC_EnableIRQ(I2C1_ER_IRQn);
}

void af_i2c_poll() {
    uint32_t p = af_irq_save();
    logic.tick(micros());                                // inter-byte timeout / F3 (shares the parser with the ISR)
    const uint8_t fx = logic.pending_effect();
    af_irq_restore(p);
    if (fx != AF_FX_NONE) {
        af_do_effect(fx);                                // HANG / RESET never return; STALL returns
        p = af_irq_save(); logic.effect_done(); af_irq_restore(p);
    }
}

void af_i2c_manual_trigger() {
#if AF_MANUAL_TRIGGER
    extern const uint8_t* af_trigger_bytes(uint8_t* n, uint8_t maxp);
    uint8_t n = 0; const uint8_t* f = af_trigger_bytes(&n, AF_PAYLOAD_I2C);
    const uint32_t p = af_irq_save();
    if (g_mode == M_IDLE) logic.on_write(f, n, micros());
    af_irq_restore(p);
#endif
}
#else
void af_i2c_setup() {}
void af_i2c_poll() {}
void af_i2c_manual_trigger() {}
#endif
