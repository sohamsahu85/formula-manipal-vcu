// SIM screen: take manual control of the simulator by touch.
#include "ui_theme.h"
#include "telemetry/sim_source.h"

namespace {
void onManual(lv_event_t* e) { g_sim.manual = lv_obj_has_state(lv_event_get_target(e), LV_STATE_CHECKED); }
void onPedal(lv_event_t* e) { g_sim.pedal = lv_slider_get_value(lv_event_get_target(e)); }
void onBrake(lv_event_t* e) { g_sim.brake = lv_slider_get_value(lv_event_get_target(e)); }
void onToggle(lv_event_t* e) {
    bool on = lv_obj_has_state(lv_event_get_target(e), LV_STATE_CHECKED);
    switch ((int)(intptr_t)lv_event_get_user_data(e)) {
        case 0: g_sim.forceApps = on; break;
        case 1: g_sim.forceCan = on; break;
        case 2: g_sim.forceInv = on; break;
        case 3: g_sim.forceHeat = on; break;
    }
}

void onTheme(lv_event_t* e) { ui_theme_set((int)(intptr_t)lv_event_get_user_data(e)); }

lv_obj_t* slider(lv_obj_t* t, int y, const char* cap, lv_color_t c, lv_event_cb_t cb) {
    lv_obj_t* l = ui_label(t, cap, &font_cap, c);
    lv_obj_set_pos(l, 24, y);
    lv_obj_t* s = lv_slider_create(t);
    lv_obj_set_pos(s, 150, y + 4);
    lv_obj_set_size(s, 580, 18);
    lv_slider_set_range(s, 0, 100);
    lv_obj_set_style_bg_color(s, C_EDGE, LV_PART_MAIN);
    lv_obj_set_style_bg_color(s, c, LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(s, C_TEXT, LV_PART_KNOB);
    lv_obj_set_style_pad_all(s, 8, LV_PART_KNOB);
    lv_obj_add_event_cb(s, cb, LV_EVENT_VALUE_CHANGED, nullptr);
    return s;
}

void toggleBtn(lv_obj_t* t, int x, int y, const char* txt, lv_color_t c, int id) {
    lv_obj_t* b = lv_btn_create(t);
    lv_obj_set_pos(b, x, y);
    lv_obj_set_size(b, 178, 70);
    lv_obj_add_flag(b, LV_OBJ_FLAG_CHECKABLE);
    lv_obj_set_style_bg_color(b, C_PANEL, 0);
    lv_obj_set_style_border_width(b, 2, 0);
    lv_obj_set_style_border_color(b, c, 0);
    lv_obj_set_style_radius(b, 2, 0);
    lv_obj_set_style_bg_color(b, c, LV_STATE_CHECKED);
    lv_obj_t* l = ui_label(b, txt, &font_cap, C_TEXT);
    lv_obj_center(l);
    lv_obj_add_event_cb(b, onToggle, LV_EVENT_VALUE_CHANGED, (void*)(intptr_t)id);
}
}  // namespace

void ui_sim_create(lv_obj_t* t) {
    lv_obj_t* h = ui_label(t, "SIMULATOR CONTROL", &font_cap, C_TEXT);
    lv_obj_set_pos(h, 20, 12);

    lv_obj_t* ml = ui_label(t, "MANUAL DRIVE", &font_cap, C_TEXT);
    lv_obj_set_pos(ml, 24, 66);
    lv_obj_t* sw = lv_switch_create(t);
    lv_obj_set_pos(sw, 190, 60);
    lv_obj_set_style_bg_color(sw, C_CYAN, (lv_style_selector_t)LV_PART_INDICATOR | LV_STATE_CHECKED);
    lv_obj_add_event_cb(sw, onManual, LV_EVENT_VALUE_CHANGED, nullptr);

    slider(t, 140, "PEDAL", C_GREEN, onPedal);
    slider(t, 200, "BRAKE", C_RED, onBrake);

    toggleBtn(t, 24, 280, "APPS FAULT", C_RED, 0);
    toggleBtn(t, 218, 280, "CAN LOST", C_AMBER, 1);
    toggleBtn(t, 412, 280, "INV FAULT", C_RED, 2);
    toggleBtn(t, 606, 280, "OVERHEAT", C_AMBER, 3);

    lv_obj_t* hint = ui_label(t, "Turn MANUAL on to drive with the sliders. Fault buttons work in both modes.",
                              &font_cap, C_DIM);
    lv_obj_set_pos(hint, 24, 102);

    lv_obj_t* tl = ui_label(t, "THEME  (display restarts)", &font_cap, C_TEXT);
    lv_obj_set_pos(tl, 24, 366);
    for (int i = 0; i < ui_theme_count(); i++) {
        lv_obj_t* b = lv_btn_create(t);
        lv_obj_set_pos(b, 24 + i * 194, 394);
        lv_obj_set_size(b, 178, 48);
        lv_obj_set_style_bg_color(b, C_PANEL, 0);
        lv_obj_set_style_border_width(b, 2, 0);
        lv_obj_set_style_border_color(b, C_CYAN, 0);
        lv_obj_set_style_radius(b, 2, 0);
        lv_obj_t* l = ui_label(b, ui_theme_name(i), &font_cap, C_TEXT);
        lv_obj_center(l);
        lv_obj_add_event_cb(b, onTheme, LV_EVENT_CLICKED, (void*)(intptr_t)i);
    }
}
