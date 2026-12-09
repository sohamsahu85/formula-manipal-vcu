// STARTUP: the chain again, now as the boot sequence. The check in progress is
// the largest thing on screen. This screen only reports Telemetry::bootStep;
// it never decides readiness itself.
#include <stdio.h>
#include "ui_theme.h"

namespace {
lv_obj_t *root, *headCap, *hero, *sub, *mark[cfg::N_BOOT], *name[cfg::N_BOOT];
UiChain chain;
UiNum volt, cellMin, lv, elapsed;
int lastStep = -1, lastFail = -1;
bool shown = true;
int rowY(int i) { return 106 + i * 30; }
}  // namespace

void scr_startup_create(lv_obj_t* layer) {
    root = ui_rect(layer, 0, 0, UI_W, UI_H, C_BG);
    lv_obj_add_flag(root, LV_OBJ_FLAG_CLICKABLE);   // swallow touches while checks run

    ui_text(root, &font_b24, C_FG, UI_MARGIN, 38, "FORMULA MANIPAL", A_L, 3);
    ui_cap(root, 776, 38, "SYSTEM CHECK", A_R);

    headCap = ui_cap(root, UI_MARGIN, 96, "");
    hero = ui_text(root, &font_n120, C_FG, 20, 196, "");
    sub  = ui_text(root, &font_r24, C_MID, UI_MARGIN, 244, "", A_L, 2);

    for (int i = 0; i < cfg::N_BOOT; i++) {
        mark[i] = ui_rect(root, 588, rowY(i) - 13, 8, 8, C_OFF);
        lv_obj_set_style_border_color(mark[i], C_FG, 0);
        name[i] = ui_text(root, &font_b24, C_TOK, 608, rowY(i), cfg::BOOT_NAMES[i], A_L, 1);
    }

    chain.create(root, cfg::BOOT_NAMES, cfg::N_BOOT);

    volt    = ui_stat(root, UI_MARGIN, 428, "PACK  V");
    cellMin = ui_stat(root, 150, 428, "CELL MIN  V");
    lv      = ui_stat(root, 330, 428, "LV  V");
    elapsed = ui_stat(root, 776, 428, "ELAPSED  S", A_R, C_MID);
}

void scr_startup_update(const Telemetry& t) {
    if (t.booting != shown) {
        shown = t.booting;
        if (shown) lv_obj_clear_flag(root, LV_OBJ_FLAG_HIDDEN);
        else       lv_obj_add_flag(root, LV_OBJ_FLAG_HIDDEN);
    }
    if (!shown) return;

    volt.set(t.hvVolt);
    cellMin.set(t.cellMinV(), 2);
    lv.set(t.lvVolt, 1);
    elapsed.set(t.bootElapsedMs / 1000.0f, 1);

    int step = t.bootStep > cfg::N_BOOT ? cfg::N_BOOT : t.bootStep;
    if (step == lastStep && (int)t.bootFailed == lastFail) return;
    lastStep = step;
    lastFail = t.bootFailed;

    bool done = step >= cfg::N_BOOT;
    if (done) {
        // FS ready-to-drive action: brake held, then the start button
        lv_label_set_text_fmt(headCap, "ALL %d CHECKS PASSED", cfg::N_BOOT);
        lv_label_set_text_static(hero, "HOLD BRAKE");
        lv_label_set_text_static(sub, "THEN PRESS START");
    } else {
        lv_label_set_text_fmt(headCap, "CHECKING  %d OF %d", step + 1, cfg::N_BOOT);
        lv_label_set_text_static(hero, cfg::BOOT_NAMES[step]);
        lv_label_set_text_static(sub, t.bootFailed ? "CHECK FAILED" : cfg::BOOT_WAIT[step]);
    }
    lv_obj_set_style_text_color(sub, t.bootFailed ? C_RED : C_MID, 0);

    for (int i = 0; i < cfg::N_BOOT; i++) {
        bool isDone = i < step, isCur = i == step;
        lv_obj_set_style_bg_color(mark[i], isDone ? C_FG : C_OFF, 0);
        lv_obj_set_style_bg_opa(mark[i], isCur ? LV_OPA_TRANSP : LV_OPA_COVER, 0);
        lv_obj_set_style_border_width(mark[i], isCur ? 1 : 0, 0);
        lv_obj_set_style_text_color(name[i], (isDone || isCur) ? C_FG : C_TOK, 0);
    }
    chain.set(step, done ? -1 : step, t.bootFailed ? C_RED : C_FG);
}
