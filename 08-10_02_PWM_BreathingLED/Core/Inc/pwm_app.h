/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file    pwm_app.h
  * @brief   LED modes and non-blocking key processing.
  ******************************************************************************
  */
/* USER CODE END Header */

#ifndef __PWM_APP_H
#define __PWM_APP_H

#ifdef __cplusplus
extern "C" {
#endif

#include <stdint.h>

/*
 * Select the breathing period in the source, or override it from the IDE:
 * PWM_APP_BREATH_SPEED=0 -> 5 ms per step, 2 s full cycle
 * PWM_APP_BREATH_SPEED=1 -> 10 ms per step, 4 s full cycle
 */
#define PWM_APP_BREATH_SPEED_2S  0U
#define PWM_APP_BREATH_SPEED_4S  1U

#ifndef PWM_APP_BREATH_SPEED
#define PWM_APP_BREATH_SPEED PWM_APP_BREATH_SPEED_2S
#endif

/*
 * Set to 1 to stop the three lighting modes and cycle through fixed CCR1
 * values 0, 200, 400 and 800. The default integrated build uses 0.
 */
#ifndef PWM_APP_FIXED_DUTY_TEST_ENABLE
#define PWM_APP_FIXED_DUTY_TEST_ENABLE 0U
#endif

typedef enum
{
  PWM_APP_MODE_CONSTANT = 0,
  PWM_APP_MODE_BLINK = 1,
  PWM_APP_MODE_BREATH = 2
} PwmApp_Mode;

void PwmApp_Init(void);
void PwmApp_Process(void);
void PwmApp_OnMillisecondTickFromISR(void);
void PwmApp_OnKeyCandidateFromISR(void);

PwmApp_Mode PwmApp_GetMode(void);
uint16_t PwmApp_GetCompare(void);
uint32_t PwmApp_GetBreathPeriodMs(void);

#ifdef __cplusplus
}
#endif

#endif /* __PWM_APP_H */
