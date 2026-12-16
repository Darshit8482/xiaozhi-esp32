#include "wifi_board.h"
#include "codecs/no_audio_codec.h"
#include "display/oled_display.h"
#include "system_reset.h"
#include "application.h"
#include "button.h"
#include "config.h"

#include <esp_log.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <driver/i2c_master.h>
#include <esp_lcd_panel_io.h>
#include <esp_lcd_panel_ops.h>
#include <esp_lcd_panel_vendor.h>
#include <lvgl.h>
#include <cstring>
#include <cmath>

#define TAG "MyC3Pocket"

enum CompanionFace {
    FACE_NEUTRAL = 0,
    FACE_LISTENING,
    FACE_LOVING,
    FACE_HAPPY,
    FACE_ANGRY,
    FACE_SAD,
    FACE_SURPRISED,
    FACE_THINKING,
    FACE_SLEEPY,
    FACE_CONFUSED,
    FACE_WINK,
    FACE_COOL,
    FACE_SASSY,
    FACE_YAWNING,
    FACE_DEEPSLEEP
};

class CompanionOledDisplay : public OledDisplay {
public:
    CompanionOledDisplay(esp_lcd_panel_io_handle_t panel_io, esp_lcd_panel_handle_t panel,
                         int width, int height, bool mirror_x, bool mirror_y)
        : OledDisplay(panel_io, panel, width, height, mirror_x, mirror_y) {
        SetupFaceCanvas();
    }

    bool SetEmotion(const char* emotion) override {
        if (!emotion) return false;
        if (strcmp(emotion, "loving") == 0 || strcmp(emotion, "embarrassed") == 0) {
            server_face_ = FACE_LOVING;
        } else if (strcmp(emotion, "happy") == 0 || strcmp(emotion, "laughing") == 0) {
            server_face_ = FACE_HAPPY;
        } else if (strcmp(emotion, "angry") == 0) {
            server_face_ = FACE_ANGRY;
        } else if (strcmp(emotion, "sad") == 0 || strcmp(emotion, "crying") == 0) {
            server_face_ = FACE_SAD;
        } else if (strcmp(emotion, "surprised") == 0 || strcmp(emotion, "shocked") == 0) {
            server_face_ = FACE_SURPRISED;
        } else if (strcmp(emotion, "thinking") == 0) {
            server_face_ = FACE_THINKING;
        } else if (strcmp(emotion, "sleepy") == 0) {
            server_face_ = FACE_SLEEPY;
        } else if (strcmp(emotion, "confused") == 0) {
            server_face_ = FACE_CONFUSED;
        } else if (strcmp(emotion, "wink") == 0) {
            server_face_ = FACE_WINK;
        } else if (strcmp(emotion, "cool") == 0) {
            server_face_ = FACE_COOL;
        } else {
            server_face_ = FACE_NEUTRAL;
        }
        return true;
    }

    // Subtitle footer — called by the firmware whenever the AI speaks.
    void SetChatMessage(const char* role, const char* content) override {
        if (!footer_) return;
        DisplayLockGuard lock(this);
        if (!content || content[0] == '\0') {
            lv_label_set_text(footer_, "");
            return;
        }
        lv_label_set_text(footer_, content);
    }

    void SetIdleFace(CompanionFace f) { idle_face_ = f; }

    void TickAnimation() {
        if (!canvas_) return;

        auto state = Application::GetInstance().GetDeviceState();

        // Boot / Wi-Fi / OTA: hide face + footer, let native text UI show.
        if (state == kDeviceStateStarting ||
            state == kDeviceStateWifiConfiguring ||
            state == kDeviceStateUpgrading) {
            if (!canvas_hidden_) {
                DisplayLockGuard lock(this);
                lv_obj_add_flag(canvas_, LV_OBJ_FLAG_HIDDEN);
                if (footer_) lv_obj_add_flag(footer_, LV_OBJ_FLAG_HIDDEN);
                canvas_hidden_ = true;
            }
            return;
        }

        DisplayLockGuard lock(this);
        if (canvas_hidden_) {
            lv_obj_clear_flag(canvas_, LV_OBJ_FLAG_HIDDEN);
            lv_obj_move_foreground(canvas_);
            if (footer_) {
                lv_obj_clear_flag(footer_, LV_OBJ_FLAG_HIDDEN);
                lv_obj_move_foreground(footer_);
            }
            canvas_hidden_ = false;
        }

        CompanionFace active = FACE_NEUTRAL;
        if (state == kDeviceStateListening) {
            active = FACE_LISTENING;
        } else if (state == kDeviceStateSpeaking) {
            active = server_face_;
        } else {
            active = idle_face_;
        }

        RenderFace(active, state, (uint32_t)(esp_timer_get_time() / 1000ULL));
    }

private:
    lv_obj_t* canvas_ = nullptr;
    lv_obj_t* footer_ = nullptr;
    bool canvas_hidden_ = true;
    uint8_t cbuf_[LV_CANVAS_BUF_SIZE(FACE_CANVAS_W, FACE_CANVAS_H, 1, 1)];
    CompanionFace server_face_ = FACE_NEUTRAL;
    CompanionFace idle_face_ = FACE_NEUTRAL;

