/* Blue user button B1 (PA0, EXTI0) with debounce, short press and long press. */
#ifndef UI_INPUT_H
#define UI_INPUT_H

typedef enum
{
  UI_NONE = 0,
  UI_SHORT_PRESS,     /* pressed for 50 to 800 ms, reported when released */
  UI_LONG_PRESS       /* held for 1000 ms, reported while still held      */
} UI_Event_t;

UI_Event_t UI_Process(void);    /* call in while(1), returns each event once */

#endif
