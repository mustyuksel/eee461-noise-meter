#include "display_ui.h"
#include "main.h"
#include "ssd1306.h"
#include "ssd1306_fonts.h"

/* How it works: DisplayUI_Process() is called all the time from while(1) and
 * does one short step per call: draw one character, or start sending one
 * part of the screen. The I2C3 interrupt sends the bytes in the background
 * and only sets a flag when it is done. */

#define OLED_ADDR      (0x3C << 1)
#define CTRL_COMMAND   0x00u
#define CTRL_DATA      0x40u
#define PAGES          8u        /* 64 pixel rows = 8 pages of 128 bytes */
#define TX_TIMEOUT_MS  10u       /* NFR-5: give up on a stuck transfer   */
#define RETRY_MS       200u      /* look for a lost OLED 5 times a second */

#define BAR_MIN_DB     40.0f
#define BAR_MAX_DB     95.0f

extern I2C_HandleTypeDef hi2c3;
extern uint8_t SSD1306_Buffer[SSD1306_BUFFER_SIZE];

uint8_t  display_online;
uint32_t display_frames;
uint32_t display_errors;

typedef enum { ST_OFFLINE, ST_INIT, ST_IDLE, ST_DRAW, ST_SETTINGS, ST_PAGE_ADDR, ST_PAGE_DATA } State_t;

static State_t  state = ST_OFFLINE;
static uint32_t t0;                      /* start time of the wait or transfer */
static volatile uint8_t tx_done;
static volatile uint8_t tx_error;

static float   new_db, new_peak;         /* newest values from the main loop */
static uint8_t new_slow, new_pending;

static uint8_t page;
static uint8_t page_cmd[3];

/* Same start-up commands as ssd1306_Init(), sent in one transfer */
static uint8_t init_cmd[] =
{
  0xAE, 0x20, 0x00, 0xB0, 0xC8, 0x00, 0x10, 0x40, 0x81, 0xFF, 0xA1, 0xA6,
  0xA8, 0x3F, 0xA4, 0xD3, 0x00, 0xD5, 0xF0, 0xD9, 0x22, 0xDA, 0x12, 0xDB,
  0x20, 0x8D, 0x14, 0xAF
};

/* ---- Interrupt side: only set flags ---- */

void HAL_I2C_MemTxCpltCallback(I2C_HandleTypeDef *hi2c)
{
  if (hi2c == &hi2c3) { tx_done = 1; }
}

void HAL_I2C_ErrorCallback(I2C_HandleTypeDef *hi2c)
{
  if (hi2c == &hi2c3) { tx_error = 1; }
}

/* ---- I2C helpers ---- */

static void go_offline(void)
{
  if (state != ST_OFFLINE) { display_errors++; }
  display_online = 0;
  state = ST_OFFLINE;
  t0 = HAL_GetTick();
}

static void start_tx(uint8_t control, uint8_t *data, uint16_t size, State_t next)
{
  tx_done = 0;
  tx_error = 0;
  t0 = HAL_GetTick();
  state = next;
  if ((__HAL_I2C_GET_FLAG(&hi2c3, I2C_FLAG_BUSY) != RESET) ||
      (HAL_I2C_Mem_Write_IT(&hi2c3, OLED_ADDR, control, I2C_MEMADD_SIZE_8BIT, data, size) != HAL_OK))
  {
    go_offline();
  }
}

/* 1 = finished, 0 = still sending. Goes offline on an error or timeout. */
static uint8_t tx_finished(void)
{
  if (tx_error)
  {
    go_offline();
    return 0;
  }
  if (tx_done && (__HAL_I2C_GET_FLAG(&hi2c3, I2C_FLAG_BUSY) == RESET))
  {
    return 1;
  }
  if ((HAL_GetTick() - t0) > TX_TIMEOUT_MS)
  {
    go_offline();
  }
  return 0;
}

static void short_wait(void)
{
  volatile uint32_t n;
  for (n = 0; n < 100u; n++) { }         /* a few microseconds */
}

