#pragma once
#include <lvgl.h>
#include "telemetry/telemetry.h"

// Runtime theme: only the two accent colors change; status colors stay fixed
// so green/amber/red always mean OK/limit/fault.
struct Theme {
    lv_color_t accent, accent2;
    const char* name;
};
extern Theme g_th;
int ui_theme_count();
const char* ui_theme_name(int i);
void ui_theme_set(int i);   // saves to flash and restarts the display

#define C_CYAN  g_th.accent
#define C_MAG   g_th.accent2
#define C_BG    lv_color_hex(0x05070B)
#define C_PANEL lv_color_hex(0x0C121B)
#define C_EDGE  lv_color_hex(0x1B2A3A)
#define C_AMBER lv_color_hex(0xFFB300)
#define C_GREEN lv_color_hex(0x00FF9C)
#define C_RED   lv_color_hex(0xFF1744)
#define C_TEXT  lv_color_hex(0xE6F1FF)
#define C_DIM   lv_color_hex(0x5B6B7F)

// Barlow Condensed (OFL), generated into src/ui/fonts by tools/
LV_FONT_DECLARE(font_speed);    // Bold 176, digits only
LV_FONT_DECLARE(font_val);      // Bold 76,  digits . -
LV_FONT_DECLARE(font_title);    // Bold 64,  A-Z and space
LV_FONT_DECLARE(font_status);   // Bold 30,  ASCII
LV_FONT_DECLARE(font_cap);      // Regular 19, ASCII

static inline lv_obj_t* ui_card(lv_obj_t* p, int x, int y, int w, int h) {
    lv_obj_t* o = lv_obj_create(p);
    lv_obj_remove_style_all(o);
    lv_obj_set_pos(o, x, y);
    lv_obj_set_size(o, w, h);
    lv_obj_set_style_bg_color(o, lv_color_hex(0x0D1117), 0);
    lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(o, 2, 0);
    lv_obj_set_style_border_width(o, 1, 0);
    lv_obj_set_style_border_color(o, C_EDGE, 0);
    lv_obj_set_style_border_opa(o, LV_OPA_COVER, 0);
    lv_obj_clear_flag(o, LV_OBJ_FLAG_SCROLLABLE);
    return o;
}

static inline lv_obj_t* ui_label(lv_obj_t* p, const char* txt, const lv_font_t* f, lv_color_t c) {
    lv_obj_t* l = lv_label_create(p);
    lv_label_set_text(l, txt);
    lv_obj_set_style_text_font(l, f, 0);
    lv_obj_set_style_text_color(l, c, 0);
    return l;
}

// small tracked-out uppercase caption, the F1-dash label style
static inline lv_obj_t* ui_cap(lv_obj_t* p, const char* txt, lv_color_t c) {
    lv_obj_t* l = ui_label(p, txt, &font_cap, c);
    lv_obj_set_style_text_letter_space(l, 2, 0);
    return l;
}

static inline lv_obj_t* ui_bar(lv_obj_t* p, int x, int y, int w, int h, int max, lv_color_t c) {
    lv_obj_t* b = lv_bar_create(p);
    lv_obj_set_pos(b, x, y);
    lv_obj_set_size(b, w, h);
    lv_bar_set_range(b, 0, max);
    lv_obj_set_style_bg_color(b, C_EDGE, LV_PART_MAIN);
    lv_obj_set_style_bg_opa(b, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_radius(b, 0, LV_PART_MAIN);
    lv_obj_set_style_bg_color(b, c, LV_PART_INDICATOR);
    lv_obj_set_style_bg_opa(b, LV_OPA_COVER, LV_PART_INDICATOR);
    lv_obj_set_style_radius(b, 0, LV_PART_INDICATOR);
    return b;
}

// screen modules
void ui_drive_create(lv_obj_t* tile);
void ui_drive_update(const Telemetry& t);
void ui_power_create(lv_obj_t* tile);
void ui_power_update(const Telemetry& t);
void ui_safety_create(lv_obj_t* tile);
void ui_safety_update(const Telemetry& t);
void ui_sim_create(lv_obj_t* tile);
void ui_init();
