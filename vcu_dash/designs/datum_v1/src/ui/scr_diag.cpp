// DIAGNOSTICS: the pit-lane screen. Two plain tables, and the shutdown circuit
// drawn as a chain along the datum line so an open circuit points at its node.
#include <stdio.h>
#include "ui_theme.h"

namespace {
constexpr int NROW = 7;
const char* SUB[NROW]  = {"VCU", "INVERTER", "BMS", "IMD", "APPS", "BRAKE", "LIMITS"};
const char* SENS[NROW] = {"APPS 1  %", "APPS 2  %", "APPS DIFF  PP", "BRAKE  %", "DC BUS  V", "LV  V", "FAULT CODE"};

UiNum state[NROW], age[NROW], sens[NROW], sdc, ts, pre, drive;
UiChain chain;
lv_obj_t* upCap;
int rowY(int i) { return 106 + i * 30; }

void setState(int i, const char* s, lv_color_t c) {
    state[i].text(s);
    state[i].color(c);
}
}  // namespace

void scr_diag_create(lv_obj_t* t) {
    ui_text(t, &font_b24, C_FG, UI_MARGIN, 38, "DIAGNOSTICS", A_L, 3);
    upCap = ui_cap(t, 776, 38, "UPTIME 00:00", A_R);

    ui_cap(t, UI_MARGIN, 74, "SUBSYSTEM");
    ui_cap(t, 200, 74, "STATE");
    ui_cap(t, 390, 74, "LAST SEEN  MS", A_R);
    ui_cap(t, 440, 74, "SENSOR");
    ui_cap(t, 776, 74, "VALUE", A_R);
    for (int i = 0; i < NROW; i++) {
        ui_text(t, &font_b24, C_FG, UI_MARGIN, rowY(i), SUB[i], A_L, 1);
        state[i].l = ui_text(t, &font_r24, C_MID, 200, rowY(i), "--", A_L, 1);
        age[i].l   = ui_text(t, &font_r24, C_DIM, 390, rowY(i), "", A_R, 1);
        ui_text(t, &font_r24, C_MID, 440, rowY(i), SENS[i], A_L, 1);
        sens[i].l  = ui_text(t, &font_b24, C_FG, 776, rowY(i), "--", A_R, 1);
    }

    chain.create(t, cfg::SDC_NAMES, cfg::N_SDC);

    sdc   = ui_stat(t, UI_MARGIN, 428, "SHUTDOWN CIRCUIT");
    ts    = ui_stat(t, 250, 428, "TRACTIVE SYSTEM");
    pre   = ui_stat(t, 440, 428, "PRECHARGE");
    drive = ui_stat(t, 776, 428, "DRIVE", A_R);
}

void scr_diag_update(const Telemetry& t) {
    static uint32_t lastUp = UINT32_MAX;
    static int lastFault = -1;
    if (!g_uiSlow) return;

    if (t.uptimeS != lastUp) {
        lastUp = t.uptimeS;
        lv_label_set_text_fmt(upCap, "UPTIME %02u:%02u", (unsigned)(t.uptimeS / 60), (unsigned)(t.uptimeS % 60));
    }

    // subsystems
    setState(0, t.booting ? "STARTING" : "RUN", C_MID);
    setState(1, t.invFault ? "FAULT" : (t.canStale ? "NO DATA" : "OK"), (t.invFault || t.canStale) ? C_RED : C_MID);
    setState(2, t.bmsOk ? "OK" : "FAULT", t.bmsOk ? C_MID : C_RED);
    setState(3, t.imdOk ? "OK" : "FAULT", t.imdOk ? C_MID : C_RED);
    setState(4, t.appsImplaus ? "IMPLAUSIBLE" : "PLAUSIBLE", t.appsImplaus ? C_RED : C_MID);
    setState(5, t.bppcCut ? "BPPC CUT" : "PLAUSIBLE", t.bppcCut ? C_RED : C_MID);
    const char* lim = t.limTemp ? "TEMPERATURE" : t.limPower ? "POWER" : t.limCurrent ? "CURRENT" : t.limRpm ? "RPM" : "NONE";
    setState(6, lim, (t.limTemp || t.limPower || t.limCurrent || t.limRpm) ? C_AMBER : C_MID);
    age[1].set(t.ageInvMs);
    age[2].set(t.ageBmsMs);
    age[3].set(t.ageImdMs);

    // raw sensors
    float diff = t.apps1Pct - t.apps2Pct;
    sens[0].set(t.apps1Pct, 1);
    sens[1].set(t.apps2Pct, 1);
    sens[2].set(diff < 0 ? -diff : diff, 1);
    sens[2].color(t.appsImplaus ? C_RED : C_FG);
    sens[3].set(t.brakePct, 1);
    sens[4].set(t.hvVolt);
    sens[5].set(t.lvVolt, 1);
    if (t.faultCode != lastFault) {
        lastFault = t.faultCode;
        lv_label_set_text_fmt(sens[6].l, "0x%02X", t.faultCode);
        sens[6].color(t.faultCode ? C_RED : C_FG);
    }

    // shutdown circuit: closed links up to the first open node
    bool closed = false;
    if (!t.sdcKnown) {
        chain.set(0, -1, C_RED);
        sdc.text("--");
        sdc.color(C_DIM);
    } else {
        int firstOpen = cfg::N_SDC;
        for (int i = 0; i < cfg::N_SDC; i++)
            if (!(t.sdcClosed & (1u << i))) { firstOpen = i; break; }
        closed = firstOpen == cfg::N_SDC;
        chain.set(firstOpen, closed ? -1 : firstOpen, C_RED);
        sdc.text(closed ? "CLOSED" : "OPEN");
        sdc.color(closed ? C_FG : C_RED);
    }
    bool tsOn = t.hvVolt > cfg::TS_ON_VOLT;
    ts.text(tsOn ? "ON" : "OFF");
    ts.color(tsOn ? C_FG : C_MID);
    pre.text(t.prechargeDone ? "DONE" : "--");
    pre.color(t.prechargeDone ? C_FG : C_MID);
    drive.text(t.driveEn ? "ENABLED" : "OFF");
    drive.color(t.driveEn ? C_FG : C_MID);
}