/* Restart I2C3. If the OLED was cut off in the middle of a byte it may hold
 * SDA low, so give it nine clock pulses to finish that byte first. */
static void bus_restart(void)
{
  GPIO_InitTypeDef gpio = {0};
  uint32_t i;

  HAL_I2C_DeInit(&hi2c3);

  gpio.Pin = GPIO_PIN_8;
  gpio.Mode = GPIO_MODE_OUTPUT_OD;
  gpio.Pull = GPIO_PULLUP;
  gpio.Speed = GPIO_SPEED_FREQ_HIGH;
  HAL_GPIO_WritePin(GPIOA, GPIO_PIN_8, GPIO_PIN_SET);
  HAL_GPIO_Init(GPIOA, &gpio);
  for (i = 0; i < 9u; i++)
  {
    HAL_GPIO_WritePin(GPIOA, GPIO_PIN_8, GPIO_PIN_RESET);
    short_wait();
    HAL_GPIO_WritePin(GPIOA, GPIO_PIN_8, GPIO_PIN_SET);
    short_wait();
  }

  HAL_I2C_Init(&hi2c3);

  /* Weak pull-ups keep SCL (PA8) and SDA (PC9) high when a wire is unplugged */
  MODIFY_REG(GPIOA->PUPDR, GPIO_PUPDR_PUPD8_Msk, GPIO_PUPDR_PUPD8_0);
  MODIFY_REG(GPIOC->PUPDR, GPIO_PUPDR_PUPD9_Msk, GPIO_PUPDR_PUPD9_0);
}

/* ---- Drawing ---- */

typedef struct
{
  char    text[12];
  uint8_t x, y;
  const SSD1306_Font_t *font;
} Label_t;

static Label_t label[4];                 /* mode, peak, big dB value, "dB" */
static uint8_t label_no, char_no;
static float   bar_db;

/* Writes 62.4 as text and returns its length. printf is not used because
 * its float support is switched off by default in CubeIDE. */
static uint8_t put_db(char *out, float db)
{
  uint32_t tenths, whole;
  uint8_t n = 0;

  if (!(db > 0.0f)) { db = 0.0f; }
  if (db > 199.9f)  { db = 199.9f; }
  tenths = (uint32_t)(db * 10.0f + 0.5f);
  whole = tenths / 10u;

  if (whole >= 100u) { out[n++] = (char)('0' + whole / 100u); }
  if (whole >= 10u)  { out[n++] = (char)('0' + (whole / 10u) % 10u); }
  out[n++] = (char)('0' + whole % 10u);
  out[n++] = '.';
  out[n++] = (char)('0' + tenths % 10u);
  out[n] = '\0';
  return n;
}

static void set_text(char *out, const char *in)
{
  while ((*out++ = *in++) != '\0') { }
}

static void draw_begin(void)
{
  uint8_t n;

  set_text(label[0].text, new_slow ? "SLOW" : "FAST");
  label[0].x = 0;
  label[0].y = 0;
  label[0].font = &Font_7x10;

  set_text(label[1].text, "PEAK ");
  n = (uint8_t)(5u + put_db(&label[1].text[5], new_peak));
  label[1].x = (uint8_t)(SSD1306_WIDTH - 7u * n);
  label[1].y = 0;
  label[1].font = &Font_7x10;

  n = put_db(label[2].text, new_db);
  label[2].x = (uint8_t)(80u - 16u * n);         /* right-aligned, so digits do not jump */
  label[2].y = 16;
  label[2].font = &Font_16x26;

  set_text(label[3].text, "dB");
  label[3].x = 86;
  label[3].y = 22;
  label[3].font = &Font_11x18;

  bar_db = new_db;
  label_no = 0;
  char_no = 0;
  ssd1306_Fill(Black);
}

