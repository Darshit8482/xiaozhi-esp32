#ifndef _BOARD_CONFIG_H_
#define _BOARD_CONFIG_H_

#include <driver/gpio.h>

#define AUDIO_INPUT_SAMPLE_RATE  16000
#define AUDIO_OUTPUT_SAMPLE_RATE 24000

#define AUDIO_I2S_METHOD_SIMPLEX

// INMP441 Microphone (L/R tied to GND)
#define AUDIO_I2S_MIC_GPIO_WS   GPIO_NUM_4
#define AUDIO_I2S_MIC_GPIO_SCK  GPIO_NUM_3
#define AUDIO_I2S_MIC_GPIO_DIN  GPIO_NUM_2

// MAX98357A Amplifier
#define AUDIO_I2S_SPK_GPIO_DOUT GPIO_NUM_7
#define AUDIO_I2S_SPK_GPIO_BCLK GPIO_NUM_8
#define AUDIO_I2S_SPK_GPIO_LRC  GPIO_NUM_10

// Tactile Listening Button
#define BOOT_BUTTON_GPIO        GPIO_NUM_1

// 0.96" 128x64 SSD1306 I2C OLED
#define DISPLAY_SDA_PIN         GPIO_NUM_5
#define DISPLAY_SCL_PIN         GPIO_NUM_6
#define DISPLAY_WIDTH           128
#define DISPLAY_HEIGHT          64
#define DISPLAY_MIRROR_X        true
#define DISPLAY_MIRROR_Y        true

#endif // _BOARD_CONFIG_H_
