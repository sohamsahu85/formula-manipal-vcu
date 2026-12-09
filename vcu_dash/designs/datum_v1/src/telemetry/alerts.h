#pragma once
#include "telemetry.h"

// Picks the single most important thing to tell the driver. Pure function of
// the telemetry, no UI: the footer band just draws whatever this returns.
enum AlertLevel : uint8_t { ALERT_NONE, ALERT_LIMIT, ALERT_FAULT };

struct Alert {
    AlertLevel level;
    const char* msg;      // what is wrong
    const char* action;   // what the car is doing about it
};

Alert alert_evaluate(const Telemetry& t);
