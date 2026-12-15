#include "wifi_board.h"
#include "codecs/no_audio_codec.h"
#include "display/oled_display.h"
#include "system_reset.h"
#include "application.h"
#include "button.h"
#include "config.h"

#include <esp_log.h>
#include <esp_timer.h>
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
    FACE_COOL
};

class CompanionOledDisplay : public OledDisplay {
public:
    CompanionOledDisplay(esp_lcd_panel_io_handle_t panel_io, esp_lcd_panel_handle_t panel,
                         int width, int height, bool mirror_x, bool mirror_y)
        : OledDisplay(panel_io, panel, width, height, mirror_x, mirror_y) {
        SetupFaceCanvas();
    }

    void SetEmotion(const char* emotion) override {
        if (!emotion) return;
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
    }

    void SetIdleFace(CompanionFace f) { idle_face_ = f; }

    void TickAnimation() {
        if (!canvas_) return;
        DisplayLockGuard lock(this);

        auto state = Application::GetInstance().GetDeviceState();
        CompanionFace active = FACE_NEUTRAL;

        if (state == kDeviceStateListening) {
            active = FACE_LISTENING;
        } else if (state == kDeviceStateThinking) {
            active = FACE_THINKING;
        } else if (state == kDeviceStateSpeaking) {
            active = server_face_;
        } else {
            active = idle_face_;
        }

        RenderFace(active, (uint32_t)(esp_timer_get_time() / 1000ULL));
    }

private:
    lv_obj_t* canvas_ = nullptr;
    uint8_t cbuf_[LV_CANVAS_BUF_SIZE(128, 64, 1, 1)];
    CompanionFace server_face_ = FACE_NEUTRAL;
    CompanionFace idle_face_ = FACE_NEUTRAL;

    void SetupFaceCanvas() {
        DisplayLockGuard lock(this);
        lv_obj_t* scr = lv_screen_active();
        lv_obj_clean(scr);
        canvas_ = lv_canvas_create(scr);
        lv_canvas_set_buffer(canvas_, cbuf_, 128, 64, LV_COLOR_FORMAT_I1);
        lv_canvas_set_palette(canvas_, 0, lv_color_black());
        lv_canvas_set_palette(canvas_, 1, lv_color_white());
        lv_obj_align(canvas_, LV_ALIGN_CENTER, 0, 0);
    }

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

    void RenderFace(CompanionFace face, uint32_t t_ms) {
        lv_canvas_fill_bg(canvas_, lv_color_black(), LV_OPA_COVER);

        int lx = 42, rx = 86;
        int ly = 32, ry = 32;
        int ew = 26, eh = 28;
        int rad = 7;

        if (face == FACE_NEUTRAL) {
            int gaze = (t_ms / 1100) % 3;
            if (gaze == 1) { lx -= 4; rx -= 4; }
            if (gaze == 2) { lx += 4; rx += 4; }
            if ((t_ms % 2400) < 120) eh = 3;
        } else if (face == FACE_LISTENING) {
            lx += 8; rx += 8;   // Upper-right attentive gaze
            ly -= 7; ry -= 7;
            eh = 30;
        } else if (face == FACE_HAPPY) {
            int bounce = ((t_ms / 180) % 2 == 0) ? -2 : 1;
            ly += bounce; ry += bounce;
        } else if (face == FACE_SURPRISED) {
            ew = 30; eh = 34; rad = 10;
        } else if (face == FACE
