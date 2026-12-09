// Footer: lives on the top layer so it is identical on every screen.
// Nominal: drive state, node liveness, LV, page ticks.
// Alert: one opaque band covers all of that, amber for a limit, red for a fault.
#include <stdio.h>
#include "ui_theme.h"

namespace {
constexpr int NTOK = 6, NPAGE = 5;
const char* TOK[NTOK] = {"BMS", "IMD", "INV", "CAN", "APPS", "BRK"};

lv_obj_t *block, *blockLbl, *tokSq[NTOK], *lvLbl, *tick[NPAGE], *band, *bandMsg, *bandAct;
int lastState = -1, lastPage = -1, lastLevel = -1, lastLv = INT32_MIN, lastTok = -1;
const char *lastMsg = nullptr, *lastAct = nullptr;
}  // namespace

void ui_footer_create(lv_obj_t* layer) {
    block = ui_rect(layer, UI_MARGIN, 450, 180, 26, C_FG);
    lv_obj_set_style_border_color(block, C_FG, 0);
    blockLbl = lv_label_create(block);
    lv_obj_set_style_text_font(blockLbl, &font_b24, 0);
    lv_obj_set_style_text_letter_space(blockLbl, 2, 0);
    lv_obj_center(blockLbl);

    for (int i = 0; i < NTOK; i++) {
        tokSq[i] = ui_rect(layer, 224 + i * 62, 460, 6, 6, C_OFF);
        ui_cap(layer, 236 + i * 62, 468, TOK[i]);
    }
    lvLbl = ui_cap(layer, 694, 468, "LV -- V", A_R);
    for (int i = 0; i < NPAGE; i++) tick[i] = ui_rect(layer, 710 + i * 14, 462, 10, 3, C_TOK);

    band = ui_rect(layer, 0, UI_FOOTER_Y, UI_W, UI_H - UI_FOOTER_Y, C_AMBER);
    bandMsg = ui_text(band, &font_b24, C_BG, UI_MARGIN, 26, "", A_L, 2);
    bandAct = ui_text(band, &font_b24, C_BG, 776, 26, "", A_R, 2);
    lv_obj_add_flag(band, LV_OBJ_FLAG_HIDDEN);
}

void ui_footer_update(const Telemetry& t, const Alert& a, int page) {
    // drive state: solid block only when the VCU says ready to drive
    int st = t.booting ? (t.bootStep >= cfg::N_BOOT ? 1 : 0) : (t.r2d ? 2 : 3);
    if (st != lastState) {
        lastState = st;
        static const char* txt[] = {"CHECKING", "TS ACTIVE", "READY TO DRIVE", "NOT READY"};
        bool solid = st == 2;
        lv_label_set_text_static(blockLbl, txt[st]);
        lv_obj_set_style_bg_opa(block, solid ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
        lv_obj_set_style_border_width(block, solid ? 0 : 1, 0);
        lv_obj_set_style_text_color(blockLbl, solid ? C_BG : C_FG, 0);
    }

    // liveness squares: lit = heard from recently and happy
    int tok = (t.bmsOk && t.ageBmsMs < 500) | (t.imdOk && t.ageImdMs < 500) << 1 | (!t.invFault && !t.canStale) << 2 |
              (!t.canStale) << 3 | (!t.appsImplaus) << 4 | (!t.bppcCut) << 5;
    if (tok != lastTok) {
        for (int i = 0; i < NTOK; i++)
            if (lastTok < 0 || ((tok ^ lastTok) >> i & 1))
                lv_obj_set_style_bg_color(tokSq[i], (tok >> i & 1) ? C_MID : C_OFF, 0);
        lastTok = tok;
    }

    int lv = isnan(t.lvVolt) ? -1 : (int)(t.lvVolt * 10 + 0.5f);
    if (lv != lastLv) {
        lastLv = lv;
        if (lv < 0) lv_label_set_text_static(lvLbl, "LV -- V");
        else        lv_label_set_text_fmt(lvLbl, "LV %d.%d V", lv / 10, lv % 10);
    }

    if (page != lastPage) {
        for (int i = 0; i < NPAGE; i++) lv_obj_set_style_bg_color(tick[i], i == page ? C_FG : C_TOK, 0);
        lastPage = page;
    }

    if (a.level != lastLevel || a.msg != lastMsg || a.action != lastAct) {
        lastLevel = a.level;
        lastMsg = a.msg;
        lastAct = a.action;
        if (a.level == ALERT_NONE) {
            lv_obj_add_flag(band, LV_OBJ_FLAG_HIDDEN);
        } else {
            lv_obj_set_style_bg_color(band, a.level == ALERT_FAULT ? C_RED : C_AMBER, 0);
            lv_label_set_text_static(bandMsg, a.msg);
            lv_label_set_text_static(bandAct, a.action);
            lv_obj_clear_flag(band, LV_OBJ_FLAG_HIDDEN);
        }
    }
}
