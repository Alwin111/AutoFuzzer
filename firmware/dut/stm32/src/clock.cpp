// clock.cpp -- 180 MHz system clock from the ST-LINK 8 MHz MCO (HSE bypass), HSI fallback. Overrides the core's weak SystemClock_Config.
// Why (DBG-003, measured on hardware): the default HSI-fed PLL ran +2.56% fast (TIM7 heartbeat period 97.5 ms instead of 100 ms), so USART3
// ran at ~9840 baud against the ESP32's 9600; 6 of 10 frames were corrupted. HSE from the ST-LINK is crystal-accurate.
// If HSE does not start (MCO jumper/SB removed, ST-LINK unpowered) the code falls back to HSI/8 -> PLL, i.e. the previous behaviour.
#include "af_stm32_config.h"
#include "stm32f4xx_hal.h"

extern "C" void SystemClock_Config(void) {
    RCC_OscInitTypeDef o = {};
    RCC_ClkInitTypeDef c = {};
    __HAL_RCC_PWR_CLK_ENABLE();
    __HAL_PWR_VOLTAGESCALING_CONFIG(PWR_REGULATOR_VOLTAGE_SCALE1);
    o.OscillatorType = RCC_OSCILLATORTYPE_HSE; o.HSEState = RCC_HSE_BYPASS;
    o.PLL.PLLState = RCC_PLL_ON; o.PLL.PLLSource = RCC_PLLSOURCE_HSE;
    o.PLL.PLLM = 4; o.PLL.PLLN = 180; o.PLL.PLLP = RCC_PLLP_DIV2; o.PLL.PLLQ = 2; o.PLL.PLLR = 2;   // 8/4 = 2 MHz * 180 / 2 = 180 MHz
    if (HAL_RCC_OscConfig(&o) != HAL_OK) {
        o = RCC_OscInitTypeDef();
        o.OscillatorType = RCC_OSCILLATORTYPE_HSI | RCC_OSCILLATORTYPE_HSE; o.HSEState = RCC_HSE_OFF; o.HSIState = RCC_HSI_ON;
        o.HSICalibrationValue = RCC_HSICALIBRATION_DEFAULT;
        o.PLL.PLLState = RCC_PLL_ON; o.PLL.PLLSource = RCC_PLLSOURCE_HSI;
        o.PLL.PLLM = 8; o.PLL.PLLN = 180; o.PLL.PLLP = RCC_PLLP_DIV2; o.PLL.PLLQ = 2; o.PLL.PLLR = 2;
        if (HAL_RCC_OscConfig(&o) != HAL_OK) for (;;) {}
    }
    if (HAL_PWREx_EnableOverDrive() != HAL_OK) for (;;) {}
    c.ClockType = RCC_CLOCKTYPE_HCLK | RCC_CLOCKTYPE_SYSCLK | RCC_CLOCKTYPE_PCLK1 | RCC_CLOCKTYPE_PCLK2;
    c.SYSCLKSource = RCC_SYSCLKSOURCE_PLLCLK; c.AHBCLKDivider = RCC_SYSCLK_DIV1;
    c.APB1CLKDivider = RCC_HCLK_DIV4; c.APB2CLKDivider = RCC_HCLK_DIV2;
    if (HAL_RCC_ClockConfig(&c, FLASH_LATENCY_5) != HAL_OK) for (;;) {}
}
