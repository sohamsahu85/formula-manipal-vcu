// UI shell. Owns the telemetry source and a 30 Hz tick; screens only ever see a
// const Telemetry&. To put the dash on the car, replace SimSource with a
// CAN-backed TelemetrySource here and nothing else changes.
//
// Pages: RACE | ENERGY | HEALTH | DIAGNOSTICS | SIM (bench tool). A swipe
// switches page in one redraw; nothing scrolls, because dragging a full
// 800x480 frame costs about 100 ms per frame on this panel.
// Top layer: startup screen (while booting), then the footer / alert band above it.
#include <Arduino.h>
#include "board/board.h"
#include "telemetry/sim_source.h"
#include "ui_theme.h"

bool g_uiSlow = true;

namespace {
constexpr int NPAGES = 5;
lv_obj_t* pages[NPAGES];
int cur = 0;
bool pageChanged = true;
SimSource source;
Telemetry tel;
uint32_t lastLog = 0;

void onGesture(lv_event_t*) {
    lv_dir_t d = lv_indev_get_gesture_dir(lv_indev_get_act());
    if (d == LV_DIR_LEFT) ui_show_page(cur + 1);
    else if (d == LV_DIR_RIGHT) ui_show_page(cur - 1);
}

void tick(lv_timer_t*) {
    static uint8_t frame = 0;
    uint32_t now = millis();
    source.update(now, tel);
    Alert alert = alert_evaluate(tel);

    // bars and the speed follow every frame; other numerals refresh at 10 Hz
    g_uiSlow = pageChanged || (++frame % 3 == 0);
    pageChanged = false;

    scr_startup_update(tel);
    if (!tel.booting) {   // nothing under the startup screen is visible
        switch (cur) {
            case 0: scr_race_update(tel); break;
            case 1: scr_energy_update(tel); break;
            case 2: scr_health_update(tel); break;
            case 3: scr_diag_update(tel); break;
            default: break;
        }
    }
    ui_footer_update(tel, alert, cur);

    if (now - lastLog > 2000) {
        lastLog = now;
        BoardPerf pf = board_perf();
        Serial.printf("[perf] %lu frames  avg %lu ms  max %lu ms  %lu kpx/frame\n", pf.frames,
                      pf.frames ? pf.ms / pf.frames : 0UL, pf.maxMs, pf.frames ? pf.px / pf.frames / 1000 : 0UL);
        Serial.printf("[tel] %.0f kph  %.1f kW  %.0f V  %.0f A  Tm %.0f  SOC %.0f%%  alert: %s\n", tel.speedKph,
                      tel.powerKw, tel.hvVolt, tel.dcAmp, tel.tempMotor, tel.socPct, alert.level ? alert.msg : "none");
    }
}
}  // namespace

void ui_show_page(int p) {
    if (p < 0 || p >= NPAGES || p == cur) return;
    lv_obj_add_flag(pages[cur], LV_OBJ_FLAG_HIDDEN);
    lv_obj_clear_flag(pages[p], LV_OBJ_FLAG_HIDDEN);
    cur = p;
    pageChanged = true;
}

void ui_init() {
    lv_obj_t* scr = lv_scr_act();
    lv_obj_set_style_bg_color(scr, C_BG, 0);
    lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);
    lv_obj_clear_flag(scr, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_event_cb(scr, onGesture, LV_EVENT_GESTURE, nullptr);

    for (int i = 0; i < NPAGES; i++) {
        pages[i] = lv_obj_create(scr);
        lv_obj_remove_style_all(pages[i]);
        lv_obj_set_size(pages[i], UI_W, UI_H);
        lv_obj_clear_flag(pages[i], LV_OBJ_FLAG_SCROLLABLE);
        if (i) lv_obj_add_flag(pages[i], LV_OBJ_FLAG_HIDDEN);
    }
    scr_race_create(pages[0]);
    scr_energy_create(pages[1]);
    scr_health_create(pages[2]);
    scr_diag_create(pages[3]);
    ui_sim_create(pages[4]);

    scr_startup_create(lv_layer_top());
    ui_footer_create(lv_layer_top());

    lv_timer_create(tick, 33, nullptr);
    tick(nullptr);

    // render the first frame before the backlight comes on
    lv_timer_handler();
    board_backlight_on();
}