/* Level bar in the two lowest pages: frame, filling, and marks at 60, 75 and 85 dB */
static uint8_t bar_x(float db)
{
  float part = (db - BAR_MIN_DB) / (BAR_MAX_DB - BAR_MIN_DB);
  if (!(part > 0.0f)) { part = 0.0f; }
  if (part > 1.0f)    { part = 1.0f; }
  return (uint8_t)(part * 127.0f);
}

static void draw_bar(void)
{
  uint8_t *upper = &SSD1306_Buffer[6u * SSD1306_WIDTH];
  uint8_t *lower = &SSD1306_Buffer[7u * SSD1306_WIDTH];
  uint8_t filled = bar_x(bar_db);
  uint32_t x;

  for (x = 0; x < SSD1306_WIDTH; x++)
  {
    uint8_t solid = (x < filled) || (x == 0u) || (x == SSD1306_WIDTH - 1u);
    upper[x] = solid ? 0xF8 : 0x08;
    lower[x] = solid ? 0x7F : 0x40;
  }
  upper[bar_x(60.0f)] |= 0x03;
  upper[bar_x(75.0f)] |= 0x03;
  upper[bar_x(85.0f)] |= 0x03;
}

/* Draws one character per call. Returns 1 when the picture is complete. */
static uint8_t draw_step(void)
{
  Label_t *l = &label[label_no];

  if (char_no == 0u) { ssd1306_SetCursor(l->x, l->y); }
  ssd1306_WriteChar(l->text[char_no], *l->font, White);
  char_no++;

  if (l->text[char_no] == '\0')
  {
    char_no = 0;
    label_no++;
    if (label_no == 4u)
    {
      draw_bar();
      return 1;
    }
  }
  return 0;
}

static void send_page_address(void)
{
  page_cmd[0] = (uint8_t)(0xB0u + page);
  page_cmd[1] = 0x00;
  page_cmd[2] = 0x10;
  start_tx(CTRL_COMMAND, page_cmd, sizeof(page_cmd), ST_PAGE_ADDR);
}

/* ---- Public functions ---- */

void DisplayUI_Start(void)
{
  state = ST_OFFLINE;                    /* the first Process() calls find and start the OLED */
  t0 = HAL_GetTick();
}

void DisplayUI_Show(float db, float peak_db, uint8_t slow)
{
  new_db = db;
  new_peak = peak_db;
  new_slow = slow;
  new_pending = 1;
}

void DisplayUI_Process(void)
{
  switch (state)
  {
    case ST_OFFLINE:
      if ((HAL_GetTick() - t0) >= RETRY_MS)
      {
        bus_restart();
        start_tx(CTRL_COMMAND, init_cmd, sizeof(init_cmd), ST_INIT);
      }
      break;

    case ST_INIT:
      if (tx_finished())
      {
        display_online = 1;
        new_pending = 1;                 /* redraw everything after a reconnect */
        state = ST_IDLE;
      }
      break;

    case ST_IDLE:
      if (new_pending)
      {
        new_pending = 0;
        draw_begin();
        state = ST_DRAW;
      }
      break;

    case ST_DRAW:
      if (draw_step())
      {
        /* Repeat the settings (without 0xAE, display off) before every picture,
         * so the OLED comes back even if its power wire was loose for a moment */
        start_tx(CTRL_COMMAND, &init_cmd[1], sizeof(init_cmd) - 1u, ST_SETTINGS);
      }
      break;

    case ST_SETTINGS:
      if (tx_finished())
      {
        page = 0;
        send_page_address();
      }
      break;

    case ST_PAGE_ADDR:
      if (tx_finished())
      {
        start_tx(CTRL_DATA, &SSD1306_Buffer[page * SSD1306_WIDTH], SSD1306_WIDTH, ST_PAGE_DATA);
      }
      break;

    case ST_PAGE_DATA:
      if (tx_finished())
      {
        page++;
        if (page < PAGES)
        {
          send_page_address();
        }
        else
        {
          display_frames++;
          state = ST_IDLE;
        }
      }
      break;
  }
}
