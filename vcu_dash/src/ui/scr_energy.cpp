// ENERGY: the blade stays put; below it the question changes from how fast to how far.
// Datum line = energy ledger for the session. Right block = temperature range per segment.
#include <stdio.h>
#include "ui_theme.h"

const char* ui_regen_name(uint8_t level);

namespace {
constexpr int CH_X = 538, CH_TOP = 116, CH_BOT = 290, CH_W = 22;   // segment chart
constexpr float CH_TMIN = 20.0f;

UiBlade blade;
UiNum soc, left, range, volt, amp, power, regen, use, cellMin, packMin, packMax;
UiBar out, in;
lv_obj_t *outCap, *inCap, *col[cfg::N_SEGMENTS], *hotLbl;
int colTop[cfg::N_SEGMENTS], colBot[cfg::N_SEGMENTS];

int tempY(float t) {
    float pxPerDeg = (CH_BOT - CH_TOP) / (cfg::T_PACK_LIMIT - CH_TMIN);
    int y = CH_BOT - (int)((t - CH_TMIN) * pxPerDeg);
    return y < CH_TOP ? CH_TOP : (y > CH_BOT ? CH_BOT : y);
}
int colX(int i) { return CH_X + i * 240 / cfg::N_SEGMENTS; }
}  // namespace

void scr_energy_create(lv_obj_t* t) {
    blade.create(t);

    ui_cap(t, UI_MARGIN, 96, "SOC  %");
    soc.l = ui_text(t, &font_n120, C_FG, 20, 196, "--");
    left  = ui_stat(t, 200, 196, "LEFT  KWH");
    range = ui_stat(t, 330, 196, "RANGE  KM");
    volt  = ui_stat(t, UI_MARGIN, 290, "PACK  V");
    amp   = ui_stat(t, 200, 290, "PACK  A");
    power = ui_stat(t, 330, 290, "POWER  KW");

    // segment temperature ranges: one column per segment, coldest to hottest cell
    ui_cap(t, 776, 96, "PACK TEMP " S_DEG "C  BY SEGMENT", A_R);
    ui_rect(t, 528, CH_TOP, 248, 1, lv_color_hex(0x6B4E0C));   // limit
    ui_rect(t, 528, (CH_TOP + CH_BOT) / 2, 248, 1, C_LINE);
    ui_rect(t, 528, CH_BOT, 248, 1, C_LINE);
    char b[40];
    snprintf(b, sizeof b, "%d", (int)cfg::T_PACK_LIMIT);
    ui_cap(t, 518, CH_TOP + 5, b, A_R, lv_color_hex(0xA87A10));
    snprintf(b, sizeof b, "%d", (int)((cfg::T_PACK_LIMIT + CH_TMIN) / 2));
    ui_cap(t, 518, (CH_TOP + CH_BOT) / 2 + 5, b, A_R);
    snprintf(b, sizeof b, "%d", (int)CH_TMIN);
    ui_cap(t, 518, CH_BOT + 5, b, A_R);
    for (int i = 0; i < cfg::N_SEGMENTS; i++) {
        col[i] = ui_rect(t, colX(i), CH_BOT - 2, CH_W, 2, C_MID);
        lv_obj_add_flag(col[i], LV_OBJ_FLAG_HIDDEN);
        colTop[i] = colBot[i] = -1;
        snprintf(b, sizeof b, "S%d", i + 1);
        ui_cap(t, colX(i) + CH_W / 2, 308, b, A_M);
    }
    hotLbl = ui_text(t, &font_cap, C_FG, CH_X, CH_TOP, "", A_M);

    // ledger: deployed grows right against pack capacity, recovered grows left
    ui_datum_line(t, true);
    out.create(t, UI_AXIS_X, UI_DATUM_Y - 4, 8, C_FG);
    in.create(t, UI_AXIS_X, UI_DATUM_Y - 4, 8, C_TEAL);
    inCap  = ui_cap(t, UI_MARGIN, 344, "RECOVERED  --", A_L, C_TEAL);
    outCap = ui_cap(t, UI_AXIS_END, 344, "DEPLOYED  --", A_R);

    regen   = ui_stat(t, UI_MARGIN, 428, "REGEN", A_L, C_TEAL);
    use     = ui_stat(t, 150, 428, "USE  WH/KM");
    cellMin = ui_stat(t, 300, 428, "CELL MIN  V");
    packMin = ui_stat(t, 660, 428, "PACK MIN " S_DEG "C", A_R, C_MID);
    packMax = ui_stat(t, 776, 428, "PACK MAX " S_DEG "C", A_R, C_MID);
}

