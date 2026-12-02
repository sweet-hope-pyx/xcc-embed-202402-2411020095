/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file    pwm_app.c
  * @brief   Three LED modes driven by TIM10_CH1, with TIM6-based timing.
  ******************************************************************************
  */
/* USER CODE END Header */

#include "main.h"
#include "tim.h"
#include "pwm_app.h"

#if ((PWM_APP_BREATH_SPEED != PWM_APP_BREATH_SPEED_2S) && \
     (PWM_APP_BREATH_SPEED != PWM_APP_BREATH_SPEED_4S))
#error "PWM_APP_BREATH_SPEED must be 0 (2 s) or 1 (4 s)"
#endif

#define PWM_APP_TIM6_INSTANCE          TIM6
#define PWM_APP_PWM_INSTANCE           TIM10
#define PWM_APP_PWM_CHANNEL            TIM_CHANNEL_1

#define PWM_APP_LED_OFF_CCR            0U
#define PWM_APP_LED_ON_CCR             800U
#define PWM_APP_KEY_DEBOUNCE_MS        20U
#define PWM_APP_BLINK_HALF_PERIOD_MS   500U
#define PWM_APP_BREATH_STEP_CCR        4U

#if (PWM_APP_BREATH_SPEED == PWM_APP_BREATH_SPEED_2S)
#define PWM_APP_BREATH_UPDATE_MS       5U
#define PWM_APP_BREATH_PERIOD_MS       2000U
#else
#define PWM_APP_BREATH_UPDATE_MS       10U
#define PWM_APP_BREATH_PERIOD_MS       4000U
#endif

#if (PWM_APP_FIXED_DUTY_TEST_ENABLE != 0U)
#define PWM_APP_FIXED_STEP_MS          2000U
static const uint16_t s_fixed_ccr[] = {0U, 200U, 400U, 800U};
static uint8_t s_fixed_index;
static uint32_t s_fixed_next_ms;
#endif

typedef enum
{
  KEY_STATE_WAIT_PRESS = 0,
  KEY_STATE_PRESS_DEBOUNCE,
  KEY_STATE_WAIT_RELEASE,
  KEY_STATE_RELEASE_DEBOUNCE
} KeyState;

static volatile uint32_t s_app_ms;
static volatile uint32_t s_key_candidate_events;
static volatile uint16_t s_led_ccr;

static PwmApp_Mode s_mode = PWM_APP_MODE_CONSTANT;
static KeyState s_key_state = KEY_STATE_WAIT_PRESS;
static uint32_t s_key_state_ms;
static uint32_t s_last_sample_ms;
#if (PWM_APP_FIXED_DUTY_TEST_ENABLE == 0U)
static uint32_t s_blink_next_ms;
static uint32_t s_breath_next_ms;
static uint16_t s_breath_ccr;
static uint8_t s_blink_on;
static uint8_t s_breath_rising;
#endif

static uint8_t PwmApp_TimeReached(uint32_t now_ms, uint32_t deadline_ms)
{
  return ((int32_t)(now_ms - deadline_ms) >= 0) ? 1U : 0U;
}

static void PwmApp_SetCompare(uint16_t compare)
{
  s_led_ccr = compare;
  __HAL_TIM_SET_COMPARE(&htim10, PWM_APP_PWM_CHANNEL, compare);
}

#if (PWM_APP_FIXED_DUTY_TEST_ENABLE == 0U)
static void PwmApp_ApplyMode(uint32_t now_ms)
{
  switch (s_mode)
  {
    case PWM_APP_MODE_CONSTANT:
      PwmApp_SetCompare(PWM_APP_LED_ON_CCR);
      break;

    case PWM_APP_MODE_BLINK:
      s_blink_on = 1U;
      s_blink_next_ms = now_ms + PWM_APP_BLINK_HALF_PERIOD_MS;
      PwmApp_SetCompare(PWM_APP_LED_ON_CCR);
      break;

    case PWM_APP_MODE_BREATH:
      s_breath_ccr = PWM_APP_LED_OFF_CCR;
      s_breath_rising = 1U;
      s_breath_next_ms = now_ms + PWM_APP_BREATH_UPDATE_MS;
      PwmApp_SetCompare(s_breath_ccr);
      break;

    default:
      s_mode = PWM_APP_MODE_CONSTANT;
      s_led_ccr = PWM_APP_LED_ON_CCR;
      __HAL_TIM_SET_COMPARE(&htim10, PWM_APP_PWM_CHANNEL,
                            PWM_APP_LED_ON_CCR);
      break;
  }
}
#endif

