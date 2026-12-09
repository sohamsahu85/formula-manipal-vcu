#include <Arduino.h>
#include <lvgl.h>
#include "board/board.h"
#include "ui/ui_theme.h"

void setup() {
    Serial.begin(115200);
    delay(300);
    Serial.println("\n=== Formula Manipal dashboard ===");
    board_init();
    ui_init();
    Serial.println("[main] UI up");
}

void loop() {
    lv_timer_handler();
    delay(4);
}
