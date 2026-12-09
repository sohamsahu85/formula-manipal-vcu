// RACE: speed, then power against the limit, then everything else.
// The blade shows what the car delivered; the datum line shows what the pedals asked for.
#include <stdio.h>
#include "ui_theme.h"

namespace {
UiBlade blade;
UiDigits speed;
UiNum power, torque, rpm, soc, mode, regen, tMotor, tInv, tPack;
UiBar thr, brk;
lv_obj_t *socBar, *thrCap, *brkCap;

const char* modeName(uint8_t m) {
    static const char* n[] = {"ACCEL", "SKIDPAD", "AUTOCROSS", "ENDURANCE", "--"};
    return n[m > MODE_UNKNOWN ? (uint8_t)MODE_UNKNOWN : m];
}
}  // namespace

const char* ui_regen_name(uint8_t level) {
    static const char* n[] = {"OFF", "L1", "L2", "L3"};
    return n[level > 3 ? 3 : level];
}

void scr_race_create(lv_obj_t* t) {
    blade.create(t);

    ui_cap(t, UI_MARGIN, 96, "SPEED  KM/H");
    speed.create(t, &font_n250, C_FG, 18, 300);

    ui_cap(t, 776, 96, "POWER  KW", A_R);
    power.l = ui_text(t, &font_n120, C_FG, 776, 196, "0.0", A_R);
    torque = ui_stat(t, 776, 290, "TORQUE  NM", A_R);
    rpm    = ui_stat(t, 636, 290, "MOTOR  RPM", A_R);

    // datum line: pedal demand on the same axis as delivered power
    ui_datum_line(t, true);
    thr.create(t, UI_AXIS_X, UI_DATUM_Y - 4, 8, C_FG);
    brk.create(t, UI_AXIS_X, UI_DATUM_Y - 4, 8, C_FG);
    brkCap = ui_cap(t, UI_MARGIN, 344, "BRAKE  0");
    thrCap = ui_cap(t, UI_AXIS_END, 344, "THROTTLE  0", A_R);

    soc = ui_stat(t, UI_MARGIN, 428, "SOC  %");
    ui_rect(t, UI_MARGIN, 436, 96, 3, C_OFF);
    socBar = ui_rect(t, UI_MARGIN, 436, 1, 3, C_FG);
    mode  = ui_stat(t, 150, 428, "MODE");
    regen = ui_stat(t, 420, 428, "REGEN", A_L, C_TEAL);
    tMotor = ui_stat(t, 608, 428, "MOTOR " S_DEG "C", A_R, C_MID);
    tInv   = ui_stat(t, 692, 428, "INV " S_DEG "C", A_R, C_MID);
    tPack  = ui_stat(t, 776, 428, "PACK " S_DEG "C", A_R, C_MID);
}

void scr_race_update(const Telemetry& t) {
    static int lastThr = -1, lastBrk = -1, lastSocW = -1;

    speed.set((int)(t.speedKph + 0.5f));
    blade.set(t.powerKw);

    int th = (int)(t.apps1Pct + 0.5f), br = (int)(t.brakePct + 0.5f);
    if (th != lastThr) {
        lastThr = th;
        thr.set(th * (UI_AXIS_END - UI_AXIS_X) / 100);
        lv_label_set_text_fmt(thrCap, "THROTTLE  %d", th);
    }
    if (br != lastBrk) {
        lastBrk = br;
        brk.set(-br * (UI_AXIS_X - UI_MARGIN) / 100);
        lv_label_set_text_fmt(brkCap, "BRAKE  %d", br);
    }

    if (!g_uiSlow) return;   // numerals below are read, not tracked: 10 Hz is plenty

    power.set(t.powerKw, 1);
    power.color(t.powerKw < -0.05f ? C_TEAL : C_FG);
    torque.set(t.torqueNm);
    rpm.set(isnan(t.rpm) ? NAN : (float)((int)(t.rpm / 10) * 10));
    soc.set(t.socPct);
    int sw = isnan(t.socPct) ? 0 : (int)(t.socPct * 0.96f);
    if (sw != lastSocW) {
        lastSocW = sw;
        lv_obj_set_width(socBar, sw < 1 ? 1 : sw);
    }
    soc.color(t.socPct < 10 ? C_RED : (t.socPct < 20 ? C_AMBER : C_FG));

    mode.text(modeName(t.driveMode));
    regen.text(ui_regen_name(t.regenLevel));
    regen.color(t.regenLevel ? C_TEAL : C_DIM);

    float tp = t.packTmax();
    tMotor.set(t.tempMotor);
    tMotor.color(ui_limit_color(t.tempMotor, cfg::T_MOTOR_LIMIT, C_MID));
    tInv.set(t.tempInv);
    tInv.color(ui_limit_color(t.tempInv, cfg::T_INV_LIMIT, C_MID));
    tPack.set(tp);
    tPack.color(ui_limit_color(tp, cfg::T_PACK_LIMIT, C_MID));
}