    // ---------- Canvas + footer setup ----------

    void SetupFaceCanvas() {
        DisplayLockGuard lock(this);
        lv_obj_t* scr = lv_screen_active();

        canvas_ = lv_canvas_create(scr);
        lv_canvas_set_buffer(canvas_, cbuf_, FACE_CANVAS_W, FACE_CANVAS_H,
                             LV_COLOR_FORMAT_I1);
        lv_canvas_set_palette(canvas_, 0, lv_color_to_32(lv_color_black(), LV_OPA_COVER));
        lv_canvas_set_palette(canvas_, 1, lv_color_to_32(lv_color_white(), LV_OPA_COVER));
        lv_obj_set_pos(canvas_, 0, 0);
        lv_obj_add_flag(canvas_, LV_OBJ_FLAG_HIDDEN);

        // Scrolling subtitle footer (bottom 12 px, outside the canvas).
        footer_ = lv_label_create(scr);
        lv_obj_set_size(footer_, 124, FOOTER_H);
        lv_obj_set_pos(footer_, 2, FOOTER_Y);
        lv_label_set_long_mode(footer_, LV_LABEL_LONG_SCROLL_CIRCULAR);
        lv_obj_set_style_text_color(footer_, lv_color_white(), 0);
        lv_obj_set_style_text_font(footer_, &lv_font_montserrat_10, 0);
        lv_obj_set_style_text_align(footer_, LV_TEXT_ALIGN_LEFT, 0);
        lv_obj_set_style_bg_opa(footer_, LV_OPA_TRANSP, 0);
        lv_label_set_text(footer_, "");
        lv_obj_add_flag(footer_, LV_OBJ_FLAG_HIDDEN);

        canvas_hidden_ = true;
    }

    // ---------- Drawing helpers ----------

    void FillRect(int x, int y, int w, int h, int rad, uint8_t col) {
        lv_layer_t layer;
        lv_canvas_init_layer(canvas_, &layer);
        lv_draw_rect_dsc_t dsc;
        lv_draw_rect_dsc_init(&dsc);
        dsc.bg_color = (col == 1) ? lv_color_white() : lv_color_black();
        dsc.bg_opa = LV_OPA_COVER;
        dsc.radius = rad;
        lv_area_t area = {x, y, x + w - 1, y + h - 1};
        lv_draw_rect(&layer, &dsc, &area);
        lv_canvas_finish_layer(canvas_, &layer);
    }

    void DrawLine(int x1, int y1, int x2, int y2, int width, uint8_t col) {
        lv_layer_t layer;
        lv_canvas_init_layer(canvas_, &layer);
        lv_draw_line_dsc_t dsc;
        lv_draw_line_dsc_init(&dsc);
        dsc.color = (col == 1) ? lv_color_white() : lv_color_black();
        dsc.width = width;
        dsc.p1.x = x1; dsc.p1.y = y1;
        dsc.p2.x = x2; dsc.p2.y = y2;
        lv_draw_line(&layer, &dsc);
        lv_canvas_finish_layer(canvas_, &layer);
    }

    void DrawHappyArc(int cx, int cy) {
        FillRect(cx - 13, cy - 8, 26, 16, 13, 1);
        FillRect(cx - 10, cy - 4, 20, 14, 10, 0);
        FillRect(cx - 14, cy + 2, 28, 12, 0, 0);
    }

