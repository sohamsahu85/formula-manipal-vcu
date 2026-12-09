// POWER screen: scrolling charts of pedal sensors / brake and torque / current.
#include "ui_theme.h"

namespace {
lv_obj_t *chPedal, *chPower;
lv_chart_series_t *sA1, *sA2, *sBrk, *sTq, *sAmp;
lv_obj_t* lblGap;

lv_obj_t* makeChart(lv_obj_t* t, int y, int h) {
    lv_obj_t* c = lv_chart_create(t);
    lv_obj_set_pos(c, 16, y);
    lv_obj_set_size(c, 768, h);
    lv_chart_set_type(c, LV_CHART_TYPE_LINE);
    lv_chart_set_point_count(c, 100);
    lv_chart_set_range(c, LV_CHART_AXIS_PRIMARY_Y, 0, 100);
    lv_chart_set_div_line_count(c, 5, 10);
    lv_chart_set_update_mode(c, LV_CHART_UPDATE_MODE_SHIFT);
    lv_obj_set_style_bg_color(c, C_PANEL, 0);
    lv_obj_set_style_bg_opa(c, LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(c, C_EDGE, 0);
    lv_obj_set_style_border_width(c, 1, 0);
    lv_obj_set_style_radius(c, 2, 0);
    lv_obj_set_style_line_color(c, C_EDGE, LV_PART_MAIN);
    lv_obj_set_style_line_opa(c, LV_OPA_60, LV_PART_MAIN);
    lv_obj_set_style_size(c, 0, LV_PART_INDICATOR);
    lv_obj_set_style_line_width(c, 3, LV_PART_ITEMS);
    lv_obj_clear_flag(c, LV_OBJ_FLAG_CLICKABLE);
    return c;
}
}  // namespace

void ui_power_create(lv_obj_t* t) {
    lv_obj_t* h1 = ui_label(t, "PEDAL SENSORS", &font_cap, C_TEXT);
    lv_obj_set_pos(h1, 20, 12);
    lv_obj_t* l1 = ui_label(t, "APPS1", &font_cap, C_CYAN);
    lv_obj_set_pos(l1, 200, 15);
    lv_obj_t* l2 = ui_label(t, "APPS2", &font_cap, C_MAG);
    lv_obj_set_pos(l2, 262, 15);
    lv_obj_t* l3 = ui_label(t, "BRAKE", &font_cap, C_RED);
    lv_obj_set_pos(l3, 324, 15);
    lblGap = ui_label(t, "APPS GAP 0.0 pp", &font_cap, C_GREEN);
    lv_obj_align(lblGap, LV_ALIGN_TOP_RIGHT, -20, 12);

    chPedal = makeChart(t, 40, 195);
    sA1 = lv_chart_add_series(chPedal, C_CYAN, LV_CHART_AXIS_PRIMARY_Y);
    sA2 = lv_chart_add_series(chPedal, C_MAG, LV_CHART_AXIS_PRIMARY_Y);
    sBrk = lv_chart_add_series(chPedal, C_RED, LV_CHART_AXIS_PRIMARY_Y);

    lv_obj_t* h2 = ui_label(t, "TORQUE CMD", &font_cap, C_TEXT);
    lv_obj_set_pos(h2, 20, 247);
    lv_obj_t* l4 = ui_label(t, "TORQUE %", &font_cap, C_GREEN);
    lv_obj_set_pos(l4, 200, 250);
    lv_obj_t* l5 = ui_label(t, "DC CURRENT", &font_cap, C_AMBER);
    lv_obj_set_pos(l5, 290, 250);

    chPower = makeChart(t, 272, 195);
    sTq = lv_chart_add_series(chPower, C_GREEN, LV_CHART_AXIS_PRIMARY_Y);
    sAmp = lv_chart_add_series(chPower, C_AMBER, LV_CHART_AXIS_PRIMARY_Y);
    lv_chart_set_all_value(chPedal, sA1, 0);
    lv_chart_set_all_value(chPedal, sA2, 0);
    lv_chart_set_all_value(chPedal, sBrk, 0);
    lv_chart_set_all_value(chPower, sTq, 0);
    lv_chart_set_all_value(chPower, sAmp, 0);
}

void ui_power_update(const Telemetry& t) {
    static uint8_t div = 0;
    static int lastGap = -1;
    if (++div >= 3) {   // ~10 samples/s -> 10 s window
        div = 0;
        lv_chart_set_next_value(chPedal, sA1, (lv_coord_t)t.apps1Pct);
        lv_chart_set_next_value(chPedal, sA2, (lv_coord_t)t.apps2Pct);
        lv_chart_set_next_value(chPedal, sBrk, (lv_coord_t)t.brakePct);
        lv_chart_set_next_value(chPower, sTq, (lv_coord_t)t.torquePct);
        lv_chart_set_next_value(chPower, sAmp, (lv_coord_t)(t.dcAmp / 1.8f));
    }
    float gap = t.apps1Pct - t.apps2Pct;
    if (gap < 0) gap = -gap;
    int g = (int)(gap * 10);
    if (g != lastGap) {
        lastGap = g;
        lv_label_set_text_fmt(lblGap, "APPS GAP %d.%d pp", g / 10, g % 10);
        lv_obj_set_style_text_color(lblGap, gap > 10 ? C_RED : C_GREEN, 0);
    }
}
