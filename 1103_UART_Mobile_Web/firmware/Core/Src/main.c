/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file           : main.c
  * @brief          : STM32F407 environment monitor and serial synchronization.
  ******************************************************************************
  */
/* USER CODE END Header */

#include "main.h"

#include "app.h"
#include "fsmc.h"
#include "gpio.h"
#include "lcd.h"
#include "tim.h"
#include "usart.h"

uint16_t *SEG_ADDR = (uint16_t *)0x68000000;
static const uint8_t segment_code[10] = {
    0xC0U, 0xF9U, 0xA4U, 0xB0U, 0x99U,
    0x92U, 0x82U, 0xF8U, 0x80U, 0x90U
};
static const uint8_t segment_select[6] = {
    0xFEU, 0xFDU, 0xFBU, 0xF7U, 0xEFU, 0xDFU
};

void SystemClock_Config(void);
static void ShowTimeOnSegments(void);

int main(void)
{
    HAL_Init();
    SystemClock_Config();

    MX_GPIO_Init();
    MX_FSMC_Init();
    MX_TIM6_Init();
    MX_TIM7_Init();
    MX_USART1_UART_Init();

    LCD_Init();
    *SEG_ADDR = 0xFFFFU;
    App_Init();

    HAL_TIM_Base_Start_IT(&htim6);
    HAL_TIM_Base_Start_IT(&htim7);

    while (1)
    {
        App_Process();
    }
}

void SystemClock_Config(void)
{
    RCC_OscInitTypeDef RCC_OscInitStruct = {0};
    RCC_ClkInitTypeDef RCC_ClkInitStruct = {0};

    __HAL_RCC_PWR_CLK_ENABLE();
    __HAL_PWR_VOLTAGESCALING_CONFIG(PWR_REGULATOR_VOLTAGE_SCALE1);

    RCC_OscInitStruct.OscillatorType = RCC_OSCILLATORTYPE_HSE;
    RCC_OscInitStruct.HSEState = RCC_HSE_ON;
    RCC_OscInitStruct.PLL.PLLState = RCC_PLL_ON;
    RCC_OscInitStruct.PLL.PLLSource = RCC_PLLSOURCE_HSE;
    RCC_OscInitStruct.PLL.PLLM = 4U;
    RCC_OscInitStruct.PLL.PLLN = 168U;
    RCC_OscInitStruct.PLL.PLLP = RCC_PLLP_DIV2;
    RCC_OscInitStruct.PLL.PLLQ = 4U;
    if (HAL_RCC_OscConfig(&RCC_OscInitStruct) != HAL_OK)
    {
        Error_Handler();
    }

    RCC_ClkInitStruct.ClockType = RCC_CLOCKTYPE_HCLK |
                                  RCC_CLOCKTYPE_SYSCLK |
                                  RCC_CLOCKTYPE_PCLK1 |
                                  RCC_CLOCKTYPE_PCLK2;
    RCC_ClkInitStruct.SYSCLKSource = RCC_SYSCLKSOURCE_PLLCLK;
    RCC_ClkInitStruct.AHBCLKDivider = RCC_SYSCLK_DIV1;
    RCC_ClkInitStruct.APB1CLKDivider = RCC_HCLK_DIV4;
    RCC_ClkInitStruct.APB2CLKDivider = RCC_HCLK_DIV2;

    if (HAL_RCC_ClockConfig(
            &RCC_ClkInitStruct,
            FLASH_LATENCY_5) != HAL_OK)
    {
        Error_Handler();
    }
}

void delay_us(uint32_t microseconds)
{
    uint32_t ticks;
    uint32_t told;
    uint32_t now;
    uint32_t count = 0U;
    uint32_t reload = SysTick->LOAD + 1U;

    ticks = microseconds * (SystemCoreClock / 1000000U);
    told = SysTick->VAL;
    while (1)
    {
        now = SysTick->VAL;
        if (now != told)
        {
            if (now < told)
            {
                count += told - now;
            }
            else
            {
                count += reload - now + told;
            }
            told = now;
            if (count >= ticks)
            {
                break;
            }
        }
    }
}

void delay_ms(uint32_t milliseconds)
{
    uint32_t i;
    for (i = milliseconds; i > 0U; i--)
    {
        delay_us(1000U);
    }
}

static void ShowTimeOnSegments(void)
{
    static uint8_t digit_index = 0U;
    uint8_t digits[6];
    uint8_t code;

    App_GetTimeDigits(digits);
    code = segment_code[digits[digit_index]];
    if (digit_index == 1U || digit_index == 3U)
    {
        code &= 0x7FU;
    }
    *SEG_ADDR = ((uint16_t)segment_select[digit_index] << 8U) | code;
    digit_index++;
    if (digit_index >= 6U)
    {
        digit_index = 0U;
    }
}

void HAL_TIM_PeriodElapsedCallback(TIM_HandleTypeDef *htim)
{
    if (htim->Instance == TIM6)
    {
        App_OnSecondTick();
    }
    else if (htim->Instance == TIM7)
    {
        ShowTimeOnSegments();
    }
}

void Error_Handler(void)
{
    __disable_irq();
    while (1)
    {
    }
}
