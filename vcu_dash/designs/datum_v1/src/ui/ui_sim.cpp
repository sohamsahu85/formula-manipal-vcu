// SIM: bench tool, not part of the car UI. Take manual control of the simulator
// by touch and force the protection states to see how every screen reacts.
#include "ui_theme.h"
#include "telemetry/sim_source.h"

namespace {
void onManual(lv_event_t* e) { g_sim.manual = lv_obj_has_state(lv_event_get_target(e), LV_STATE_CHECKED); }
void onPedal(lv_event_t* e) { g_sim.pedal = lv_slider_get_value(lv_event_get_target(e)); }
void onBrake(lv_event_t* e) { g_sim.brake = lv_slider_get_value(lv_event_get_target(e)); }
void onBoot(lv_event_t*) { g_sim.restartBoot = true; }
void onToggle(lv_event_t* e) {
    bool on = lv_obj_has_state(lv_event_get_target(e), LV_STATE_CHECKED);
    switch ((int)(intptr_t)lv_event_get_user_data(e)) {
        case 0: g_sim.forceApps = on; break;
        case 1: g_sim.forceCan = on; break;
        case 2: g_sim.forceInv = on; break;
        case 3: g_sim.forceHeat = on; break;
    }
}

void slider(lv_obj_t* t, int y, const char* cap, lv_event_cb_t cb) {
    ui_cap(t, UI_MARGIN, y + 18, cap);
    lv_obj_t* s = lv_slider_create(t);
    lv_obj_remove_style_all(s);
    lv_obj_set_pos(s, 150, y + 4);
    lv_obj_set_size(s, 600, 16);
    lv_slider_set_range(s, 0, 100);
    lv_obj_set_style_bg_color(s, C_OFF, LV_PART_MAIN);
    lv_obj_set_style_bg_opa(s, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_bg_color(s, C_FG, LV_PART_INDICATOR);
    lv_obj_set_style_bg_opa(s, LV_OPA_COVER, LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(s, C_FG, LV_PART_KNOB);
    lv_obj_set_style_bg_opa(s, LV_OPA_COVER, LV_PART_KNOB);
    lv_obj_set_style_pad_all(s, 10, LV_PART_KNOB);
    lv_obj_set_ext_click_area(s, 16);
    lv_obj_clear_flag(s, LV_OBJ_FLAG_GESTURE_BUBBLE);   // dragging a slider must not change page
    lv_obj_add_event_cb(s, cb, LV_EVENT_VALUE_CHANGED, nullptr);
}

lv_obj_t* button(lv_obj_t* t, int x, int y, const char* txt, lv_color_t on, bool checkable) {
    lv_obj_t* b = lv_btn_create(t);
    lv_obj_remove_style_all(b);
    lv_obj_set_pos(b, x, y);
    lv_obj_set_size(b, 176, 64);
    if (checkable) lv_obj_add_flag(b, LV_OBJ_FLAG_CHECKABLE);
    lv_obj_set_style_border_width(b, 1, 0);
    lv_obj_set_style_border_color(b, C_DIM, 0);
    lv_obj_set_style_bg_color(b, on, LV_STATE_CHECKED);
    lv_obj_set_style_bg_opa(b, LV_OPA_COVER, LV_STATE_CHECKED);
    lv_obj_set_style_bg_color(b, C_OFF, LV_STATE_PRESSED);
    lv_obj_set_style_bg_opa(b, LV_OPA_COVER, LV_STATE_PRESSED);
    lv_obj_set_style_text_color(b, C_FG, 0);
    lv_obj_set_style_text_color(b, C_BG, LV_STATE_CHECKED);
    lv_obj_t* l = lv_label_create(b);
    lv_label_set_text_static(l, txt);
    lv_obj_set_style_text_font(l, &font_b24, 0);
    lv_obj_set_style_text_letter_space(l, 1, 0);
    lv_obj_center(l);
    return b;
}
}  // namespace

void ui_sim_create(lv_obj_t* t) {
    ui_text(t, &font_b24, C_FG, UI_MARGIN, 38, "SIMULATOR", A_L, 3);
    ui_cap(t, 776, 38, "BENCH TOOL  " S_DOT "  ALL VALUES ARE SIMULATED", A_R);

    ui_cap(t, UI_MARGIN, 98, "MANUAL DRIVE");
    lv_obj_t* sw = lv_switch_create(t);
    lv_obj_set_pos(sw, 150, 76);
    lv_obj_set_size(sw, 64, 32);
    lv_obj_set_style_bg_color(sw, C_OFF, LV_PART_MAIN);
    lv_obj_set_style_bg_color(sw, C_TEAL, (lv_style_selector_t)LV_PART_INDICATOR | LV_STATE_CHECKED);
    lv_obj_add_event_cb(sw, onManual, LV_EVENT_VALUE_CHANGED, nullptr);
    ui_cap(t, 240, 98, "ON: THE SLIDERS DRIVE.  OFF: SCRIPTED LAP.");

    slider(t, 140, "THROTTLE", onPedal);
    slider(t, 196, "BRAKE", onBrake);

    ui_cap(t, UI_MARGIN, 272, "FORCE A STATE");
    static const char* names[] = {"APPS FAULT", "CAN LOST", "INV FAULT", "OVERHEAT"};
    for (int i = 0; i < 4; i++) {
        lv_obj_t* b = button(t, UI_MARGIN + i * 192, 286, names[i], i == 3 ? C_AMBER : C_RED, true);
        lv_obj_add_event_cb(b, onToggle, LV_EVENT_VALUE_CHANGED, (void*)(intptr_t)i);
    }
    lv_obj_t* r = button(t, UI_MARGIN, 366, "RUN STARTUP", C_FG, false);
    lv_obj_add_event_cb(r, onBoot, LV_EVENT_CLICKED, nullptr);
}
