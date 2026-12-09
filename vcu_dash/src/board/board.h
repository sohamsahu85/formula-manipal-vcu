#pragma once

// Waveshare ESP32-S3-Touch-LCD-4.3B bring-up: I2C, CH422G expander, RGB panel,
// GT911 touch, and the LVGL display/input drivers. Call once from setup().
void board_init();

// Turn the backlight on (it is on/off only on this board). Call after the first UI frame.
void board_backlight_on();

// Render statistics since the previous call: frames drawn, total and worst
// render time, pixels redrawn. Reading resets the counters.
struct BoardPerf { unsigned long frames, ms, px, maxMs; };
BoardPerf board_perf();