void scr_energy_update(const Telemetry& t) {
    static int lastOut = -1, lastIn = -1, lastHot = -1, lastHotY = -1, lastHotT = -999;

    blade.set(t.powerKw);
    if (!g_uiSlow) return;
    soc.set(t.socPct);
    left.set(t.energyLeftKwh, 2);
    range.set(t.rangeKm);
    volt.set(t.hvVolt);
    bool rg = t.powerKw < -0.05f;
    amp.set(t.dcAmp);
    amp.color(rg ? C_TEAL : C_FG);
    power.set(t.powerKw, 1);
    power.color(rg ? C_TEAL : C_FG);

    // segment columns
    int hot = -1;
    for (int i = 0; i < cfg::N_SEGMENTS; i++) {
        if (isnan(t.segTmax[i]) || isnan(t.segTmin[i])) continue;
        if (hot < 0 || t.segTmax[i] > t.segTmax[hot]) hot = i;
        int top = tempY(t.segTmax[i]), bot = tempY(t.segTmin[i]);
        if (bot - top < 2) top = bot - 2;
        if (top == colTop[i] && bot == colBot[i]) continue;
        if (colTop[i] < 0) lv_obj_clear_flag(col[i], LV_OBJ_FLAG_HIDDEN);
        colTop[i] = top;
        colBot[i] = bot;
        lv_obj_set_y(col[i], top);
        lv_obj_set_height(col[i], bot - top);
    }
    if (hot >= 0) {
        int ht = (int)(t.segTmax[hot] + 0.5f);
        if (hot != lastHot) {
            if (lastHot >= 0) lv_obj_set_style_bg_color(col[lastHot], C_MID, 0);
            lv_obj_set_style_bg_color(col[hot], ui_limit_color(t.segTmax[hot], cfg::T_PACK_LIMIT, C_FG), 0);
        }
        if (hot != lastHot || colTop[hot] != lastHotY || ht != lastHotT) {
            lastHot = hot;
            lastHotY = colTop[hot];
            lastHotT = ht;
            lv_label_set_text_fmt(hotLbl, "%d", ht);
            lv_obj_align(hotLbl, LV_ALIGN_TOP_MID, colX(hot) + CH_W / 2 - UI_W / 2, colTop[hot] - 20);
        }
    }

    // ledger
    int o = isnan(t.energyOutKwh) ? -1 : (int)(t.energyOutKwh * 100 + 0.5f);
    int n = isnan(t.energyInKwh) ? -1 : (int)(t.energyInKwh * 100 + 0.5f);
    const float pxPerKwh = (UI_AXIS_END - UI_AXIS_X) / cfg::PACK_KWH;
    if (o != lastOut && o >= 0) {
        lastOut = o;
        int px = (int)(t.energyOutKwh * pxPerKwh);
        out.set(px > UI_AXIS_END - UI_AXIS_X ? UI_AXIS_END - UI_AXIS_X : px);
        char b[48];
        snprintf(b, sizeof b, "DEPLOYED  %d.%02d OF %d.%d KWH", o / 100, o % 100, (int)cfg::PACK_KWH,
                 (int)(cfg::PACK_KWH * 10) % 10);
        lv_label_set_text(outCap, b);
    }
    if (n != lastIn && n >= 0) {
        lastIn = n;
        int px = (int)(t.energyInKwh * pxPerKwh);
        in.set(-(px > UI_AXIS_X - UI_MARGIN ? UI_AXIS_X - UI_MARGIN : px));
        lv_label_set_text_fmt(inCap, "RECOVERED  %d.%02d KWH", n / 100, n % 100);
    }

    regen.text(ui_regen_name(t.regenLevel));
    regen.color(t.regenLevel ? C_TEAL : C_DIM);
    use.set(t.whPerKm);
    cellMin.set(t.cellMinV(), 2);
    float lo = t.packTmin(), hi = t.packTmax();
    packMin.set(lo);
    packMax.set(hi);
    packMax.color(ui_limit_color(hi, cfg::T_PACK_LIMIT, C_MID));
}
