/* Noise bar on the four onboard LEDs (TIM4 PWM, 1 kHz). */
#ifndef LED_BAR_H
#define LED_BAR_H

void LedBar_Start(void);        /* call once, after MX_TIM4_Init() */
void LedBar_Show(float db);     /* light the LEDs for this sound level */
void LedBar_SelfTest(void);     /* sweeps all LEDs up and down, takes about 2 s */

#endif