static void PwmApp_AdvanceMode(uint32_t now_ms)
{
  if (s_mode == PWM_APP_MODE_BREATH)
  {
    s_mode = PWM_APP_MODE_CONSTANT;
  }
  else
  {
    s_mode = (PwmApp_Mode)((uint32_t)s_mode + 1U);
  }

#if (PWM_APP_FIXED_DUTY_TEST_ENABLE == 0U)
  PwmApp_ApplyMode(now_ms);
#else
  /*
   * Fixed-duty test mode intentionally leaves CCR1 under the test sequence.
   * The key can still be observed by a debugger without overwriting CCR1.
   */
#endif
}

static void PwmApp_ServiceKey(uint32_t now_ms, uint32_t candidate_events)
{
  uint8_t key_low =
      (HAL_GPIO_ReadPin(GPIOE, GPIO_PIN_0) == GPIO_PIN_RESET) ? 1U : 0U;

  switch (s_key_state)
  {
    case KEY_STATE_WAIT_PRESS:
      if ((candidate_events > 0U) && (key_low != 0U))
      {
        s_key_state_ms = now_ms;
        s_key_state = KEY_STATE_PRESS_DEBOUNCE;
      }
      break;

    case KEY_STATE_PRESS_DEBOUNCE:
      if (key_low == 0U)
      {
        s_key_state = KEY_STATE_WAIT_PRESS;
      }
      else if ((uint32_t)(now_ms - s_key_state_ms) >=
               PWM_APP_KEY_DEBOUNCE_MS)
      {
        PwmApp_AdvanceMode(now_ms);
        s_key_state_ms = now_ms;
        s_key_state = KEY_STATE_WAIT_RELEASE;
      }
      break;

    case KEY_STATE_WAIT_RELEASE:
      if (key_low == 0U)
      {
        s_key_state_ms = now_ms;
        s_key_state = KEY_STATE_RELEASE_DEBOUNCE;
      }
      break;

    case KEY_STATE_RELEASE_DEBOUNCE:
      if (key_low != 0U)
      {
        s_key_state = KEY_STATE_WAIT_RELEASE;
      }
      else if ((uint32_t)(now_ms - s_key_state_ms) >=
               PWM_APP_KEY_DEBOUNCE_MS)
      {
        s_key_state = KEY_STATE_WAIT_PRESS;
      }
      break;

    default:
      s_key_state = KEY_STATE_WAIT_PRESS;
      break;
  }
}

#if (PWM_APP_FIXED_DUTY_TEST_ENABLE == 0U)
static void PwmApp_ServiceLight(uint32_t now_ms)
{
  switch (s_mode)
  {
    case PWM_APP_MODE_CONSTANT:
      if (s_led_ccr != PWM_APP_LED_ON_CCR)
      {
        PwmApp_SetCompare(PWM_APP_LED_ON_CCR);
      }
      break;

    case PWM_APP_MODE_BLINK:
      if (PwmApp_TimeReached(now_ms, s_blink_next_ms))
      {
        s_blink_next_ms = now_ms + PWM_APP_BLINK_HALF_PERIOD_MS;
        s_blink_on = (s_blink_on == 0U) ? 1U : 0U;
        PwmApp_SetCompare((s_blink_on != 0U) ?
                          PWM_APP_LED_ON_CCR : PWM_APP_LED_OFF_CCR);
      }
      break;

    case PWM_APP_MODE_BREATH:
      if (PwmApp_TimeReached(now_ms, s_breath_next_ms))
      {
        s_breath_next_ms = now_ms + PWM_APP_BREATH_UPDATE_MS;

        if (s_breath_rising != 0U)
        {
          if ((uint32_t)s_breath_ccr + PWM_APP_BREATH_STEP_CCR >=
              PWM_APP_LED_ON_CCR)
          {
            s_breath_ccr = PWM_APP_LED_ON_CCR;
            s_breath_rising = 0U;
          }
          else
          {
            s_breath_ccr += PWM_APP_BREATH_STEP_CCR;
          }
        }
        else
        {
          if (s_breath_ccr <= PWM_APP_BREATH_STEP_CCR)
          {
            s_breath_ccr = PWM_APP_LED_OFF_CCR;
            s_breath_rising = 1U;
          }
          else
          {
            s_breath_ccr -= PWM_APP_BREATH_STEP_CCR;
          }
        }

        PwmApp_SetCompare(s_breath_ccr);
      }
      break;

    default:
      s_mode = PWM_APP_MODE_CONSTANT;
      PwmApp_ApplyMode(now_ms);
      break;
  }
}
#endif

