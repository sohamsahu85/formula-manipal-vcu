// DATUM component kit. Everything is flat rectangles and labels: no arcs,
// no opacity blending, no images, so a redraw is a few solid fills.
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include "ui_theme.h"

lv_obj_t* ui_rect(lv_obj_t* p, int x, int y, int w, int h, lv_color_t c) {
    lv_obj_t* o = lv_obj_create(p);
    lv_obj_remove_style_all(o);
    lv_obj_set_pos(o, x, y);
    lv_obj_set_size(o, w, h);
    lv_obj_set_style_bg_color(o, c, 0);
    lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
    lv_obj_clear_flag(o, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_clear_flag(o, LV_OBJ_FLAG_SCROLLABLE);
    return o;
}

lv_obj_t* ui_text(lv_obj_t* p, const lv_font_t* f, lv_color_t c, int x, int baseline, const char* s,
                  UiAnchor a, int track) {
    lv_obj_t* l = lv_label_create(p);
    lv_label_set_text(l, s);
    lv_obj_set_style_text_font(l, f, 0);
    lv_obj_set_style_text_color(l, c, 0);
    if (track) lv_obj_set_style_text_letter_space(l, track, 0);
    int y = baseline - (f->line_height - f->base_line);
    if (a == A_L)      lv_obj_set_pos(l, x, y);
    else if (a == A_R) lv_obj_align(l, LV_ALIGN_TOP_RIGHT, x - UI_W, y);
    else               lv_obj_align(l, LV_ALIGN_TOP_MID, x - UI_W / 2, y);
    return l;
}

lv_color_t ui_limit_color(float v, float limit, lv_color_t nominal) {
    if (isnan(v)) return C_DIM;
    if (v >= limit) return C_RED;
    if (v >= limit * cfg::DERATE_FRACTION) return C_AMBER;
    return nominal;
}

void ui_datum_line(lv_obj_t* p, bool endStops) {
    ui_rect(p, UI_MARGIN, UI_DATUM_Y, UI_W - 2 * UI_MARGIN, 1, C_LINE);
    if (endStops) {
        ui_rect(p, UI_MARGIN, UI_DATUM_Y - 6, 1, 13, C_DIM);
        ui_rect(p, UI_AXIS_END, UI_DATUM_Y - 6, 1, 13, C_DIM);
    }
}

// ---- UiNum -------------------------------------------------------------------
void UiNum::set(float v, int decimals) {
    static const int32_t mul[] = {1, 10, 100};
    int32_t m = mul[decimals];
    int32_t s = isnan(v) ? INT32_MAX : (int32_t)lroundf(v * m);
    if (s == last_) return;
    last_ = s;
    str_ = nullptr;
    char b[20];
    if (s == INT32_MAX)      snprintf(b, sizeof b, "--");
    else if (decimals == 0)  snprintf(b, sizeof b, "%ld", (long)s);
    else {
        long a = labs((long)s);
        snprintf(b, sizeof b, "%s%ld.%0*ld", s < 0 ? "-" : "", a / m, decimals, a % m);
    }
    lv_label_set_text(l, b);
}

void UiNum::text(const char* s) {
    if (s == str_) return;
    str_ = s;
    last_ = INT32_MIN;
    lv_label_set_text_static(l, s);
}

void UiNum::color(lv_color_t c) {
    if (colSet_ && c.full == col_) return;
    colSet_ = true;
    col_ = c.full;
    lv_obj_set_style_text_color(l, c, 0);
}

UiNum ui_stat(lv_obj_t* p, int x, int baseline, const char* caption, UiAnchor a, lv_color_t c, const lv_font_t* f) {
    ui_cap(p, x, baseline - 52, caption, a);
    UiNum n;
    n.l = ui_text(p, f, c, x, baseline, "--", a);
    n.color(c);
    return n;
}

// ---- UiDigits ----------------------------------------------------------------
void UiDigits::create(lv_obj_t* p, const lv_font_t* f, lv_color_t c, int x, int baseline) {
    int w = 0;
    for (char d = '0'; d <= '9'; d++) {
        int g = lv_font_get_glyph_width(f, d, 0);
        if (g > w) w = g;
    }
    for (int i = 0; i < N; i++) {
        cell_[i] = ui_text(p, f, c, x + i * w, baseline, "");
        lv_obj_set_width(cell_[i], w);
        lv_obj_set_style_text_align(cell_[i], LV_TEXT_ALIGN_CENTER, 0);
        ch_[i] = 0;
    }
}

void UiDigits::set(int v) {
    if (v < 0) v = 0;
    if (v > 999) v = 999;
    if (v == last_) return;
    last_ = v;
    char s[N + 1];
    snprintf(s, sizeof s, "%d", v);
    int len = 0;
    while (s[len]) len++;
    for (int i = 0; i < N; i++) {
        char c = i < len ? s[i] : 0;
        if (c == ch_[i]) continue;
        ch_[i] = c;
        char one[2] = {c, 0};
        lv_label_set_text(cell_[i], one);
    }
}

// ---- UiBlade -----------------------------------------------------------------
namespace {
constexpr int BL_X = 24, BL_Y = 14, BL_PITCH = 16, BL_W = 14, BL_H = 26;
enum { SEG_REGEN_OFF, SEG_REGEN, SEG_OFF, SEG_ON, SEG_OVER_OFF, SEG_OVER };
lv_color_t segColor(uint8_t s) {
    switch (s) {
        case SEG_REGEN_OFF: return C_TEALOFF;
        case SEG_REGEN:     return C_TEAL;
        case SEG_ON:        return C_FG;
        case SEG_OVER_OFF:  return C_ZONE;
        case SEG_OVER:      return C_AMBER;
        default:            return C_OFF;
    }
}
}  // namespace

void UiBlade::create(lv_obj_t* p) {
    const int limitSeg = N_REGEN + (int)(cfg::POWER_LIMIT_KW / cfg::KW_PER_SEGMENT);
    for (int i = 0; i < N; i++) {
        st_[i] = i < N_REGEN ? SEG_REGEN_OFF : (i >= limitSeg ? SEG_OVER_OFF : SEG_OFF);
        seg_[i] = ui_rect(p, BL_X + i * BL_PITCH, BL_Y, BL_W, BL_H, segColor(st_[i]));
    }
    // zero and limit notches sit in the 2 px gaps
    ui_rect(p, BL_X + N_REGEN * BL_PITCH - 2, 8, 2, 38, C_FG);
    ui_rect(p, BL_X + limitSeg * BL_PITCH - 2, 8, 2, 38, C_FG);
    // scale: 6.4 px per kW from the shared zero
    static const int kws[] = {-25, 0, 20, 40, 60};
    static const char* txt[] = {"-25", "0", "20", "40", "60"};
    const float pxPerKw = BL_PITCH / cfg::KW_PER_SEGMENT;
    for (int i = 0; i < 5; i++) ui_cap(p, UI_AXIS_X + (int)(kws[i] * pxPerKw), 62, txt[i], A_M);
    char b[12];
    snprintf(b, sizeof b, "%d KW", (int)cfg::POWER_LIMIT_KW);
    ui_cap(p, UI_AXIS_X + (int)(cfg::POWER_LIMIT_KW * pxPerKw), 62, b, A_M);
}

void UiBlade::set(float kw) {
    const int limitSeg = N_REGEN + (int)(cfg::POWER_LIMIT_KW / cfg::KW_PER_SEGMENT);
    int n = (int)(fabsf(kw) / cfg::KW_PER_SEGMENT);
    for (int i = 0; i < N; i++) {
        uint8_t s;
        if (i < N_REGEN) s = (kw < 0 && i >= N_REGEN - n) ? SEG_REGEN : SEG_REGEN_OFF;
        else {
            bool lit = kw > 0 && i - N_REGEN < n;
            s = i >= limitSeg ? (lit ? SEG_OVER : SEG_OVER_OFF) : (lit ? SEG_ON : SEG_OFF);
        }
        if (s == st_[i]) continue;
        st_[i] = s;
        lv_obj_set_style_bg_color(seg_[i], segColor(s), 0);
    }
}

// ---- UiBar -------------------------------------------------------------------
void UiBar::create(lv_obj_t* p, int x0, int y, int h, lv_color_t c) {
    x0_ = x0;
    col_ = c.full;
    o_ = ui_rect(p, x0, y, 1, h, c);
    lv_obj_add_flag(o_, LV_OBJ_FLAG_HIDDEN);
    last_ = 0;
}

void UiBar::set(int px) {
    if (px == last_) return;
    bool wasHidden = last_ == 0;
    last_ = px;
    if (px == 0) { lv_obj_add_flag(o_, LV_OBJ_FLAG_HIDDEN); return; }
    lv_obj_set_x(o_, px > 0 ? x0_ : x0_ + px);
    lv_obj_set_width(o_, abs(px));
    if (wasHidden) lv_obj_clear_flag(o_, LV_OBJ_FLAG_HIDDEN);
}

void UiBar::color(lv_color_t c) {
    if (c.full == col_) return;
    col_ = c.full;
    lv_obj_set_style_bg_color(o_, c, 0);
}

// ---- UiChain -----------------------------------------------------------------
void UiChain::create(lv_obj_t* p, const char* const* names, int n) {
    n_ = n > MAX ? MAX : n;
    const int span = UI_W - 2 * UI_MARGIN;
    for (int i = 0; i < n_; i++) {
        int x = UI_MARGIN + i * span / n_, w = span / n_ - 4;
        link_[i] = ui_rect(p, x, UI_DATUM_Y - 4, w, 8, C_OFF);
        lv_obj_set_style_border_width(link_[i], 0, 0);
        cap_[i] = ui_cap(p, x, UI_DATUM_Y + 22, names[i], A_L, C_TOK);
    }
}

void UiChain::set(int done, int cur, lv_color_t curCol) {
    if (done == done_ && cur == cur_) return;
    done_ = done;
    cur_ = cur;
    for (int i = 0; i < n_; i++) {
        bool isDone = i < done, isCur = i == cur;
        lv_obj_set_style_bg_color(link_[i], isDone ? C_FG : C_OFF, 0);
        lv_obj_set_style_bg_opa(link_[i], isCur ? LV_OPA_TRANSP : LV_OPA_COVER, 0);
        lv_obj_set_style_border_width(link_[i], isCur ? 1 : 0, 0);
        lv_obj_set_style_border_color(link_[i], curCol, 0);
        lv_obj_set_style_text_color(cap_[i], isCur ? curCol : (isDone ? C_DIM : C_TOK), 0);
    }
}