    // ---------- Speaking mouth (drawn in canvas zone y=43..51) ----------

    void DrawSpeakingMouth(uint32_t t_ms) {
        // 6-frame open/close cycle (~25 ms per frame at 250 ms tick -> ~1.5 s cycle)
        int phase = (int)((t_ms / 180) % 6);
        int heights[6] = {2, 5, 8, 9, 8, 5};
        int h = heights[phase];
        int w = 26;
        int x = (FACE_CANVAS_W - w) / 2;
        int y = 44 + (8 - h) / 2;   // center inside 43..51
        FillRect(x, y, w, h, h / 2, 1);
        // Inner dark slit so it reads as an open mouth, not a blob
        if (h >= 5) {
            FillRect(x + 3, y + 1, w - 6, h - 2, (h - 2) / 2, 0);
        }
    }

    void DrawListeningMouth() {
        // Small round "O"
        FillRect(56, 45, 16, 7, 3, 1);
        FillRect(59, 47, 10, 3, 1, 0);
    }

    void DrawIdleMouth() {
        // Flat line
        FillRect(56, 48, 16, 2, 1, 1);
    }

    // ---------- Face renderer ----------

    void RenderFace(CompanionFace face, DeviceState state, uint32_t t_ms) {
        lv_canvas_fill_bg(canvas_, lv_color_black(), LV_OPA_COVER);

        int lx = 42, rx = 86;
        int ly = 26, ry = 26;      // eyes now sit in 0..42 zone
        int ew = 26, eh = 28;
        int rad = 7;

        if (face == FACE_NEUTRAL) {
            int gaze = (t_ms / 1100) % 3;
            if (gaze == 1) { lx -= 4; rx -= 4; }
            if (gaze == 2) { lx += 4; rx += 4; }
            if ((t_ms % 2400) < 260) eh = 3;
        } else if (face == FACE_LISTENING) {
            lx += 8; rx += 8;
            ly -= 7; ry -= 7;
            eh = 30;
        } else if (face == FACE_HAPPY) {
            int bounce = ((t_ms / 250) % 2 == 0) ? -2 : 1;
            ly += bounce; ry += bounce;
        } else if (face == FACE_SURPRISED) {
            ew = 30; eh = 34; rad = 10;
        } else if (face == FACE_THINKING) {
            int scan = (int)(sinf(t_ms / 300.0f) * 7.0f);
            lx += scan; rx += scan;
            ly -= 6; ry -= 6;
            ew = 22; eh = 22;
        } else if (face == FACE_SASSY) {
            lx -= 4; rx += 4;
            ly -= 4; ry -= 4;
            eh = 18; ew = 24;
        } else if (face == FACE_YAWNING) {
            ly += 4; ry += 4;
            eh = 10; ew = 26;
        } else if (face == FACE_DEEPSLEEP) {
            eh = 3; ew = 26;
            ly += 8; ry += 8;
        }

        // ---- Eyes ----
        if (face == FACE_LOVING || face == FACE_HAPPY) {
            DrawHappyArc(lx, ly);
            DrawHappyArc(rx, ry);
            if (face == FACE_LOVING) {
                for (int i = 0; i < 3; i++) {
                    int bxL = (lx - 16) + i * 5;
                    DrawLine(bxL, ly + 8, bxL - 3, ly + 15, 2, 1);
                    int bxR = (rx + 6) + i * 5;
                    DrawLine(bxR, ry + 8, bxR + 3, ry + 15, 2, 1);
                }
            }
        } else if (face == FACE_SLEEPY) {
            FillRect(lx - 13, ly + 2, 26, 3, 0, 1);
            FillRect(rx - 13, ry + 2, 26, 3, 0, 1);
            int d = (t_ms / 260) % 6;
            DrawLine(110, 10 - d, 118, 10 - d, 2, 1);
            DrawLine(118, 10 - d, 110, 18 - d, 2, 1);
            DrawLine(110, 18 - d, 118, 18 - d, 2, 1);
        } else if (face == FACE_WINK) {
            FillRect(lx - ew / 2, ly - eh / 2, ew, eh, rad, 1);
            DrawHappyArc(rx, ry + 2);
        } else if (face == FACE_CONFUSED) {
            FillRect(lx - 14, ly - 16, 28, 32, 8, 1);
            FillRect(rx - 12, ry - 6, 24, 14, 4, 1);
        } else if (face == FACE_COOL) {
            FillRect(22, ly - 12, 84, 4, 0, 1);
            FillRect(lx - 15, ly - 10, 30, 18, 4, 1);
            FillRect(rx - 15, ry - 10, 30, 18, 4, 1);
        } else {
            FillRect(lx - ew / 2, ly - eh / 2, ew, eh, rad, 1);
            FillRect(rx - ew / 2, ry - eh / 2, ew, eh, rad, 1);

            if (face == FACE_ANGRY) {
                for (int i = 0; i < 12; i++) {
                    FillRect(lx - 15 + i * 2, ly - 16, 30 - i * 2, 2, 0, 0);
                    FillRect(rx - 15, ry - 16, 30 - i * 2, 2, 0, 0);
                }
            } else if (face == FACE_SAD) {
                for (int i = 0; i < 11; i++) {
                    FillRect(lx - 15, ly - 16, 30 - i * 2, 2, 0, 0);
                    FillRect(rx - 15 + i * 2, ry - 16, 30 - i * 2, 2, 0, 0);
                }
                int tearY = ry + 16 + ((t_ms / 140) % 8);
                FillRect(rx + 6, tearY, 4, 5, 2, 1);
            } else if (face == FACE_SASSY) {
                FillRect(lx - 14, ly - 16, 28, 3, 1, 1);
                FillRect(rx - 14, ry - 12, 28, 2, 1, 1);
            }
        }

        // ---- Mouth (state-driven, overrides idle face mouth) ----
        if (state == kDeviceStateSpeaking) {
            DrawSpeakingMouth(t_ms);
        } else if (state == kDeviceStateListening) {
            DrawListeningMouth();
        } else if (face == FACE_YAWNING) {
            int open = (t_ms / 220) % 4;
            int mh = (open == 3) ? 10 : 4 + open * 2;
            FillRect(56, 44, 16, mh, mh / 2, 1);
        } else if (face == FACE_DEEPSLEEP) {
            FillRect(58, 48, 12, 2, 1, 1);
            int zoff = (t_ms / 400) % 6;
            DrawLine(102, 10 + zoff, 112, 10 + zoff, 2, 1);
            DrawLine(112, 10 + zoff, 102, 18 + zoff, 2, 1);
            DrawLine(102, 18 + zoff, 112, 18 + zoff, 2, 1);
        } else if (face == FACE_SASSY) {
            FillRect(56, 48, 16, 2, 1, 1);
            FillRect(70, 46, 4, 4, 2, 1);
        } else {
            DrawIdleMouth();
        }

        lv_obj_invalidate(canvas_);
    }
};

