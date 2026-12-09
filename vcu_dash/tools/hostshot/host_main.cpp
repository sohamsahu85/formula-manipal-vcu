// Renders the real UI code on a PC into raw RGB frames (no hardware, no SDL).
// LVGL draws into a memory framebuffer; a fake clock steps the simulator.
#include <Arduino.h>
#include <lvgl.h>
#include <stdio.h>
#include <string.h>
#include "board/board.h"
#include "telemetry/sim_source.h"
#include "ui/ui_theme.h"

static uint32_t g_ms = 1;
uint32_t millis(void) { return g_ms; }
void delay(uint32_t) {}
HostSerial Serial;
void board_init() {}
void board_backlight_on() {}
BoardPerf board_perf() { return {0, 0, 0, 0}; }

static lv_color_t fb[800 * 480], drawBuf[800 * 480];
static void flush(lv_disp_drv_t* d, const lv_area_t* a, lv_color_t* px) {
    for (int y = a->y1; y <= a->y2; y++)
        for (int x = a->x1; x <= a->x2; x++) fb[y * 800 + x] = *px++;
    lv_disp_flush_ready(d);
}
static void run(uint32_t ms) {
    for (uint32_t i = 0; i < ms; i += 5) { g_ms += 5; lv_timer_handler(); }
}
static void shot(const char* name) {
    char path[128];
    snprintf(path, sizeof path, "out/%s.rgb", name);
    FILE* f = fopen(path, "wb");
    for (int i = 0; i < 800 * 480; i++) {
        uint32_t c = lv_color_to32(fb[i]);
        uint8_t rgb[3] = {(uint8_t)(c >> 16), (uint8_t)(c >> 8), (uint8_t)c};
        fwrite(rgb, 1, 3, f);
    }
    fclose(f);
    printf("wrote %s\n", path);
}
static void page(int p) {
    ui_show_page(p);
    run(200);
}

int main() {
    lv_init();
    static lv_disp_draw_buf_t db;
    lv_disp_draw_buf_init(&db, drawBuf, nullptr, 800 * 480);
    static lv_disp_drv_t drv;
    lv_disp_drv_init(&drv);
    drv.hor_res = 800; drv.ver_res = 480; drv.flush_cb = flush; drv.draw_buf = &db;
    lv_disp_drv_register(&drv);

    ui_init();
    run(2000); shot("5a_startup_checking");
    run(1700); shot("5b_startup_ready");

    g_sim.manual = true; g_sim.pedal = 62;
    run(14000);
    page(0); shot("1a_race");
    page(1); shot("2a_energy");
    page(2); run(1000); shot("3a_health");
    page(3); shot("4a_diag");
    page(4); shot("6_sim");

    g_sim.pedal = 0; g_sim.brake = 30; page(1); run(300); shot("2b_energy_regen");
    page(0); shot("1c_race_regen");
    g_sim.brake = 0; g_sim.pedal = 44; g_sim.forceHeat = true; run(12000);
    page(0); shot("1b_race_derate");
    page(2); run(1000); shot("3b_health_derate");
    g_sim.forceHeat = false; g_sim.forceInv = true; run(500);
    page(3); shot("4b_diag_inv_fault");
    return 0;
}
