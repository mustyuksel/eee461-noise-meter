/* Sound level from the onboard PDM microphone (I2S2 + DMA + ST PDM2PCM). */
#ifndef AUDIO_SPL_H
#define AUDIO_SPL_H

#include <stdint.h>

#define AUDIO_FAST_MS   125u    /* 8 updates per second */
#define AUDIO_SLOW_MS   1000u   /* 1 update per second  */

/* Watch these in Live Expressions */
extern volatile uint32_t audio_blocks;   /* 1 ms blocks received by DMA          */
extern volatile uint32_t audio_missed;   /* blocks lost because main was too slow */
extern int16_t  audio_pcm[16];           /* newest 16 samples (16 kHz)            */
extern float    audio_rms;               /* RMS of the last window                */
extern float    audio_db;                /* sound level, dB SPL after calibration */
extern float    audio_peak_db;           /* highest level since the last reset    */
extern float    audio_c_cal;             /* calibration offset in dB              */
extern uint32_t audio_error;             /* 0 = OK, anything else = setup problem */
extern uint32_t audio_max_us;            /* longest processing time, target <= 500 us */

void    Audio_Start(void);               /* call once, after all MX_..._Init()    */
uint8_t Audio_Process(void);             /* call in while(1); 1 = new dB value    */
void    Audio_SetWindow(uint32_t ms);    /* AUDIO_FAST_MS or AUDIO_SLOW_MS        */
void    Audio_ResetPeak(void);

#endif
