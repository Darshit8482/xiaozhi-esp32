#include "wifi_board.h"
#include "audio_codecs/no_audio_codec.h"
#include "display/oled_display.h"
#include "system_reset.h"
#include "application.h"
#include "button.h"
#include "config.h"
#include "iot/thing_manager.h"

#include <wifi_station.h>
#include <esp_log.h>
#include <esp_timer.h>
#include <esp_sleep.h>
#include <driver/i2c_master.h>
#include <driver/gpio.h>
#include <esp_lcd_panel_io.h>
#include <esp_lcd_panel_ops.h>
#include <esp_lcd_panel_vendor.h>
#include <lvgl.h>

#define TAG "MyC3PocketBoard"

// Hardware Pinout for ESP32-C3 SuperMini
#define DISPLAY_SDA_PIN     GPIO_NUM_5
#define DISPLAY_SCL_PIN     GPIO_NUM_6
#define DISPLAY_WIDTH       128
#define DISPLAY_HEIGHT      64
#define DISPLAY_I2C_ADDR    0x3C

#define AUDIO_I2S_BCLK_PIN  GPIO_NUM_3
#define AUDIO_I2S_WS_PIN    GPIO_NUM_4
#define AUDIO_I2S_DIN_PIN   GPIO_NUM_2   // INMP441 SD
#define AUDIO_I2S_DOUT_PIN  GPIO_NUM_7   // MAX98357A DIN

#define BOOT_BUTTON_PIN     GPIO_NUM_1

// Idle Personality Thresholds (seconds)
#define IDLE_LOOK_AROUND_SEC  30
#define IDLE_YAWN_SEC         60
#define IDLE_SLEEP_SEC        120
#define IDLE_DEEP_SLEEP_SEC   300

// Custom Display: Keeps smiling/animated face on top while scrolling AI reply in footer
class PocketOledDisplay : public OledDisplay {
private:
    lv_obj_t* reply_footer_label_ = nullptr;

public:
    PocketOledDisplay(esp_lcd_panel_io_handle_t panel_io, esp_lcd_panel_handle_t panel,
                      int width, int height, bool mirror_x, bool mirror_y,
                      DisplayFonts fonts)
        : OledDisplay(panel_io, panel, width, height, mirror_x, mirror_y, fonts) {
        DisplayLockGuard lock(this);
        lv_obj_t* screen = lv_screen_active();

        // Create a dedicated bottom footer bar (y = 48..63) for AI replies
        reply_footer_label_ = lv_label_create(screen);
        lv_obj_set_width(reply_footer_label_, width);
        lv_obj_align(reply_footer_label_, LV_ALIGN_BOTTOM_LEFT, 0, 0);
        lv_label_set_long_mode(reply_footer_label_, LV_LABEL_LONG_SCROLL_CIRCULAR);
        lv_obj_set_style_text_align(reply_footer_label_, LV_TEXT_ALIGN_LEFT, 0);
        lv_label_set_text(reply_footer_label_, "Ready");
    }

    // Route AI & user text into the scrolling footer while keeping the face visible
    virtual void SetChatMessage(const char* role, const char* content) override {
        DisplayLockGuard lock(this);
        if (!reply_footer_label_ || !content) return;

        // Strip newlines so circular horizontal scrolling stays smooth on 1 line
        std::string clean_text(content);
        for (char& c : clean_text) {
            if (c == '\n' || c == '\r') c = ' ';
        }

        if (strcmp(role, "assistant") == 0) {
            SetEmotion("happy");  // Keep face smiling while replying
            lv_label_set_text(reply_footer_label_, clean_text.c_str());
        } else if (strcmp(role, "user") == 0) {
            std::string user_msg = "> " + clean_text;
            lv_label_set_text(reply_footer_label_, user_msg.c_str());
        } else {
            lv_label_set_text(reply_footer_label_, clean_text.c_str());
        }
    }

    void SetFooterText(const char* text) {
        DisplayLockGuard lock(this);
        if (reply_footer_label_ && text) {
            lv_label_set_text(reply_footer_label_, text);
        }
    }
};

