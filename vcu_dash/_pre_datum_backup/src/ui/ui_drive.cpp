// DRIVE screen, modern F1 steering-wheel layout.
//
//   o o o o o o o o o o o o o o o        15 RPM lights (green / red / blue)
//   [BATT V ] [ THR  SPEED  BRK ] [MOTOR C]
//   [CURR A ] [      087        ] [INV   C]
//   [PWR kW ] [  KM/H           ] [RPM    ]
//   [        battery segments   ]
//   [APPS][BPPC][CAN][INV][TEMP]            warning lights
//   [============ READY ==============]    status bar
//
// Static layout; only values that change are touched, so redraw traffic is tiny.
#include <Arduino.h>
#include "ui_theme.h"

namespace {
constexpr int NLED = 15;
constexpr int NSEG = 20;

lv_obj_t* leds[NLED];
lv_obj_t* segs[NSEG];
lv_obj_t *lblSpeed, *lblHv, *lblAmp, *lblPw, *lblTm, *lblTi, *lblRpm, *lblSoc;
lv_obj_t *barThr, *barBrk;
lv_obj_t *statusBar, *statusLbl;

struct Warn { const char* name; const char* bad; lv_obj_t *card, *dot, *name_l, *state_l; };
Warn warns[5] = {
    {"APPS", "CUT", nullptr, nullptr, nullptr, nullptr},
    {"BPPC", "CUT", nullptr, nullptr, nullptr, nullptr},
    {"CAN", "LOST", nullptr, nullptr, nullptr, nullptr},
    {"INV", "FAULT", nullptr, nullptr, nullptr, nullptr},
    {"TEMP", "LIMIT", nullptr, nullptr, nullptr, nullptr},
};

lv_color_t offColor() { return lv_color_hex(0x161B22); }
lv_color_t ledColor(int i) { return i < 5 ? C_GREEN : (i < 10 ? C_RED : lv_color_hex(0x2D6BFF)); }

lv_obj_t* rect(lv_obj_t* p, int x, int y, int w, int h, lv_color_t c, int radius) {
    lv_obj_t* o = lv_obj_create(p);
    lv_obj_remove_style_all(o);
    lv_obj_set_pos(o, x, y);
    lv_obj_set_size(o, w, h);
    lv_obj_set_style_bg_color(o, c, 0);
    lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(o, radius, 0);
    lv_obj_clear_flag(o, LV_OBJ_FLAG_CLICKABLE);
    return o;
}

// one data cell: accent edge, tracked caption, big value
lv_obj_t* cell(lv_obj_t* t, int x, int y, const char* cap, lv_obj_t** val) {
    lv_obj_t* k = ui_card(t, x, y, 228, 96);
    rect(k, 0, 0, 4, 96, C_CYAN, 0);
    lv_obj_t* c = ui_cap(k, cap, C_DIM);
    lv_obj_set_pos(c, 14, 6);
    *val = ui_label(k, "--", &font_val, C_TEXT);
    lv_obj_set_pos(*val, 14, 34);
    return k;
}

lv_obj_t* vbar(lv_obj_t* p, int x, int y, int h, lv_color_t c) {
    lv_obj_t* b = ui_bar(p, x, y, 12, h, 100, c);   // taller than wide -> vertical
    return b;
}
}  // namespace

