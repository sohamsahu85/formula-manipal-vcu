// UI shell: tileview of 4 screens, page indicator, minimal boot splash, themes.
#include <Arduino.h>
#include <Preferences.h>
#include "ui_theme.h"
#include "telemetry/sim_source.h"
#include "board/board.h"

// ---- themes (saved in flash, applied at boot) --------------------------------
static Theme kThemes[] = {
    {lv_color_hex(0xFFFFFF), lv_color_hex(0xFFD400), "F1 WHITE"},
    {lv_color_hex(0xFF2800), lv_color_hex(0xFFF200), "FERRARI"},
    {lv_color_hex(0x00D2BE), lv_color_hex(0xFFFFFF), "MERCEDES"},
    {lv_color_hex(0xFF8000), lv_color_hex(0xFFFFFF), "PAPAYA"},
};
Theme g_th = kThemes[0];
int ui_theme_count() { return sizeof(kThemes) / sizeof(kThemes[0]); }
const char* ui_theme_name(int i) { return kThemes[i].name; }
void ui_theme_set(int i) {
    Preferences p;
    p.begin("dash", false);
    p.putUChar("theme", (uint8_t)i);
    p.end();
    delay(150);
    ESP.restart();
}
static void themeLoad() {
    Preferences p;
    p.begin("dash", true);
    uint8_t id = p.getUChar("theme", 0);
    p.end();
    if (id >= ui_theme_count()) id = 0;
    g_th = kThemes[id];
}

namespace {
constexpr int NTILES = 4;
lv_obj_t *tv, *dots[NTILES], *splash;
SimSource sim;
Telemetry tel;
uint32_t lastLog = 0;

void onScroll(lv_event_t*) {
    int page = (lv_obj_get_scroll_x(tv) + 400) / 800;
    for (int i = 0; i < NTILES; i++) {
        bool on = i == page;
        lv_obj_set_size(dots[i], on ? 36 : 16, 4);
        lv_obj_set_style_bg_color(dots[i], on ? C_CYAN : C_EDGE, 0);
    }
}

void tick(lv_timer_t*) {
    sim.update(millis(), tel);
    ui_drive_update(tel);
    ui_power_update(tel);
    ui_safety_update(tel);
    if (millis() - lastLog > 2000) {
        lastLog = millis();
        Serial.printf("[tel] %.0f kph  %.0f V  %.0f A  Tm %.0f  torque %.0f%%\n", tel.speedKph,
                      tel.hvVolt, tel.dcAmp, tel.tempMotor, tel.torquePct);
    }
}

// ---- boot splash: title + thin progress bar, then removed (no full-screen fade) --
void animBar(void* o, int32_t v) { lv_bar_set_value((lv_obj_t*)o, v, LV_ANIM_OFF); }
void splashDone(lv_anim_t*) { lv_obj_del(splash); splash = nullptr; }

void createSplash() {
    splash = lv_obj_create(lv_layer_top());
    lv_obj_remove_style_all(splash);
    lv_obj_set_size(splash, 800, 480);
    lv_obj_set_style_bg_color(splash, lv_color_hex(0x000000), 0);
    lv_obj_set_style_bg_opa(splash, LV_OPA_COVER, 0);

    lv_obj_t* t1 = ui_label(splash, "FORMULA MANIPAL", &font_title, C_TEXT);
    lv_obj_align(t1, LV_ALIGN_CENTER, 0, -30);
    lv_obj_t* t2 = ui_label(splash, "VCU DASHBOARD", &font_status, C_CYAN);
    lv_obj_align(t2, LV_ALIGN_CENTER, 0, 20);
    lv_obj_t* bar = ui_bar(splash, 250, 300, 300, 4, 100, C_CYAN);

    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, bar);
    lv_anim_set_exec_cb(&a, animBar);
    lv_anim_set_values(&a, 0, 100);
    lv_anim_set_time(&a, 1500);
    lv_anim_set_ready_cb(&a, splashDone);
    lv_anim_start(&a);
}
}  // namespace

void ui_init() {
    themeLoad();
    lv_obj_t* scr = lv_scr_act();
    lv_obj_set_style_bg_color(scr, C_BG, 0);
    lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);

    tv = lv_tileview_create(scr);
    lv_obj_set_size(tv, 800, 480);
    lv_obj_set_style_bg_color(tv, C_BG, 0);
    lv_obj_set_scrollbar_mode(tv, LV_SCROLLBAR_MODE_OFF);

    lv_obj_t* t0 = lv_tileview_add_tile(tv, 0, 0, LV_DIR_RIGHT);
    lv_obj_t* t1 = lv_tileview_add_tile(tv, 1, 0, LV_DIR_HOR);
    lv_obj_t* t2 = lv_tileview_add_tile(tv, 2, 0, LV_DIR_HOR);
    lv_obj_t* t3 = lv_tileview_add_tile(tv, 3, 0, LV_DIR_LEFT);
    ui_drive_create(t0);
    ui_power_create(t1);
    ui_safety_create(t2);
    ui_sim_create(t3);

    // page indicator on the top layer so it stays put while swiping
    lv_obj_t* row = lv_obj_create(lv_layer_top());
    lv_obj_remove_style_all(row);
    lv_obj_set_size(row, 160, 6);
    lv_obj_align(row, LV_ALIGN_BOTTOM_MID, 0, -5);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(row, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(row, 6, 0);
    lv_obj_clear_flag(row, LV_OBJ_FLAG_CLICKABLE);
    for (int i = 0; i < NTILES; i++) {
        dots[i] = lv_obj_create(row);
        lv_obj_remove_style_all(dots[i]);
        lv_obj_set_style_bg_opa(dots[i], LV_OPA_COVER, 0);
    }
    lv_obj_add_event_cb(tv, onScroll, LV_EVENT_SCROLL_END, nullptr);
    onScroll(nullptr);

    createSplash();
    lv_timer_create(tick, 33, nullptr);

    // render the first frame before the backlight comes on
    lv_timer_handler();
    board_backlight_on();
}
