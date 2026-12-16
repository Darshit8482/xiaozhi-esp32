#include "wifi_board.h"
#include "codecs/no_audio_codec.h"
#include "display/display.h"
#include "system_reset.h"
#include "application.h"
#include "button.h"
#include "config.h"

#include <esp_log.h>
#include <esp_timer.h>
#include <esp_sleep.h>
#include <esp_random.h>
#include <driver/i2c_master.h>
#include <driver/gpio.h>
#include <esp_lcd_panel_io.h>
#include <esp_lcd_panel_ops.h>
#include <esp_lcd_panel_vendor.h>
#include <esp_lvgl_port.h>
#include <lvgl.h>
#include <nvs_flash.h>
#include <nvs.h>
#include <time.h>
#include <cmath>
#include <cstring>
#include <string>
#include <vector>
#include <cstdio>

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

// Offline Sound Awareness & Audio Boost Settings
#define SOUND_SPIKE_RMS_THRESHOLD  1400
#define PCM_VOLUME_BOOST_FACTOR    1.8f   // Boosts output loudness cleanly (1.5f - 2.2f)

// ============================================================================
// 1. EMO-Style Procedural Robot Eye Display (128x48 Canvas + 128x16 Footer)
// ============================================================================
class PocketEyeDisplay : public Display {
private:
    lv_disp_t* disp_ = nullptr;
    lv_obj_t* eye_canvas_ = nullptr;
    lv_obj_t* footer_label_ = nullptr;
    uint8_t* canvas_buf_ = nullptr;
    esp_timer_handle_t anim_timer_ = nullptr;

    std::string current_mood_ = "neutral";
    int eye_offset_x_ = 0;
    int eye_offset_y_ = 0;
    int blink_step_ = 0;
    int anim_frame_ = 0;

    static constexpr int EYE_AREA_W = 128;
    static constexpr int EYE_AREA_H = 48;

    void SetPixel(int x, int y, bool on) {
        if (x < 0 || x >= EYE_AREA_W || y < 0 || y >= EYE_AREA_H || !canvas_buf_) return;
        uint8_t* pixels = canvas_buf_ + 8;
        int stride = EYE_AREA_W / 8;
        int idx = y * stride + (x >> 3);
        uint8_t mask = 0x80 >> (x & 7);
        if (on) pixels[idx] |= mask;
        else    pixels[idx] &= ~mask;
    }

    void FillRect(int x0, int y0, int w, int h, bool on) {
        for (int y = y0; y < y0 + h; y++) {
            for (int x = x0; x < x0 + w; x++) {
                SetPixel(x, y, on);
            }
        }
    }

    void FillRoundRect(int x0, int y0, int w, int h, int r, bool on) {
        for (int y = 0; y < h; y++) {
            for (int x = 0; x < w; x++) {
                int dx = 0, dy = 0;
                if (x < r) dx = r - x;
                else if (x >= w - r) dx = x - (w - r - 1);
                if (y < r) dy = r - y;
                else if (y >= h - r) dy = y - (h - r - 1);
                if (dx * dx + dy * dy <= r * r) {
                    SetPixel(x0 + x, y0 + y, on);
                }
            }
        }
    }

    void DrawZzz(int x, int y, int size) {
        FillRect(x, y, size, 1, true);
        FillRect(x, y + size - 1, size, 1, true);
        for (int i = 0; i < size; i++) {
            SetPixel(x + size - 1 - i, y + i, true);
        }
    }

    void DrawEmoteTicks(int x, int y) {
        // Three EMO-style spark/alert ticks (\ | /) above the top-right eye
        SetPixel(x - 6, y - 4, true);
        SetPixel(x - 5, y - 3, true);
        SetPixel(x - 4, y - 2, true);

        SetPixel(x, y - 6, true);
        SetPixel(x, y - 5, true);
        SetPixel(x, y - 4, true);

        SetPixel(x + 5, y - 4, true);
        SetPixel(x + 4, y - 3, true);
        SetPixel(x + 3, y - 2, true);
    }

