// HEALTH: every temperature on one scale with its own limit notch, so headroom
// is a length the eye can compare. Below the datum line: all cells as deviation
// from the pack mean.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "ui_theme.h"

namespace {
constexpr float T_SCALE_MAX = 120.0f;
int tempX(float t) {
    if (t < 0) t = 0;
    if (t > T_SCALE_MAX) t = T_SCALE_MAX;
    return UI_AXIS_X + (int)(t * (UI_AXIS_END - UI_AXIS_X) / T_SCALE_MAX);
}

struct Row {
    const char* name;
    float limit;
    UiNum val, margin;
    UiBar bar;
    lv_obj_t* cap;
    uint16_t capCol;
};
Row rows[4] = {
    {"MOTOR", cfg::T_MOTOR_LIMIT}, {"INV", cfg::T_INV_LIMIT},
    {"COOLANT", cfg::T_COOLANT_LIMIT}, {"PACK", cfg::T_PACK_LIMIT},
};

constexpr int CS_X = UI_AXIS_X, CS_Y = 412, CS_HALF = 22, CS_PITCH = 480 / cfg::N_CELLS;
lv_obj_t* cell[cfg::N_CELLS];
int8_t cellH[cfg::N_CELLS];
UiNum delta, lv;
lv_obj_t *busCap, *insCap, *mmCap;
char busTxt[64], insTxt[64], mmTxt[40];

void setIfChanged(lv_obj_t* l, char* cache, size_t n, const char* s) {
    if (strcmp(cache, s) == 0) return;
    strncpy(cache, s, n - 1);
    cache[n - 1] = 0;
    lv_label_set_text(l, s);
}
}  // namespace

void scr_health_create(lv_obj_t* t) {
    ui_text(t, &font_b24, C_FG, UI_MARGIN, 38, "HEALTH", A_L, 3);
    ui_cap(t, 776, 38, "MARGIN TO LIMIT", A_R);
    char b[48];
    for (int d = 0; d <= (int)T_SCALE_MAX; d += 20) {
        snprintf(b, sizeof b, d ? "%d" : "%d " S_DEG "C", d);
        ui_cap(t, tempX(d), 62, b, A_M);
    }

    for (int i = 0; i < 4; i++) {
        Row& r = rows[i];
        int base = 132 + i * 52, xl = tempX(r.limit), xz = tempX(r.limit * cfg::DERATE_FRACTION);
        r.cap = ui_cap(t, UI_MARGIN, base - 16, r.name);
        r.capCol = C_DIM.full;
        r.val.l = ui_text(t, &font_n56, C_FG, 186, base, "--", A_R);
        ui_rect(t, UI_AXIS_X, base - 20, xl - UI_AXIS_X, 1, C_LINE);
        ui_rect(t, xz, base - 24, xl - xz, 8, C_ZONE);              // derating zone
        r.bar.create(t, UI_AXIS_X, base - 24, 8, C_MID);
        ui_rect(t, xl - 1, base - 34, 2, 28, C_DIM);                // limit notch
        snprintf(b, sizeof b, "%d", (int)r.limit);
        ui_cap(t, xl + 8, base - 28, b);   // above the bar so an over-limit bar never covers it
        r.margin.l = ui_text(t, &font_b24, C_MID, 776, base - 10, "--", A_R);
    }

    ui_datum_line(t, false);
    busCap = ui_cap(t, UI_MARGIN, 344, "");
    insCap = ui_cap(t, 776, 344, "", A_R);
    busTxt[0] = insTxt[0] = mmTxt[0] = 0;

    delta = ui_stat(t, UI_MARGIN, 428, "CELL SPREAD  MV");
    snprintf(b, sizeof b, "%d CELLS  " S_DOT "  " S_PM "%d MV FROM MEAN", cfg::N_CELLS, cfg::CELL_DEV_FULLSCALE_MV);
    ui_cap(t, CS_X, 376, b);
    mmCap = ui_cap(t, CS_X + 480, 376, "", A_R);
    ui_rect(t, CS_X, CS_Y, 480, 1, C_LINE);
    for (int i = 0; i < cfg::N_CELLS; i++) {
        cell[i] = ui_rect(t, CS_X + i * CS_PITCH, CS_Y, CS_PITCH - 1, 1, C_MID);
        cellH[i] = 0;
    }
    lv = ui_stat(t, 776, 428, "LV  V", A_R, C_MID);
}

