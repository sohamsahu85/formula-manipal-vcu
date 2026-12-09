#include "board.h"
#include <Arduino.h>
#include <Wire.h>
#include <lvgl.h>
#include "esp_heap_caps.h"
#include "esp_lcd_panel_ops.h"
#include "esp_lcd_panel_rgb.h"

namespace {

constexpr int LCD_W = 800, LCD_H = 480;
constexpr int PIN_SDA = 8, PIN_SCL = 9, PIN_TP_INT = 4;

// CH422G I/O expander (I2C). Bit n of the output byte = EXIOn.
constexpr uint8_t CH422_SYS = 0x24;   // system config: bit0 = IO outputs on
constexpr uint8_t CH422_OUT = 0x38;   // IO0..7 output register
constexpr uint8_t EX_TP_RST = 1 << 1;
constexpr uint8_t EX_BL     = 1 << 2;
constexpr uint8_t EX_LCD_RST = 1 << 3;
constexpr uint8_t EX_SD_CS  = 1 << 4;   // keep high (deselected)
// EXIO5 = USB_SEL: keep LOW so the USB-C port stays on the ESP32 (not CAN).

uint8_t exOut = EX_SD_CS;
esp_lcd_panel_handle_t panel = nullptr;
uint8_t gtAddr = 0;

void exWrite(uint8_t v) {
    exOut = v;
    Wire.beginTransmission(CH422_OUT);
    Wire.write(v);
    Wire.endTransmission();
}

bool gtRead(uint16_t reg, uint8_t* buf, size_t n) {
    Wire.beginTransmission(gtAddr);
    Wire.write(reg >> 8);
    Wire.write(reg & 0xFF);
    if (Wire.endTransmission(false) != 0) return false;
    if (Wire.requestFrom((int)gtAddr, (int)n) != (int)n) return false;
    for (size_t i = 0; i < n; i++) buf[i] = Wire.read();
    return true;
}

void gtWrite8(uint16_t reg, uint8_t v) {
    Wire.beginTransmission(gtAddr);
    Wire.write(reg >> 8);
    Wire.write(reg & 0xFF);
    Wire.write(v);
    Wire.endTransmission();
}

bool i2cProbe(uint8_t a) {
    Wire.beginTransmission(a);
    return Wire.endTransmission() == 0;
}

void initExpanderAndTouch() {
    Wire.begin(PIN_SDA, PIN_SCL, 400000);

    Wire.beginTransmission(CH422_SYS);
    Wire.write(0x01);                       // IO0..7 as push-pull outputs
    Wire.endTransmission();

    // Reset both chips. INT low while TP_RST rises selects GT911 address 0x14.
    pinMode(PIN_TP_INT, OUTPUT);
    digitalWrite(PIN_TP_INT, LOW);
    exWrite(EX_SD_CS);                      // TP_RST, LCD_RST, BL all low
    delay(20);
    exWrite(EX_SD_CS | EX_LCD_RST);         // LCD out of reset
    delay(5);
    exWrite(EX_SD_CS | EX_LCD_RST | EX_TP_RST);   // touch out of reset
    delay(60);
    pinMode(PIN_TP_INT, INPUT);
    delay(60);

    if (i2cProbe(0x14))      gtAddr = 0x14;
    else if (i2cProbe(0x5D)) gtAddr = 0x5D;
    Serial.printf("[board] GT911 %s (addr 0x%02X)\n", gtAddr ? "found" : "NOT FOUND", gtAddr);
}

void initPanel() {
    esp_lcd_rgb_panel_config_t cfg = {};
    cfg.timings.pclk_hz = 16 * 1000 * 1000;
    cfg.timings.h_res = LCD_W;
    cfg.timings.v_res = LCD_H;
    cfg.timings.hsync_pulse_width = 4;
    cfg.timings.hsync_back_porch = 8;
    cfg.timings.hsync_front_porch = 8;
    cfg.timings.vsync_pulse_width = 4;
    cfg.timings.vsync_back_porch = 8;
    cfg.timings.vsync_front_porch = 8;
    cfg.timings.flags.pclk_active_neg = 1;
    cfg.data_width = 16;
    cfg.psram_trans_align = 64;
    cfg.hsync_gpio_num = 46;
    cfg.vsync_gpio_num = 3;
    cfg.de_gpio_num = 5;
    cfg.pclk_gpio_num = 7;
    cfg.disp_gpio_num = -1;
    // data pins LSB first: B3..B7, G2..G7, R3..R7
    const int pins[16] = {14, 38, 18, 17, 10, 39, 0, 45, 48, 47, 21, 1, 2, 42, 41, 40};
    for (int i = 0; i < 16; i++) cfg.data_gpio_nums[i] = pins[i];
    cfg.flags.fb_in_psram = 1;

    ESP_ERROR_CHECK(esp_lcd_new_rgb_panel(&cfg, &panel));
    ESP_ERROR_CHECK(esp_lcd_panel_reset(panel));
    ESP_ERROR_CHECK(esp_lcd_panel_init(panel));
}

// ---- LVGL glue -------------------------------------------------------------
lv_disp_draw_buf_t drawBuf;
lv_disp_drv_t dispDrv;
lv_indev_drv_t indevDrv;

void flushCb(lv_disp_drv_t* d, const lv_area_t* a, lv_color_t* px) {
    esp_lcd_panel_draw_bitmap(panel, a->x1, a->y1, a->x2 + 1, a->y2 + 1, px);
    lv_disp_flush_ready(d);
}

// render statistics, accumulated between board_perf() calls
uint32_t perfFrames = 0, perfMs = 0, perfPx = 0, perfMaxMs = 0;
void monitorCb(lv_disp_drv_t*, uint32_t ms, uint32_t px) {
    perfFrames++;
    perfMs += ms;
    perfPx += px;
    if (ms > perfMaxMs) perfMaxMs = ms;
}

void touchCb(lv_indev_drv_t*, lv_indev_data_t* data) {
    static int16_t lx = 0, ly = 0;
    static bool pressed = false;
    if (gtAddr) {
        uint8_t st;
        if (gtRead(0x814E, &st, 1) && (st & 0x80)) {
            uint8_t n = st & 0x0F;
            if (n > 0) {
                uint8_t p[4];
                if (gtRead(0x8150, p, 4)) {
                    lx = (int16_t)(p[0] | (p[1] << 8));
                    ly = (int16_t)(p[2] | (p[3] << 8));
                    if (lx >= LCD_W) lx = LCD_W - 1;
                    if (ly >= LCD_H) ly = LCD_H - 1;
                    pressed = true;
                }
            } else {
                pressed = false;
            }
            gtWrite8(0x814E, 0);
        }
    }
    data->point.x = lx;
    data->point.y = ly;
    data->state = pressed ? LV_INDEV_STATE_PR : LV_INDEV_STATE_REL;
}

void initLvgl() {
    lv_init();
    // One draw buffer in fast internal RAM. The flush is a synchronous copy, so a
    // second buffer would never be used; spending the same RAM on one taller
    // buffer halves the number of strips LVGL has to render per redraw.
    size_t lines = 80;
    lv_color_t* b1 = (lv_color_t*)heap_caps_malloc(LCD_W * lines * sizeof(lv_color_t), MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    if (!b1) {
        lines = 40;
        b1 = (lv_color_t*)heap_caps_malloc(LCD_W * lines * sizeof(lv_color_t), MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    }
    if (!b1) b1 = (lv_color_t*)heap_caps_malloc(LCD_W * lines * sizeof(lv_color_t), MALLOC_CAP_SPIRAM);
    Serial.printf("[board] draw buffer: %u lines\n", (unsigned)lines);
    lv_disp_draw_buf_init(&drawBuf, b1, nullptr, LCD_W * lines);

    lv_disp_drv_init(&dispDrv);
    dispDrv.hor_res = LCD_W;
    dispDrv.ver_res = LCD_H;
    dispDrv.flush_cb = flushCb;
    dispDrv.draw_buf = &drawBuf;
    dispDrv.monitor_cb = monitorCb;
    lv_disp_drv_register(&dispDrv);

    lv_indev_drv_init(&indevDrv);
    indevDrv.type = LV_INDEV_TYPE_POINTER;
    indevDrv.read_cb = touchCb;
    lv_indev_drv_register(&indevDrv);
}

}  // namespace

void board_init() {
    Serial.printf("[board] PSRAM: %u bytes, free heap: %u\n", (unsigned)ESP.getPsramSize(), (unsigned)ESP.getFreeHeap());
    initExpanderAndTouch();
    initPanel();
    initLvgl();
}

BoardPerf board_perf() {
    BoardPerf p = {perfFrames, perfMs, perfPx, perfMaxMs};
    perfFrames = perfMs = perfPx = perfMaxMs = 0;
    return p;
}

// Called by main after the first UI frame is ready so the panel never shows garbage.
void board_backlight_on() {
    exWrite(exOut | EX_BL);
}
