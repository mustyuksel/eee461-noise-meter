/* Settings for the 0.96" 128x64 SSD1306 OLED on I2C3 (PA8 = SCL, PC9 = SDA)
 * of the STM32F407G-DISC1. Library: github.com/afiskon/stm32-ssd1306 (MIT) */
#ifndef __SSD1306_CONF_H__
#define __SSD1306_CONF_H__

#define STM32F4
#define SSD1306_USE_I2C
#define SSD1306_I2C_PORT        hi2c3
#define SSD1306_I2C_ADDR        (0x3C << 1)

#define SSD1306_WIDTH           128
#define SSD1306_HEIGHT          64

#define SSD1306_INCLUDE_FONT_6x8
#define SSD1306_INCLUDE_FONT_7x10
#define SSD1306_INCLUDE_FONT_11x18
#define SSD1306_INCLUDE_FONT_16x26

#endif /* __SSD1306_CONF_H__ */