#if (PWM_APP_FIXED_DUTY_TEST_ENABLE != 0U)
static void PwmApp_ServiceFixedDutyTest(uint32_t now_ms)
{
  if (PwmApp_TimeReached(now_ms, s_fixed_next_ms))
  {
    s_fixed_index = (uint8_t)((s_fixed_index + 1U) %
                              (sizeof(s_fixed_ccr) / sizeof(s_fixed_ccr[0])));
    s_fixed_next_ms = now_ms + PWM_APP_FIXED_STEP_MS;
    PwmApp_SetCompare(s_fixed_ccr[s_fixed_index]);
  }
}
#endif

void PwmApp_Init(void)
{
  uint32_t primask = __get_PRIMASK();

  __disable_irq();
  s_app_ms = 0U;
  s_key_candidate_events = 0U;
  s_led_ccr = PWM_APP_LED_OFF_CCR;
  __set_PRIMASK(primask);

  s_mode = PWM_APP_MODE_CONSTANT;
  s_key_state = KEY_STATE_WAIT_PRESS;
  s_key_state_ms = 0U;
  s_last_sample_ms = 0U;

#if (PWM_APP_FIXED_DUTY_TEST_ENABLE != 0U)
  s_fixed_index = 0U;
  s_fixed_next_ms = PWM_APP_FIXED_STEP_MS;
  PwmApp_SetCompare(s_fixed_ccr[0]);
#else
  PwmApp_ApplyMode(0U);
#endif

  if (HAL_TIM_Base_Start_IT(&htim6) != HAL_OK)
  {
    Error_Handler();
  }

  if (HAL_TIM_PWM_Start(&htim10, PWM_APP_PWM_CHANNEL) != HAL_OK)
  {
    Error_Handler();
  }
}

void PwmApp_Process(void)
{
  uint32_t now_ms;
  uint32_t candidate_events;
  uint32_t primask = __get_PRIMASK();

  /*
   * Do not consume a candidate event unless this is a new application tick.
   * This preserves an edge that arrives while the main loop is already
   * repeating within the same millisecond.
   */
  if (s_app_ms == s_last_sample_ms)
  {
    return;
  }

  __disable_irq();
  now_ms = s_app_ms;
  candidate_events = s_key_candidate_events;
  s_key_candidate_events = 0U;
  __set_PRIMASK(primask);

  s_last_sample_ms = now_ms;
  PwmApp_ServiceKey(now_ms, candidate_events);

#if (PWM_APP_FIXED_DUTY_TEST_ENABLE != 0U)
  PwmApp_ServiceFixedDutyTest(now_ms);
#else
  PwmApp_ServiceLight(now_ms);
#endif
}

void PwmApp_OnMillisecondTickFromISR(void)
{
  s_app_ms++;
}

void PwmApp_OnKeyCandidateFromISR(void)
{
  if (s_key_candidate_events != UINT32_MAX)
  {
    s_key_candidate_events++;
  }
}

PwmApp_Mode PwmApp_GetMode(void)
{
  return s_mode;
}

uint16_t PwmApp_GetCompare(void)
{
  return s_led_ccr;
}

uint32_t PwmApp_GetBreathPeriodMs(void)
{
  return PWM_APP_BREATH_PERIOD_MS;
}