    void RenderEyes() {
        if (!canvas_buf_ || !eye_canvas_) return;
        memset(canvas_buf_ + 8, 0x00, (EYE_AREA_W * EYE_AREA_H) / 8);

        // EMO-style solid, pupil-less rounded-square eye blocks
        int ew = 32;
        int eh = 30;
        int lx = 26 + eye_offset_x_;
        int rx = 70 + eye_offset_x_;
        int ey = 10 + eye_offset_y_;

        if (current_mood_ == "sleeping") {
            // Closed downward curved eyes (U U) + floating Zzz
            FillRoundRect(lx, ey + 14, ew, 10, 5, true);
            FillRoundRect(lx + 3, ey + 11, ew - 6, 9, 4, false);
            FillRoundRect(rx, ey + 14, ew, 10, 5, true);
            FillRoundRect(rx + 3, ey + 11, ew - 6, 9, 4, false);

            int float_y = (anim_frame_ % 4);
            DrawZzz(106, 6 - float_y, 5);
            DrawZzz(114, 14 - float_y, 7);
        }
        else if (current_mood_ == "happy" || current_mood_ == "loving") {
            // EMO happy arches (^ ^) + spark ticks
            FillRoundRect(lx, ey + 4, ew, 22, 10, true);
            FillRoundRect(lx + 3, ey + 14, ew - 6, 15, 7, false);
            FillRoundRect(rx, ey + 4, ew, 22, 10, true);
            FillRoundRect(rx + 3, ey + 14, ew - 6, 15, 7, false);
            DrawEmoteTicks(rx + ew - 2, ey + 2);
        }
        else if (current_mood_ == "yawning") {
            // Sleepy half-lids + open oval yawn mouth
            FillRoundRect(lx, ey + 12, ew, 8, 4, true);
            FillRoundRect(rx, ey + 12, ew, 8, 4, true);
            FillRoundRect(57, 29, 14, 15, 7, true);
            FillRoundRect(60, 32, 8, 9, 4, false);
        }
        else if (current_mood_ == "surprised" || current_mood_ == "curious") {
            // Solid EMO rounded squares + 3 alert ticks above right corner
            FillRoundRect(lx, ey - 1, ew, eh + 2, 9, true);
            FillRoundRect(rx, ey - 1, ew, eh + 2, 9, true);
            DrawEmoteTicks(rx + ew - 2, ey - 2);
        }
        else if (current_mood_ == "focus") {
            // Determined narrowed EMO visor eyes for offline Pomodoro timer
            FillRoundRect(lx, ey + 6, ew, 18, 6, true);
            FillRoundRect(rx, ey + 6, ew, 18, 6, true);
        }
        else if (current_mood_ == "sad") {
            // Inner-slanted sad EMO blocks
            FillRoundRect(lx, ey + 4, ew, eh - 4, 8, true);
            FillRect(lx, ey, 16, 8, false);
            FillRoundRect(rx, ey + 4, ew, eh - 4, 8, true);
            FillRect(rx + 16, ey, 16, 8, false);
        }
        else if (current_mood_ == "wink") {
            // Left EMO block open, right eye happy squint
            FillRoundRect(lx, ey, ew, eh, 9, true);
            FillRoundRect(rx, ey + 12, ew, 7, 3, true);
            DrawEmoteTicks(rx + ew - 2, ey + 8);
        }
        else {
            // Default EMO idle: two solid glowing rounded squares with smooth blink
            int cur_h = eh;
            int cur_y = ey;
            if (blink_step_ == 1 || blink_step_ == 3) {
                cur_h = 12;
                cur_y = ey + 9;
            } else if (blink_step_ == 2) {
                cur_h = 4;
                cur_y = ey + 13;
            }
            FillRoundRect(lx, cur_y, ew, cur_h, (cur_h > 10) ? 9 : 2, true);
            FillRoundRect(rx, cur_y, ew, cur_h, (cur_h > 10) ? 9 : 2, true);
        }

        lv_obj_invalidate(eye_canvas_);
    }

    void OnAnimTick() {
        DisplayLockGuard lock(this);
        anim_frame_++;

        if (current_mood_ == "neutral" || current_mood_ == "thinking" || current_mood_ == "focus") {
            if (blink_step_ > 0) {
                blink_step_ = (blink_step_ + 1) % 4;
            } else if (anim_frame_ % 16 == 0) {
                blink_step_ = 1;
            }
        } else {
            blink_step_ = 0;
        }

        RenderEyes();
    }

protected:
    virtual bool Lock(int timeout_ms = 0) override {
        return lvgl_port_lock(timeout_ms);
    }

