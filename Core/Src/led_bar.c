#include "led_bar.h"
#include "main.h"

#define PWM_FULL   1000.0f      /* TIM4 period 999 -> 1000 steps */
#define PWM_MIN    30.0f        /* faintest visible light */

extern TIM_HandleTypeDef htim4;

/* Each LED belongs to one loudness range. Inside its range the LED gets
 * brighter, above its range it stays fully on. */
typedef struct
{
  uint32_t channel;
  float    from_db;
  float    to_db;
} LedTier_t;

static const LedTier_t tiers[4] =
{
  { TIM_CHANNEL_1, 40.0f, 60.0f },   /* PD12 green  */
  { TIM_CHANNEL_2, 60.0f, 75.0f },   /* PD13 orange */
  { TIM_CHANNEL_3, 75.0f, 85.0f },   /* PD14 red    */
  { TIM_CHANNEL_4, 85.0f, 95.0f }    /* PD15 blue   */
};

void LedBar_Start(void)
{
  uint32_t i;
  for (i = 0; i < 4u; i++)
  {
    __HAL_TIM_SET_COMPARE(&htim4, tiers[i].channel, 0);
    HAL_TIM_PWM_Start(&htim4, tiers[i].channel);
  }
}

void LedBar_Show(float db)
{
  uint32_t i;
  for (i = 0; i < 4u; i++)
  {
    float duty;
    float part = (db - tiers[i].from_db) / (tiers[i].to_db - tiers[i].from_db);

    if (part >= 1.0f)
    {
      duty = PWM_FULL;
    }
    else if (part > 0.0f || (i == 3u && part == 0.0f))   /* blue starts at exactly 85 dB */
    {
      /* squared, because the eye sees low brightness steps more strongly */
      duty = PWM_MIN + (PWM_FULL - PWM_MIN) * part * part;
    }
    else
    {
      duty = (i == 0u) ? PWM_MIN : 0.0f;                 /* green never goes fully off */
    }
    __HAL_TIM_SET_COMPARE(&htim4, tiers[i].channel, (uint32_t)duty);
  }
}

void LedBar_SelfTest(void)
{
  int32_t db;
  for (db = 40; db <= 95; db++) { LedBar_Show((float)db); HAL_Delay(18); }
  for (db = 95; db >= 40; db--) { LedBar_Show((float)db); HAL_Delay(18); }
}