class MyC3PocketBoard : public WifiBoard {
private:
    i2c_master_bus_handle_t display_i2c_bus_;
    esp_lcd_panel_io_handle_t panel_io_ = nullptr;
    esp_lcd_panel_handle_t panel_ = nullptr;
    CompanionOledDisplay* display_ = nullptr;
    Button boot_button_;
    uint32_t anim_tick_ = 0;

    void InitializeDisplayI2c() {
        i2c_master_bus_config_t bus_config = {};
        bus_config.i2c_port = (i2c_port_t)0;
        bus_config.sda_io_num = DISPLAY_SDA_PIN;
        bus_config.scl_io_num = DISPLAY_SCL_PIN;
        bus_config.clk_source = I2C_CLK_SRC_DEFAULT;
        bus_config.glitch_ignore_cnt = 7;
        bus_config.flags.enable_internal_pullup = 1;
        ESP_ERROR_CHECK(i2c_new_master_bus(&bus_config, &display_i2c_bus_));
    }

    void InitializeSsd1306Display() {
        esp_lcd_panel_io_i2c_config_t io_config = {};
        io_config.dev_addr = 0x3C;
        io_config.scl_speed_hz = 400 * 1000;
        io_config.control_phase_bytes = 1;
        io_config.dc_bit_offset = 6;
        io_config.lcd_cmd_bits = 8;
        io_config.lcd_param_bits = 8;
        ESP_ERROR_CHECK(esp_lcd_new_panel_io_i2c(display_i2c_bus_, &io_config, &panel_io_));

        esp_lcd_panel_dev_config_t panel_config = {};
        panel_config.reset_gpio_num = GPIO_NUM_NC;
        panel_config.bits_per_pixel = 1;
        ESP_ERROR_CHECK(esp_lcd_new_panel_ssd1306(panel_io_, &panel_config, &panel_));
        ESP_ERROR_CHECK(esp_lcd_panel_reset(panel_));
        ESP_ERROR_CHECK(esp_lcd_panel_init(panel_));
        ESP_ERROR_CHECK(esp_lcd_panel_disp_on_off(panel_, true));

        display_ = new CompanionOledDisplay(panel_io_, panel_, DISPLAY_WIDTH, DISPLAY_HEIGHT,
                                            DISPLAY_MIRROR_X, DISPLAY_MIRROR_Y);
    }

