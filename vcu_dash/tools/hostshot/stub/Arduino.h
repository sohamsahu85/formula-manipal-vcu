// Host stand-in for Arduino.h: just enough for the UI code to build on a PC.
#pragma once
#include <stdint.h>
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif
uint32_t millis(void);
void delay(uint32_t ms);
#ifdef __cplusplus
}
#include <stdarg.h>
#include <stdio.h>
struct HostSerial {
    void begin(int) {}
    void println(const char*) {}
    void printf(const char*, ...) {}
};
extern HostSerial Serial;
#endif