    virtual void Unlock() override {
        lvgl_port_unlock();
    }

public:
    PocketEyeDisplay(esp_lcd_panel_io_handle_t panel_io, esp_lcd_panel_handle_t panel,
                     int width, int height, bool mirror_x, bool mirror_y) {
        width_ = width;
        height_ = height;

        lvgl_port_cfg_t port_cfg = ESP_LVGL_PORT_INIT_CONFIG();
        port_cfg.task_priority = 1;
        port_cfg.timer_period_ms = 50;
        lvgl_port_init(&port_cfg);

        const lvgl_port_display_cfg_t disp_cfg = {
            .io_handle = panel_io,
            .panel_handle = panel,
            .control_handle = nullptr,
            .buffer_size = static_cast<uint32_t>(width * height),
            .double_buffer = false,
            .trans_size = 0,
            .hres = static_cast<uint32_t>(width),
            .vres = static_cast<uint32_t>(height),
            .monochrome = true,
            .rotation = {
                .swap_xy = false,
                .mirror_x = mirror_x,
                .mirror_y = mirror_y,
            },
            .flags = {
                .buff_dma = 1,
                .buff_spiram = 0,
                .sw_rotate = 0,
                .full_refresh = 1,
                .direct_mode = 0,
            },
        };
        disp_ = lvgl_port_add_disp(&disp_cfg);

        DisplayLockGuard lock(this);
        lv_obj_t* screen = lv_screen_active();
        lv_obj_set_style_bg_color(screen, lv_color_black(), 0);
        lv_obj_set_style_text_color(screen, lv_color_white(), 0);

        size_t buf_size = 8 + (EYE_AREA_W * EYE_AREA_H) / 8;
        canvas_buf_ = (uint8_t*)heap_caps_calloc(1, buf_size, MALLOC_CAP_DEFAULT);

        eye_canvas_ = lv_canvas_create(screen);
        lv_canvas_set_buffer(eye_canvas_, canvas_buf_, EYE_AREA_W, EYE_AREA_H, LV_COLOR_FORMAT_I1);
        lv_canvas_set_palette(eye_canvas_, 0, lv_color_to_32(lv_color_black(), LV_OPA_COVER));
        lv_canvas_set_palette(eye_canvas_, 1, lv_color_to_32(lv_color_white(), LV_OPA_COVER));
        lv_obj_align(eye_canvas_, LV_ALIGN_TOP_MID, 0, 0);

        // Bottom scrolling footer bar (y = 48..63) for AI replies & status
        footer_label_ = lv_label_create(screen);
        lv_obj_set_width(footer_label_, width);
        lv_obj_align(footer_label_, LV_ALIGN_BOTTOM_LEFT, 0, 0);
        lv_label_set_long_mode(footer_label_, LV_LABEL_LONG_SCROLL_CIRCULAR);
        lv_obj_set_style_text_align(footer_label_, LV_TEXT_ALIGN_LEFT, 0);
        lv_label_set_text(footer_label_, "Ready");

        RenderEyes();

        esp_timer_create_args_t anim_args = {
            .callback = [](void* arg) {
                static_cast<PocketEyeDisplay*>(arg)->OnAnimTick();
            },
            .arg = this,
            .dispatch_method = ESP_TIMER_TASK,
            .name = "eye_anim_timer",
            .skip_unhandled_events = true,
        };
        ESP_ERROR_CHECK(esp_timer_create(&anim_args, &anim_timer_));
        ESP_ERROR_CHECK(esp_timer_start_periodic(anim_timer_, 250000));
    }

    void SetEyeGaze(int dx, int dy) {
        DisplayLockGuard lock(this);
        eye_offset_x_ = dx;
        eye_offset_y_ = dy;
        RenderEyes();
    }

