#ifndef _BOARD_CONFIG_H_
#define _BOARD_CONFIG_H_

#include <driver/gpio.h>

// Sample rates
#define AUDIO_INPUT_SAMPLE_RATE  16000
#define AUDIO_OUTPUT_SAMPLE_RATE 16000

// Single-port I2S Duplex Mode (required for ESP32-C3)
#define AUDIO_I2S_METHOD_DUPLEX

#define AUDIO_I2S_GPIO_MCLK GPIO_NUM_NC
#define AUDIO_I2S_GPIO_WS   GPIO_NUM_4   // Shared WS / LRC
#define AUDIO_I2S_GPIO_BCLK GPIO_NUM_3   // Shared SCK / BCLK
#define AUDIO_I2S_GPIO_DIN  GPIO_NUM_2   // INMP441 SD
#define AUDIO_I2S_GPIO_DOUT GPIO_NUM_7   // MAX98357A DIN

// Tactile Button
#define BOOT_BUTTON_GPIO    GPIO_NUM_1

// 0.96" SSD1306 I2C OLED (128x64)
#define DISPLAY_SDA_PIN     GPIO_NUM_5
#define DISPLAY_SCL_PIN     GPIO_NUM_6
#define DISPLAY_WIDTH       128
#define DISPLAY_HEIGHT      64
#define DISPLAY_MIRROR_X    true
#define DISPLAY_MIRROR_Y    true

// --- Face canvas / footer split ---
// Canvas holds eyes + mouth (y = 0..51). The bottom 12 px is an LVGL label
// for the scrolling subtitle, drawn outside the canvas so it survives the
// per-frame canvas clear.
#define FACE_CANVAS_W       128
#define FACE_CANVAS_H       52
#define FOOTER_Y            52
#define FOOTER_H            12

// --- Idle personality cycle (ms per phase) ---
#define IDLE_PHASE_SASSY_MS     6000
#define IDLE_PHASE_YAWN_MS      2500
#define IDLE_PHASE_SLEEPY_MS    5000
#define IDLE_PHASE_DEEPSLEEP_MS 8000

#endif // _BOARD_CONFIG_H_
