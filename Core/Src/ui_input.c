#include "ui_input.h"
#include "main.h"

#define DEBOUNCE_MS    20u
#define SHORT_MIN_MS   50u
#define SHORT_MAX_MS   800u
#define LONG_MS        1000u

static volatile uint32_t edge_tick;      /* time of the newest edge   */
static volatile uint8_t  edge_pending;   /* an edge is still settling */

static uint8_t  pressed;                 /* debounced button state */
static uint8_t  long_sent;
static uint32_t press_tick;

/* Interrupt side: only remember that the button moved, and when */
void HAL_GPIO_EXTI_Callback(uint16_t GPIO_Pin)
{
  if (GPIO_Pin == GPIO_PIN_0)
  {
    edge_tick = HAL_GetTick();
    edge_pending = 1;
  }
}

/* Main-loop side */
UI_Event_t UI_Process(void)
{
  uint32_t now = HAL_GetTick();

  /* The contacts bounce for a few ms. Every bounce restarts this wait. */
  if (edge_pending && (now - edge_tick) >= DEBOUNCE_MS)
  {
    uint8_t level;
    edge_pending = 0;                    /* clear first, so a new edge is not lost */
    level = (HAL_GPIO_ReadPin(GPIOA, GPIO_PIN_0) == GPIO_PIN_SET) ? 1u : 0u;

    if (level && !pressed)
    {
      pressed = 1;
      long_sent = 0;
      press_tick = edge_tick;
    }
    else if (!level && pressed)
    {
      uint32_t held = edge_tick - press_tick;
      pressed = 0;
      if (!long_sent && held >= SHORT_MIN_MS && held <= SHORT_MAX_MS)
      {
        return UI_SHORT_PRESS;
      }
    }
  }

  if (pressed && !long_sent && !edge_pending && (now - press_tick) >= LONG_MS)
  {
    long_sent = 1;
    return UI_LONG_PRESS;
  }
  return UI_NONE;
}