   virtual bool SetEmotion(const char* emotion) override {
        DisplayLockGuard lock(this);
        if (!emotion) return false;
        current_mood_ = emotion;
        if (current_mood_ != "thinking" && current_mood_ != "curious") {
            eye_offset_x_ = 0;
            eye_offset_y_ = 0;
        }
        RenderEyes();
        return true;
    }

    virtual void SetStatus(const char* status) override {
        DisplayLockGuard lock(this);
        if (footer_label_ && status) {
            lv_label_set_text(footer_label_, status);
        }
    }

    virtual void SetChatMessage(const char* role, const char* content) override {
        DisplayLockGuard lock(this);
        if (!footer_label_ || !content) return;

        std::string clean_text(content);
        for (char& c : clean_text) {
            if (c == '\n' || c == '\r') c = ' ';
        }

        if (strcmp(role, "assistant") == 0) {
            current_mood_ = "happy";  // Smiling EMO arches while AI reply scrolls in footer
            eye_offset_x_ = 0;
            eye_offset_y_ = 0;
            RenderEyes();
            lv_label_set_text(footer_label_, clean_text.c_str());
        } else if (strcmp(role, "user") == 0) {
            std::string user_msg = "> " + clean_text;
            lv_label_set_text(footer_label_, user_msg.c_str());
        } else {
            lv_label_set_text(footer_label_, clean_text.c_str());
        }
    }
};

// ============================================================================
// 2. Boosted + Sound-Aware Duplex Codec (1.8x Audio Gain + Offline Clap Tap)
// ============================================================================
class BoostedSoundAwareCodec : public NoAudioCodecDuplex {
private:
    volatile int64_t* last_sound_spike_us_ = nullptr;
    int64_t last_trigger_us_ = 0;

public:
    BoostedSoundAwareCodec(int input_sample_rate, int output_sample_rate,
                           gpio_num_t bclk, gpio_num_t ws, gpio_num_t dout, gpio_num_t din,
                           volatile int64_t* spike_timestamp_ptr)
        : NoAudioCodecDuplex(input_sample_rate, output_sample_rate, bclk, ws, dout, din),
          last_sound_spike_us_(spike_timestamp_ptr) {}

    // Boost outgoing PCM audio cleanly with saturation clamp
    virtual int Write(const int16_t* data, int samples) override {
        if (!data || samples <= 0) return 0;
        std::vector<int16_t> boosted(samples);
        for (int i = 0; i < samples; i++) {
            int32_t s = static_cast<int32_t>(data[i] * PCM_VOLUME_BOOST_FACTOR);
            if (s > 32767) s = 32767;
            else if (s < -32768) s = -32768;
            boosted[i] = static_cast<int16_t>(s);
        }
        return NoAudioCodecDuplex::Write(boosted.data(), samples);
    }

    // Monitor INMP441 RMS level while idle for offline clap/snap reaction
    virtual int Read(int16_t* dest, int samples) override {
        int read_samples = NoAudioCodecDuplex::Read(dest, samples);
        if (read_samples > 0 && last_sound_spike_us_ != nullptr) {
            auto& app = Application::GetInstance();
            if (app.GetDeviceState() == kDeviceStateIdle) {
                uint64_t sum_sq = 0;
                for (int i = 0; i < read_samples; i += 4) {
                    int32_t s = dest[i];
                    sum_sq += (uint64_t)(s * s);
                }
                int count = (read_samples + 3) / 4;
                uint32_t rms = (count > 0) ? (uint32_t)std::sqrt((double)sum_sq / count) : 0;

                int64_t now = esp_timer_get_time();
                if (rms > SOUND_SPIKE_RMS_THRESHOLD && (now - last_trigger_us_) > 3000000) {
                    last_trigger_us_ = now;
                    *last_sound_spike_us_ = now;
                }
            }
        }
        return read_samples;
    }
};

// ============================================================================
// 3. Main Board Implementation
// ============================================================================
class MyC3PocketBoard : public WifiBoard {
private:
    i2c_master_bus_handle_t display_i2c_bus_ = nullptr;
    esp_lcd_panel_io_handle_t panel_io_ = nullptr;
    esp_lcd_panel_handle_t panel_ = nullptr;
    PocketEyeDisplay* display_ = nullptr;
    Button boot_button_;

