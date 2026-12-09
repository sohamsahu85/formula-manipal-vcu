// SAFETY screen: one pulsing tile per VCU protection / limit state.
#include <Arduino.h>
#include "ui_theme.h"
#include <math.h>

namespace {
struct Tile { const char* name; const char* okTxt; const char* badTxt; bool isLimit; lv_obj_t *card, *state; };
Tile tiles[9] = {
    {"APPS PLAUSIBILITY", "OK", "TORQUE CUT", false, nullptr, nullptr},
    {"BRAKE / THROTTLE", "OK", "BPPC CUT", false, nullptr, nullptr},
    {"CAN LINK", "LIVE", "STALE", false, nullptr, nullptr},
    {"INVERTER", "OK", "FAULT", false, nullptr, nullptr},
    {"POWER LIMIT", "OK", "LIMITING", true, nullptr, nullptr},
    {"TEMP LIMIT", "OK", "DERATING", true, nullptr, nullptr},
    {"CURRENT LIMIT", "OK", "LIMITING", true, nullptr, nullptr},
    {"RPM LIMIT", "OK", "LIMITING", true, nullptr, nullptr},
    {"DRIVE ENABLE", "ENABLED", "DISABLED", false, nullptr, nullptr},
};
}  // namespace

void ui_safety_create(lv_obj_t* t) {
    lv_obj_t* h = ui_label(t, "VEHICLE SAFETY STATUS", &font_cap, C_TEXT);
    lv_obj_set_pos(h, 20, 12);
    for (int i = 0; i < 9; i++) {
        int col = i % 3, row = i / 3;
        Tile& k = tiles[i];
        k.card = ui_card(t, 16 + col * 260, 46 + row * 140, 248, 128);
        lv_obj_set_style_border_width(k.card, 2, 0);
        lv_obj_t* n = ui_label(k.card, k.name, &font_cap, C_DIM);
        lv_obj_align(n, LV_ALIGN_TOP_LEFT, 10, 8);
        k.state = ui_label(k.card, k.okTxt, &font_status, C_GREEN);
        lv_obj_align(k.state, LV_ALIGN_CENTER, 0, 10);
    }
}

void ui_safety_update(const Telemetry& t) {
    bool ok[9] = {!t.appsImplaus, !t.bppcCut, !t.canStale, !t.invFault, !t.limPower,
                  !t.limTemp, !t.limCurrent, !t.limRpm, t.driveEn};
    static int8_t last[9] = {-1, -1, -1, -1, -1, -1, -1, -1, -1};
    static uint8_t pulseDiv = 0;
    bool pulse = (++pulseDiv % 2) == 0;
    float s = 0.55f + 0.45f * sinf(millis() * 0.012f);

    for (int i = 0; i < 9; i++) {
        Tile& k = tiles[i];
        if (last[i] != (int8_t)ok[i]) {
            last[i] = ok[i];
            lv_color_t c = ok[i] ? C_GREEN : (k.isLimit || i == 8 ? C_AMBER : C_RED);
            lv_label_set_text(k.state, ok[i] ? k.okTxt : k.badTxt);
            lv_obj_set_style_text_color(k.state, c, 0);
            lv_obj_set_style_border_color(k.card, c, 0);
            lv_obj_set_style_border_opa(k.card, ok[i] ? LV_OPA_40 : LV_OPA_COVER, 0);
        }
        if (!ok[i] && pulse) lv_obj_set_style_border_opa(k.card, (lv_opa_t)(60 + 195 * s), 0);
    }
}