class MyC3PocketBoard : public WifiBoard {
private:
    i2c_master_bus_handle_t display_i2c_bus_ = nullptr;
    esp_lcd_panel_io_handle_t panel_io_ = nullptr;
    esp_lcd_panel_handle_t panel_ = nullptr;
    PocketOledDisplay* display_ = nullptr;
    Button boot_button_;

    esp_timer_handle_t idle_timer_ = nullptr;
    int64_t last_activity_us_ = 0;
    int64_t press_start_us_ = 0;
    int idle_stage_ = 0;

    void InitializeDisplayI2c() {
        i2c_master_bus_config_t bus_config = {
            .i2c_port = I2C_NUM_0,
            .sda_io_num = DISPLAY_SDA_PIN,
            .scl_io_num = DISPLAY_SCL_PIN,
            .clk_source = I2C_CLK_SRC_DEFAULT,
            .glitch_ignore_cnt = 7,
            .intr_priority = 0,
            .trans_queue_depth = 0,
            .flags = {
                .enable_internal_pullup = 1,
            },
        };
        ESP_ERROR_CHECK(i2c_new_master_bus(&bus_config, &display_i2c_bus_));
    }

    void InitializeSsd1306Display() {
        esp_lcd_panel_io_i2c_config_t io_config = {
            .dev_addr = DISPLAY_I2C_ADDR,
            .on_color_trans_done = nullptr,
            .user_ctx = nullptr,
            .control_phase_bytes = 1,
            .dc_bit_offset = 6,
            .lcd_cmd_bits = 8,
            .lcd_param_bits = 8,
            .flags = {
                .dc_low_on_data = 0,
                .disable_control_phase = 0,
            },
            .scl_speed_hz = 400 * 1000,
        };
        ESP_ERROR_CHECK(esp_lcd_new_panel_io_i2c(display_i2c_bus_, &io_config, &panel_io_));

        esp_lcd_panel_dev_config_t panel_config = {
            .reset_gpio_num = GPIO_NUM_NC,
            .rgb_ele_order = LCD_RGB_ELEMENT_ORDER_RGB,
            .bits_per_pixel = 1,
        };
        ESP_ERROR_CHECK(esp_lcd_new_panel_ssd1306(panel_io_, &panel_config, &panel_));
        ESP_ERROR_CHECK(esp_lcd_panel_reset(panel_));
        ESP_ERROR_CHECK(esp_lcd_panel_init(panel_));
        ESP_ERROR_CHECK(esp_lcd_panel_disp_on_off(panel_, true));

        display_ = new PocketOledDisplay(panel_io_, panel_, DISPLAY_WIDTH, DISPLAY_HEIGHT, true, true, {
            .text_font = &lv_font_montserrat_14,
            .icon_font = &lv_font_montserrat_14,
            .emoji_font = &lv_font_montserrat_14,
        });
    }

    void SetOledContrast(uint8_t contrast) {
        if (panel_io_) {
            esp_lcd_panel_io_tx_param(panel_io_, 0x81, &contrast, 1);
        }
    }

    void ResetIdleTimer() {
        last_activity_us_ = esp_timer_get_time();
        if (idle_stage_ >= 3) {
            SetOledContrast(0xCF);  // Restore full brightness
        }
        idle_stage_ = 0;
    }

    void InitializeButtons() {
        // Hold button -> Start listening (Push-to-Talk)
        boot_button_.OnPressDown([this]() {
            ResetIdleTimer();
            press_start_us_ = esp_timer_get_time();
            auto& app = Application::GetInstance();

            if (app.GetDeviceState() == kDeviceStateStarting && !WifiStation::GetInstance().IsConnected()) {
                ResetWifiConfiguration();
                return;
            }
            if (display_) {
                display_->SetEmotion("surprised");
                display_->SetFooterText("Listening...");
            }
            app.StartListening();
        });

        // Release button -> Stop listening (ignores accidental <150ms pocket taps)
        boot_button_.OnPressUp([this]() {
            ResetIdleTimer();
            auto& app = Application::GetInstance();
            int64_t held_ms = (esp_timer_get_time() - press_start_us_) / 1000;

            if (app.GetDeviceState() == kDeviceStateListening) {
                if (held_ms < 150) {
                    app.AbortSpeaking(kAbortReasonNone);
                    if (display_) {
                        display_->SetEmotion("happy");
                        display_->SetFooterText("Hold button to talk");
                    }
                } else {
                    if (display_) {
                        display_->SetEmotion("thinking");
                        display_->SetFooterText("Thinking...");
                    }
                    app.StopListening();
                }
            }
        });
    }