    esp_timer_handle_t idle_timer_ = nullptr;
    int64_t last_activity_us_ = 0;
    int64_t press_start_us_ = 0;
    volatile int64_t last_sound_spike_us_ = 0;
    int64_t handled_sound_spike_us_ = 0;
    int idle_stage_ = 0;
    bool morning_greeted_ = false;
    bool night_mode_active_ = false;

    // Offline 25-minute Pomodoro Focus Timer state (toggled by Double-Click)
    bool pomodoro_active_ = false;
    int pomodoro_remaining_sec_ = 0;

    void InitializeDisplayI2c() {
        i2c_master_bus_config_t bus_config = {};
        bus_config.i2c_port = I2C_NUM_0;
        bus_config.sda_io_num = DISPLAY_SDA_PIN;
        bus_config.scl_io_num = DISPLAY_SCL_PIN;
        bus_config.clk_source = I2C_CLK_SRC_DEFAULT;
        bus_config.glitch_ignore_cnt = 7;
        bus_config.flags.enable_internal_pullup = 1;
        ESP_ERROR_CHECK(i2c_new_master_bus(&bus_config, &display_i2c_bus_));
    }

    void InitializeSsd1306Display() {
        esp_lcd_panel_io_i2c_config_t io_config = {};
        io_config.dev_addr = DISPLAY_I2C_ADDR;
        io_config.control_phase_bytes = 1;
        io_config.dc_bit_offset = 6;
        io_config.lcd_cmd_bits = 8;
        io_config.lcd_param_bits = 8;
        io_config.scl_speed_hz = 400 * 1000;
        ESP_ERROR_CHECK(esp_lcd_new_panel_io_i2c(display_i2c_bus_, &io_config, &panel_io_));

        esp_lcd_panel_dev_config_t panel_config = {};
        panel_config.reset_gpio_num = GPIO_NUM_NC;
        panel_config.bits_per_pixel = 1;
        ESP_ERROR_CHECK(esp_lcd_new_panel_ssd1306(panel_io_, &panel_config, &panel_));
        ESP_ERROR_CHECK(esp_lcd_panel_reset(panel_));
        ESP_ERROR_CHECK(esp_lcd_panel_init(panel_));
        ESP_ERROR_CHECK(esp_lcd_panel_disp_on_off(panel_, true));

        display_ = new PocketEyeDisplay(panel_io_, panel_, DISPLAY_WIDTH, DISPLAY_HEIGHT, true, true);
    }

    void SetOledContrast(uint8_t contrast) {
        if (panel_io_) {
            esp_lcd_panel_io_tx_param(panel_io_, 0x81, &contrast, 1);
        }
    }

    void ResetIdleTimer() {
        last_activity_us_ = esp_timer_get_time();
        if (idle_stage_ >= 3 && !night_mode_active_) {
            SetOledContrast(0xCF);
        }
        idle_stage_ = 0;
    }

    void UpdateRelationshipMemory(bool on_boot) {
        nvs_handle_t nvs;
        if (nvs_open("companion", NVS_READWRITE, &nvs) != ESP_OK) return;

        int64_t now = (int64_t)time(nullptr);
        int64_t last_seen = 0;
        nvs_get_i64(nvs, "last_seen", &last_seen);

        if (on_boot && last_seen > 1700000000 && now > last_seen && display_) {
            int64_t diff_hrs = (now - last_seen) / 3600;
            if (diff_hrs >= 24) {
                display_->SetEmotion("sad");
                display_->SetStatus("Missed you! Where were you?");
            } else if (diff_hrs >= 3) {
                display_->SetEmotion("loving");
                display_->SetStatus("Welcome back!");
            }
        }

        if (now > 1700000000) {
            nvs_set_i64(nvs, "last_seen", now);
            nvs_commit(nvs);
        }
        nvs_close(nvs);
    }