void ui_drive_create(lv_obj_t* t) {
    // RPM lights
    for (int i = 0; i < NLED; i++) {
        lv_obj_t* o = rect(t, 20 + i * 52, 8, 32, 32, offColor(), LV_RADIUS_CIRCLE);
        leds[i] = o;
    }

    // left / right data columns
    cell(t, 8, 50, "BATTERY  V", &lblHv);
    cell(t, 8, 150, "CURRENT  A", &lblAmp);
    cell(t, 8, 250, "POWER  kW", &lblPw);
    cell(t, 564, 50, "MOTOR  C", &lblTm);
    cell(t, 564, 150, "INVERTER  C", &lblTi);
    cell(t, 564, 250, "MOTOR  RPM", &lblRpm);

    // centre panel: speed + pedals + battery
    lv_obj_t* c = ui_card(t, 244, 50, 312, 296);
    lv_obj_t* l1 = ui_cap(c, "THR", C_GREEN);
    lv_obj_set_pos(l1, 6, 6);
    lv_obj_t* l2 = ui_cap(c, "SPEED", C_DIM);
    lv_obj_align(l2, LV_ALIGN_TOP_MID, 0, 6);
    lv_obj_t* l3 = ui_cap(c, "BRK", C_RED);
    lv_obj_align(l3, LV_ALIGN_TOP_RIGHT, -6, 6);
    barThr = vbar(c, 8, 34, 176, C_GREEN);
    barBrk = vbar(c, 290, 34, 176, C_RED);

    lblSpeed = ui_label(c, "0", &font_speed, C_TEXT);
    lv_obj_set_width(lblSpeed, 250);
    lv_obj_set_style_text_align(lblSpeed, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_pos(lblSpeed, 31, 30);
    lv_obj_t* unit = ui_label(c, "KM/H", &font_status, C_DIM);
    lv_obj_set_style_text_letter_space(unit, 3, 0);
    lv_obj_align(unit, LV_ALIGN_TOP_MID, 0, 166);

    lv_obj_t* bc = ui_cap(c, "BATTERY", C_DIM);
    lv_obj_set_pos(bc, 18, 214);
    lblSoc = ui_cap(c, "100%", C_TEXT);
    lv_obj_align(lblSoc, LV_ALIGN_TOP_RIGHT, -18, 214);
    for (int i = 0; i < NSEG; i++) segs[i] = rect(c, 17 + i * 14, 242, 12, 40, offColor(), 1);

    // warning lights
    for (int i = 0; i < 5; i++) {
        Warn& w = warns[i];
        w.card = ui_card(t, 8 + i * 157, 352, 153, 40);
        w.dot = rect(w.card, 12, 12, 14, 14, C_GREEN, LV_RADIUS_CIRCLE);
        w.name_l = ui_cap(w.card, w.name, C_DIM);
        lv_obj_set_pos(w.name_l, 34, 8);
        w.state_l = ui_cap(w.card, "OK", C_DIM);
        lv_obj_align(w.state_l, LV_ALIGN_TOP_RIGHT, -10, 8);
    }

    // status bar
    statusBar = rect(t, 8, 400, 784, 60, C_GREEN, 2);
    statusLbl = ui_label(statusBar, "READY", &font_status, lv_color_hex(0x000000));
    lv_obj_set_style_text_letter_space(statusLbl, 3, 0);
    lv_obj_center(statusLbl);
}

void ui_drive_update(const Telemetry& t) {
    static int lastSp = -1, lastLeds = -1, lastPw = -1, lastHv = -1, lastAmp = -1, lastRpm = -1,
               lastTm = -1, lastTi = -1, lastThr = -1, lastBrk = -1, lastMsg = -1, lastRed = -1,
               lastSoc = -1, lastSocCls = -1;
    static int8_t lastWarn[5] = {-1, -1, -1, -1, -1};
    uint32_t ms = millis();

    bool red = t.rpm >= 7000;
    int sp = (int)(t.speedKph + 0.5f);
    if (sp != lastSp) { lastSp = sp; lv_label_set_text_fmt(lblSpeed, "%d", sp); }
    if ((int)red != lastRed) {
        lastRed = red;
        lv_obj_set_style_text_color(lblSpeed, red ? C_RED : C_TEXT, 0);
    }

    // RPM lights; whole row strobes at redline
    int nl = (int)(t.rpm / 7000.0f * NLED + 0.5f);
    if (nl > NLED) nl = NLED;
    int phase = (ms / 120) & 1;
    int key = red ? 1000 + phase : nl;
    if (key != lastLeds) {
        lastLeds = key;
        for (int i = 0; i < NLED; i++) {
            bool lit = red ? phase : (i < nl);
            lv_obj_set_style_bg_color(leds[i], lit ? ledColor(i) : offColor(), 0);
        }
    }

    // battery segments
    int soc = (int)(t.socPct + 0.5f);
    int lit = (int)(t.socPct / 100.0f * NSEG + 0.5f);
    int cls = soc > 40 ? 0 : (soc > 20 ? 1 : 2);
    if (lit != lastSoc || cls != lastSocCls) {
        lastSoc = lit;
        lastSocCls = cls;
        lv_color_t c = cls == 0 ? C_GREEN : (cls == 1 ? C_AMBER : C_RED);
        for (int i = 0; i < NSEG; i++) lv_obj_set_style_bg_color(segs[i], i < lit ? c : offColor(), 0);
        lv_label_set_text_fmt(lblSoc, "%d%%", soc);
    }

    int pw = (int)(t.powerKw * 10);
    if (pw != lastPw) { lastPw = pw; lv_label_set_text_fmt(lblPw, "%d.%d", pw / 10, abs(pw % 10)); }
    int hv = (int)(t.hvVolt + 0.5f);
    if (hv != lastHv) { lastHv = hv; lv_label_set_text_fmt(lblHv, "%d", hv); }
    int am = (int)(t.dcAmp + 0.5f);
    if (am != lastAmp) { lastAmp = am; lv_label_set_text_fmt(lblAmp, "%d", am); }
    int rp = (int)(t.rpm / 50) * 50;
    if (rp != lastRpm) { lastRpm = rp; lv_label_set_text_fmt(lblRpm, "%d", rp); }

    int tm = (int)(t.tempMotor + 0.5f);
    if (tm != lastTm) {
        lastTm = tm;
        lv_label_set_text_fmt(lblTm, "%d", tm);
        lv_obj_set_style_text_color(lblTm, tm > 80 ? C_RED : (tm > 65 ? C_AMBER : C_TEXT), 0);
    }
    int ti = (int)(t.tempInv + 0.5f);
    if (ti != lastTi) {
        lastTi = ti;
        lv_label_set_text_fmt(lblTi, "%d", ti);
        lv_obj_set_style_text_color(lblTi, ti > 80 ? C_RED : (ti > 65 ? C_AMBER : C_TEXT), 0);
    }

    int th = (int)(t.apps1Pct + 0.5f);
    if (th != lastThr) { lastThr = th; lv_bar_set_value(barThr, th, LV_ANIM_OFF); }
    int br = (int)(t.brakePct + 0.5f);
    if (br != lastBrk) { lastBrk = br; lv_bar_set_value(barBrk, br, LV_ANIM_OFF); }

    // warning lights: dim when fine, loud when not
    bool bad[5] = {t.appsImplaus, t.bppcCut, t.canStale, t.invFault, t.limTemp};
    for (int i = 0; i < 5; i++) {
        if (lastWarn[i] == (int8_t)bad[i]) continue;
        lastWarn[i] = bad[i];
        Warn& w = warns[i];
        lv_color_t c = bad[i] ? (i == 4 ? C_AMBER : C_RED) : C_GREEN;
        lv_obj_set_style_bg_color(w.dot, c, 0);
        lv_obj_set_style_bg_opa(w.dot, bad[i] ? LV_OPA_COVER : LV_OPA_40, 0);
        lv_obj_set_style_text_color(w.name_l, bad[i] ? c : C_DIM, 0);
        lv_obj_set_style_text_color(w.state_l, bad[i] ? c : C_DIM, 0);
        lv_label_set_text(w.state_l, bad[i] ? w.bad : "OK");
        lv_obj_set_style_border_color(w.card, bad[i] ? c : C_EDGE, 0);
    }

    // status bar: the one thing the driver must notice
    static const char* msgs[] = {"READY", "RPM LIMIT", "CURRENT LIMIT", "POWER LIMIT", "OVERTEMP - DERATING",
                                 "BRAKE / THROTTLE CUT", "APPS IMPLAUSIBILITY - TORQUE CUT",
                                 "CAN LINK LOST", "INVERTER FAULT"};
    int m = t.invFault ? 8 : t.canStale ? 7 : t.appsImplaus ? 6 : t.bppcCut ? 5 : t.limTemp ? 4
          : t.limPower ? 3 : t.limCurrent ? 2 : t.limRpm ? 1 : 0;
    if (m != lastMsg) {
        lastMsg = m;
        lv_label_set_text(statusLbl, msgs[m]);
        bool fault = m >= 5, warn = m >= 1 && m <= 4;
        lv_obj_set_style_bg_color(statusBar, fault ? C_RED : (warn ? C_AMBER : C_GREEN), 0);
        lv_obj_set_style_text_color(statusLbl, fault ? C_TEXT : lv_color_hex(0x000000), 0);
    }
}