    void InitializeButtons() {
        boot_button_.OnPressDown([this]() {
            auto& app = Application::GetInstance();
            if (app.GetDeviceState() == kDeviceStateStarting) {
                EnterWifiConfigMode();
                return;
            }
            app.StartListening();
        });
        boot_button_.OnPressUp([this]() {
            auto& app = Application::GetInstance();
            if (app.GetDeviceState() == kDeviceStateListening) {
                app.StopListening();
            }
        });
        boot_button_.OnDoubleClick([this]() {
            EnterWifiConfigMode();
        });
        boot_button_.OnLongPress([this]() {
            EnterWifiConfigMode();
        });
    }

    void UpdateIdlePersonality(uint32_t elapsed_ms) {
        uint32_t cycle = IDLE_PHASE_SASSY_MS + IDLE_PHASE_YAWN_MS +
                         IDLE_PHASE_SLEEPY_MS + IDLE_PHASE_DEEPSLEEP_MS;
        uint32_t t = elapsed_ms % cycle;

        CompanionFace face;
        if (t < IDLE_PHASE_SASSY_MS) {
            face = FACE_SASSY;
        } else if (t < IDLE_PHASE_SASSY_MS + IDLE_PHASE_YAWN_MS) {
            face = FACE_YAWNING;
        } else if (t < IDLE_PHASE_SASSY_MS + IDLE_PHASE_YAWN_MS + IDLE_PHASE_SLEEPY_MS) {
            face = FACE_SLEEPY;
        } else {
            face = FACE_DEEPSLEEP;
        }
        display_->SetIdleFace(face);
    }

    static void CompanionAnimTask(void* arg) {
        auto* self = static_cast<MyC3PocketBoard*>(arg);
        uint32_t idle_start_ms = 0;
        bool was_idle = false;

        while (true) {
            self->anim_tick_++;
            auto state = Application::GetInstance().GetDeviceState();
            uint32_t now_ms = (uint32_t)(esp_timer_get_time() / 1000ULL);

            if (state == kDeviceStateIdle) {
                if (!was_idle) {
                    idle_start_ms = now_ms;
                    was_idle = true;
                }
                self->UpdateIdlePersonality(now_ms - idle_start_ms);
            } else {
                was_idle = false;
            }

            self->display_->TickAnimation();
            vTaskDelay(pdMS_TO_TICKS(250));
        }
    }

    void StartCompanionTask() {
        xTaskCreate(CompanionAnimTask, "companion_anim", 4096, this, 1, nullptr);
    }

public:
    MyC3PocketBoard() : boot_button_(BOOT_BUTTON_GPIO) {
        InitializeDisplayI2c();
        InitializeSsd1306Display();
        InitializeButtons();
        StartCompanionTask();
    }

    virtual void StartNetwork() override {
        WifiBoard::StartNetwork();
    }

    virtual AudioCodec* GetAudioCodec() override {
        static NoAudioCodecDuplex audio_codec(
            AUDIO_INPUT_SAMPLE_RATE, AUDIO_OUTPUT_SAMPLE_RATE,
            AUDIO_I2S_GPIO_BCLK, AUDIO_I2S_GPIO_WS, AUDIO_I2S_GPIO_DOUT, AUDIO_I2S_GPIO_DIN);
        return &audio_codec;
    }

    virtual Display* GetDisplay() override { return display_; }
};

DECLARE_BOARD(MyC3PocketBoard);