void scr_health_update(const Telemetry& t) {
    static uint8_t slow = 0;
    static int lastMinIdx = -1;
    if (!g_uiSlow) return;
    float temps[4] = {t.tempMotor, t.tempInv, t.tempCoolant, t.packTmax()};

    for (int i = 0; i < 4; i++) {
        Row& r = rows[i];
        float v = temps[i];
        lv_color_t c = ui_limit_color(v, r.limit, C_MID);
        bool hot = !isnan(v) && v >= r.limit * cfg::DERATE_FRACTION;
        r.val.set(v);
        r.val.color(hot ? c : C_FG);
        r.bar.set(isnan(v) ? 0 : tempX(v) - UI_AXIS_X);
        r.bar.color(c);
        r.margin.set(isnan(v) ? NAN : r.limit - v);
        r.margin.color(c);
        lv_color_t cc = hot ? c : C_DIM;
        if (cc.full != r.capCol) {
            r.capCol = cc.full;
            lv_obj_set_style_text_color(r.cap, cc, 0);
        }
    }
    lv.set(t.lvVolt, 1);

    // everything below changes slowly: refresh at about 2 Hz
    if (++slow < 5) return;
    slow = 0;

    char b[64];
    snprintf(b, sizeof b, "CAN %s   " S_DOT "   INV %u MS   " S_DOT "   BMS %u MS", t.canStale ? "LOST" : "OK",
             t.ageInvMs, t.ageBmsMs);
    setIfChanged(busCap, busTxt, sizeof busTxt, b);
    snprintf(b, sizeof b, "INSULATION %s   " S_DOT "   FAULT CODE 0x%02X", t.imdOk ? "OK" : "FAULT", t.faultCode);
    setIfChanged(insCap, insTxt, sizeof insTxt, b);

    if (!t.cellsValid) {
        delta.set(NAN);
        return;
    }
    uint32_t sum = 0;
    int minIdx = 0, maxIdx = 0;
    for (int i = 0; i < cfg::N_CELLS; i++) {
        sum += t.cellMv[i];
        if (t.cellMv[i] < t.cellMv[minIdx]) minIdx = i;
        if (t.cellMv[i] > t.cellMv[maxIdx]) maxIdx = i;
    }
    int mean = (int)(sum / cfg::N_CELLS);
    for (int i = 0; i < cfg::N_CELLS; i++) {
        int d = (int)t.cellMv[i] - mean;
        int h = abs(d) * CS_HALF / cfg::CELL_DEV_FULLSCALE_MV;
        if (h < 1) h = 1;
        if (h > CS_HALF) h = CS_HALF;
        int8_t sh = (int8_t)(d >= 0 ? h : -h);
        if (sh == cellH[i]) continue;
        cellH[i] = sh;
        lv_obj_set_y(cell[i], d >= 0 ? CS_Y - h : CS_Y + 1);
        lv_obj_set_height(cell[i], h);
    }
    if (minIdx != lastMinIdx) {   // the weakest cell is the one to find
        if (lastMinIdx >= 0) lv_obj_set_style_bg_color(cell[lastMinIdx], C_MID, 0);
        lv_obj_set_style_bg_color(cell[minIdx], C_FG, 0);
        lastMinIdx = minIdx;
    }
    int lo = t.cellMv[minIdx], hi = t.cellMv[maxIdx];
    delta.set((float)(hi - lo));
    snprintf(b, sizeof b, "MIN %d.%02d   MAX %d.%02d V", lo / 1000, lo % 1000 / 10, hi / 1000, hi % 1000 / 10);
    setIfChanged(mmCap, mmTxt, sizeof mmTxt, b);
}
