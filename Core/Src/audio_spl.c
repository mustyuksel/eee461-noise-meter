#include "audio_spl.h"
#include "main.h"
#include "pdm2pcm_glo.h"
#include <math.h>

#define PDM_WORDS    64u     /* 64 x 16 bits = 1024 bits = 1 ms at 1.024 MHz */
#define PCM_SAMPLES  16u     /* 1 ms at 16 kHz */
#define SETTLE_MS    300u    /* ignore the mic and filter start-up */
#define MIC_GAIN_DB  12      /* leaves headroom for loud sounds */

extern I2S_HandleTypeDef hi2s2;

volatile uint32_t audio_blocks;
volatile uint32_t audio_missed;
int16_t  audio_pcm[PCM_SAMPLES];
float    audio_rms;
float    audio_db;
float    audio_peak_db;
float    audio_c_cal = 28.3f;   /* calibrated 27.12.2026 at 70 dB, 1 kHz, against a phone app */
uint32_t audio_error;
uint32_t audio_max_us;

static uint16_t pdm_dma[2u * PDM_WORDS];         /* DMA fills one half while we read the other */
static volatile uint8_t half_ready[2];

static PDM_Filter_Handler_t filter;
static PDM_Filter_Config_t  filter_cfg;

static uint32_t window_ms = AUDIO_FAST_MS;
static uint32_t blocks_in_window;
static uint32_t settle_left;
static uint64_t sum_sq;
static uint8_t  next_half;

/* ---- Interrupt side: only set flags ---- */

static void block_done(uint8_t half)
{
  audio_blocks++;
  if (half_ready[half])
  {
    audio_missed++;                              /* main had not finished the previous one */
  }
  half_ready[half] = 1;
}

void HAL_I2S_RxHalfCpltCallback(I2S_HandleTypeDef *hi2s)
{
  if (hi2s->Instance == SPI2) { block_done(0); }
}

void HAL_I2S_RxCpltCallback(I2S_HandleTypeDef *hi2s)
{
  if (hi2s->Instance == SPI2) { block_done(1); }
}

/* ---- Main-loop side ---- */

void Audio_Start(void)
{
  __HAL_RCC_CRC_CLK_ENABLE();                    /* the ST library needs the CRC unit */

  filter.bit_order        = PDM_FILTER_BIT_ORDER_LSB;
  filter.endianness       = PDM_FILTER_ENDIANNESS_LE;
  filter.high_pass_tap    = 2122358088;          /* removes the DC offset */
  filter.in_ptr_channels  = 1;
  filter.out_ptr_channels = 1;
  audio_error = PDM_Filter_Init(&filter);

  filter_cfg.decimation_factor     = PDM_FILTER_DEC_FACTOR_64;
  filter_cfg.output_samples_number = PCM_SAMPLES;
  filter_cfg.mic_gain              = MIC_GAIN_DB;
  audio_error |= PDM_Filter_setConfig(&filter, &filter_cfg);

  /* cycle counter, used to measure the processing time */
  CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
  DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;

  settle_left = SETTLE_MS;
  Audio_ResetPeak();

  if (HAL_I2S_Receive_DMA(&hi2s2, pdm_dma, 2u * PDM_WORDS) != HAL_OK)
  {
    audio_error |= 0x10000u;                     /* I2S or DMA did not start */
  }
}

static uint8_t process_block(void)
{
  uint16_t swapped[PDM_WORDS];
  const uint16_t *src;
  uint32_t i;

  if (!half_ready[next_half])
  {
    if (!half_ready[next_half ^ 1u]) { return 0; }
    next_half ^= 1u;                             /* get back in step after a missed block */
  }

  /* I2S stores each 16-bit word with its bytes the other way round for the filter */
  src = &pdm_dma[next_half * PDM_WORDS];
  for (i = 0; i < PDM_WORDS; i++)
  {
    swapped[i] = (uint16_t)((src[i] << 8) | (src[i] >> 8));
  }
  half_ready[next_half] = 0;
  next_half ^= 1u;
  if (half_ready[next_half])
  {
    audio_missed++;                              /* too late: DMA was already writing over this block */
  }

  PDM_Filter(swapped, audio_pcm, &filter);

  if (settle_left > 0u) { settle_left--; return 0; }

  for (i = 0; i < PCM_SAMPLES; i++)
  {
    int32_t s = audio_pcm[i];
    sum_sq += (uint32_t)(s * s);
  }

  if (++blocks_in_window < window_ms) { return 0; }

  audio_rms = sqrtf((float)sum_sq / (float)(blocks_in_window * PCM_SAMPLES));
  sum_sq = 0;
  blocks_in_window = 0;

  /* below 1.0 the logarithm would go negative or fail, so hold the floor */
  audio_db = 20.0f * log10f(audio_rms > 1.0f ? audio_rms : 1.0f) + audio_c_cal;
  if (audio_db > audio_peak_db) { audio_peak_db = audio_db; }
  return 1;
}

uint8_t Audio_Process(void)
{
  uint32_t start = DWT->CYCCNT;
  uint8_t new_value = process_block();
  uint32_t us = (DWT->CYCCNT - start) / (SystemCoreClock / 1000000u);

  if (us > audio_max_us) { audio_max_us = us; }
  return new_value;
}

void Audio_SetWindow(uint32_t ms)
{
  window_ms = ms;
  blocks_in_window = 0;
  sum_sq = 0;
}

void Audio_ResetPeak(void)
{
  audio_peak_db = audio_db;                      /* start again from the current level */
}