    void OnIdleTick() {
        auto& app = Application::GetInstance();
        auto state = app.GetDeviceState();

        // Keep smiling during AI speech and handle Wi-Fi setup screen cleanly
        if (state != kDeviceStateIdle) {
            if (state == kDeviceStateWifiConfiguring && display_) {
                display_->SetStatus("Wi-Fi Setup");
                display_->SetEmotion("curious");
                display_->SetFooterText("Join Xiaozhi AP -> 192.168.4.1");
            } else if (state == kDeviceStateSpeaking && display_) {
                display_->SetEmotion("happy");
            }
            ResetIdleTimer();
            return;
        }

        int64_t idle_sec = (esp_timer_get_time() - last_activity_us_) / 1000000;

        if (idle_sec >= IDLE_DEEP_SLEEP_SEC) {
            ESP_LOGI(TAG, "Idle > 5m, entering deep sleep...");
            if (display_) {
                display_->SetFooterText("Deep sleep... press btn");
                vTaskDelay(pdMS_TO_TICKS(500));
            }
            esp_lcd_panel_disp_on_off(panel_, false);
            esp_deep_sleep_enable_gpio_wakeup(BIT(BOOT_BUTTON_PIN), ESP_GPIO_WAKEUP_GPIO_LOW);
            esp_deep_sleep_start();
        } else if (idle_sec >= IDLE_SLEEP_SEC) {
            if (idle_stage_ < 3) {
                idle_stage_ = 3;
                SetOledContrast(0x10);  // Dim OLED
                if (display_) {
                    display_->SetEmotion("sleepy");
                    display_->SetFooterText("Zzz...");
                }
            }
        } else if (idle_sec >= IDLE_YAWN_SEC) {
            if (idle_stage_ < 2) {
                idle_stage_ = 2;
                if (display_) {
                    display_->SetEmotion("surprised");
                    display_->SetFooterText("*yawn*");
                }
            }
        } else if (idle_sec >= IDLE_LOOK_AROUND_SEC) {
            idle_stage_ = 1;
            if (idle_sec % 4 == 0 && display_) {
                const char* glances[] = {"thinking", "curious", "wink", "happy"};
                display_->SetEmotion(glances[(idle_sec / 4) % 4]);
                display_->SetFooterText("...");
            }
        }
    }

    void InitializeIdleTimer() {
        last_activity_us_ = esp_timer_get_time();
        esp_timer_create_args_t timer_args = {
            .callback = [](void* arg) {
                static_cast<MyC3PocketBoard*>(arg)->OnIdleTick();
            },
            .arg = this,
            .dispatch_method = ESP_TIMER_TASK,
            .name = "pocket_idle_timer",
            .skip_unhandled_events = true,
        };
        ESP_ERROR_CHECK(esp_timer_create(&timer_args, &idle_timer_));
        ESP_ERROR_CHECK(esp_timer_start_periodic(idle_timer_, 1000000));
    }

    void InitializeIot() {
        auto& thing_manager = iot::ThingManager::GetInstance();
        thing_manager.AddThing(iot::CreateThing("Speaker"));
    }

public:
    MyC3PocketBoard() : boot_button_(BOOT_BUTTON_PIN) {
        InitializeDisplayI2c();
        InitializeSsd1306Display();
        InitializeButtons();
        InitializeIdleTimer();
        InitializeIot();
    }

    virtual AudioCodec* GetAudioCodec() override {
        // Duplex mode shares BCLK (GPIO 3) and WS (GPIO 4) cleanly on ESP32-C3
        static NoAudioCodecDuplex audio_codec(
            AUDIO_INPUT_SAMPLE_RATE,
            AUDIO_OUTPUT_SAMPLE_RATE,
            AUDIO_I2S_BCLK_PIN,
            AUDIO_I2S_WS_PIN,
            AUDIO_I2S_DOUT_PIN,
            AUDIO_I2S_DIN_PIN
        );
        return &audio_codec;
    }

    virtual Display* GetDisplay() override {
        return display_;
    }
};

DECLARE_BOARD(MyC3PocketBoard);
