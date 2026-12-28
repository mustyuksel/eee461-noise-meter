/* Live OLED screen: dB, peak, mode and level bar.
 * Never waits for the OLED, so the 1 ms audio blocks are not disturbed. */
#ifndef DISPLAY_UI_H
#define DISPLAY_UI_H

#include <stdint.h>

/* Watch these in Live Expressions */
extern uint8_t  display_online;     /* 1 = the OLED is answering            */
extern uint32_t display_frames;     /* complete screens sent                */
extern uint32_t display_errors;     /* times the OLED was lost or not found */

void DisplayUI_Start(void);                                   /* call once, after MX_I2C3_Init() */
void DisplayUI_Show(float db, float peak_db, uint8_t slow);   /* new values to show              */
void DisplayUI_Process(void);                                 /* call in while(1), does one small step */

#endif