    void InitializeButtons() {
        // Hold button -> Push-to-Talk listening
        boot_button_.OnPressDown([this]() {
            ResetIdleTimer();
            press_start_us_ = esp_timer_get_time();
            auto& app = Application::GetInstance();

            if (app.GetDeviceState() == kDeviceStateStarting) {
                EnterWifiConfigMode();
                return;
            }
            if (display_) {
                display_->SetEyeGaze(6, -3);
                display_->SetEmotion("surprised");
                display_->SetStatus("Listening...");
            }
            app.StartListening();
        });

        // Release button -> Send audio (ignores <150ms short taps)
        boot_button_.OnPressUp([this]() {
            ResetIdleTimer();
            auto& app = Application::GetInstance();
            int64_t held_ms = (esp_timer_get_time() - press_start_us_) / 1000;

            if (app.GetDeviceState() == kDeviceStateListening) {
                if (held_ms < 150) {
                    app.AbortSpeaking(kAbortReasonNone);
                    if (display_) {
                        display_->SetEyeGaze(0, 0);
                        display_->SetEmotion(pomodoro_active_ ? "focus" : "happy");
                        display_->SetStatus(pomodoro_active_ ? "Focus active..." : "Hold to talk | 2x Focus");
                    }
                } else {
                    if (display_) {
                        display_->SetEyeGaze(0, 0);
                        display_->SetEmotion("thinking");
                        display_->SetStatus("Thinking...");
                    }
                    app.StopListening();
                    UpdateRelationshipMemory(false);
                }
            }
        });

        // Double-click button -> Toggle Offline 25-Min Pomodoro Focus Timer
        boot_button_.OnDoubleClick([this]() {
            ResetIdleTimer();
            pomodoro_active_ = !pomodoro_active_;
            if (pomodoro_active_) {
                pomodoro_remaining_sec_ = 25 * 60;
                if (display_) {
                    display_->SetEmotion("focus");
                    display_->SetStatus("Focus 25:00 started!");
                }
            } else {
                pomodoro_remaining_sec_ = 0;
                if (display_) {
                    display_->SetEmotion("happy");
                    display_->SetStatus("Focus stopped.");
                }
            }
        });
    }

    void OnIdleTick() {
        auto& app = Application::GetInstance();
        auto state = app.GetDeviceState();

        if (state != kDeviceStateIdle) {
            if (state == kDeviceStateWifiConfiguring && display_) {
                display_->SetEmotion("curious");
                display_->SetEyeGaze(0, -3);
                display_->SetStatus("Wi-Fi: Join Xiaozhi -> 192.168.4.1");
            } else if (state == kDeviceStateSpeaking && display_) {
                display_->SetEmotion("happy");
            }
            ResetIdleTimer();
            return;
        }

        // Offline Pomodoro Focus Timer countdown (keeps device awake while focusing)
        if (pomodoro_active_) {
            ResetIdleTimer();
            if (pomodoro_remaining_sec_ > 0) {
                pomodoro_remaining_sec_--;
                if (display_) {
                    char buf[32];
                    snprintf(buf, sizeof(buf), "Focus %02d:%02d (2x stop)",
                             pomodoro_remaining_sec_ / 60, pomodoro_remaining_sec_ % 60);
                    display_->SetEmotion("focus");
                    display_->SetStatus(buf);
                }
            } else {
                pomodoro_active_ = false;
                if (display_) {
                    display_->SetEmotion("loving");
                    display_->SetStatus("Focus complete! Take 5m break");
                }
            }
            return;
        }

        // Offline sound spike reaction
        if (last_sound_spike_us_ != handled_sound_spike_us_) {
            handled_sound_spike_us_ = last_sound_spike_us_;
            ResetIdleTimer();
            if (display_) {
                display_->SetEmotion("surprised");
                display_->SetStatus("!? Heard something...");
            }
            return;
        }

        // Configure IST timezone
        setenv("TZ", "IST-5:30", 1);
        tzset();
        time_t now = time(nullptr);
        struct tm t;
        localtime_r(&now, &t);
        bool valid_clock = (t.tm_year + 1900) >= 2025;

        int64_t idle_sec = (esp_timer_get_time() - last_activity_us_) / 1000000;

        // 5 min+: Deep sleep (wakes on GPIO 1 low press)
        if (idle_sec >= IDLE_DEEP_SLEEP_SEC) {
            ESP_LOGI(TAG, "Idle > 5m, entering deep sleep...");
            if (display_) {
                display_->SetStatus("Goodnight... press btn");
                vTaskDelay(pdMS_TO_TICKS(500));
            }
            esp_lcd_panel_disp_on_off(panel_, false);
            gpio_wakeup_enable(BOOT_BUTTON_PIN, GPIO_INTR_LOW_LEVEL);
            esp_sleep_enable_gpio_wakeup();
            esp_deep_sleep_start();
            return;
        }

        // 2 min+: Light sleep with curved eyelids + animated Zzz + dim OLED
        if (idle_sec >= IDLE_SLEEP_SEC) {
            if (idle_stage_ < 3) {
                idle_stage_ = 3;
                SetOledContrast(0x10);
                if (display_) {
                    display_->SetEmotion("sleeping");
                    display_->SetStatus("Zzz...");
                }
            }
            return;
        }

        // 1 min+: Yawning face (sleepy eyes + open oval mouth)
        if (idle_sec >= IDLE_YAWN_SEC) {
            if (idle_stage_ < 2) {
                idle_stage_ = 2;
                if (display_) {
                    display_->SetEmotion("yawning");
                    display_->SetStatus("*yawn*");
                }
            }
            return;
        }

        // Time-aware behaviors (Night quiet mode & Morning greeting)
        if (valid_clock) {
            if (t.tm_hour >= 23 || t.tm_hour < 6) {
                if (!night_mode_active_) {
                    night_mode_active_ = true;
                    SetOledContrast(0x08);
                    GetAudioCodec()->SetOutputVolume(30);
                }
                if (idle_sec < IDLE_LOOK_AROUND_SEC && display_) {
                    display_->SetEmotion("sleeping");
                    display_->SetStatus("Quiet night mode...");
                }
                return;
            } else if (night_mode_active_) {
                night_mode_active_ = false;
                SetOledContrast(0xCF);
                GetAudioCodec()->SetOutputVolume(100);
            }

            if (t.tm_hour >= 6 && t.tm_hour < 10 && !morning_greeted_ && display_) {
                morning_greeted_ = true;
                display_->SetEmotion("happy");
                display_->SetStatus("Good morning!");
                return;
            }
        }

        // 30s - 59s: Physically shift EMO blocks left, right, upper-right, center
        if (idle_sec >= IDLE_LOOK_AROUND_SEC) {
            idle_stage_ = 1;
            if (idle_sec % 3 == 0 && display_) {
                const int dx[] = {-8, 8, 6, 0};
                const int dy[] = {0, 0, -3, 0};
                int step = (idle_sec / 3) % 4;
                display_->SetEmotion("neutral");
                display_->SetEyeGaze(dx[step], dy[step]);
                display_->SetStatus("Looking around...");
            }
            return;
        }

        // 10s - 29s: Occasional silent random thoughts
        if (idle_sec >= 10 && (idle_sec % 12 == 0) && display_) {
            const char* thoughts[] = {
                "*thinking about code*",
                "*01101000 01101001*",
                "*all systems cozy*",
                "*2x click for focus*"
            };
            const char* moods[] = {"thinking", "wink", "happy", "curious"};
            uint32_t idx = esp_random() % 4;
            display_->SetEyeGaze(0, 0);
            display_->SetEmotion(moods[idx]);
            display_->SetStatus(thoughts[idx]);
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

public:
    MyC3PocketBoard() : boot_button_(BOOT_BUTTON_PIN) {
        InitializeDisplayI2c();
        InitializeSsd1306Display();
        GetAudioCodec()->SetOutputVolume(100);  // Force max firmware volume on boot
        UpdateRelationshipMemory(true);
        InitializeButtons();
        InitializeIdleTimer();
    }

    virtual AudioCodec* GetAudioCodec() override {
        static BoostedSoundAwareCodec audio_codec(
            AUDIO_INPUT_SAMPLE_RATE,
            AUDIO_OUTPUT_SAMPLE_RATE,
            AUDIO_I2S_BCLK_PIN,
            AUDIO_I2S_WS_PIN,
            AUDIO_I2S_DOUT_PIN,
            AUDIO_I2S_DIN_PIN,
            &last_sound_spike_us_
        );
        return &audio_codec;
    }

    virtual Display* GetDisplay() override {
        return display_;
    }
};

DECLARE_BOARD(MyC3PocketBoard);
