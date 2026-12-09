#pragma once
#include <stdint.h>

// Everything the UI is allowed to know about the car. The UI only reads this;
// swap SimSource for a CAN/UART source later without touching any UI code.
struct Telemetry {
    float speedKph   = 0;
    float rpm        = 0;
    float hvVolt     = 0;
    float dcAmp      = 0;
    float acAmp      = 0;
    float tempMotor  = 0;
    float tempInv    = 0;
    float apps1Pct   = 0;
    float apps2Pct   = 0;
    float brakePct   = 0;
    float torquePct  = 0;   // final torque command after cuts
    float powerKw    = 0;
    float socPct     = 100;
    uint8_t faultCode = 0;

    bool appsImplaus = false;
    bool bppcCut     = false;
    bool canStale    = false;
    bool invFault    = false;
    bool limPower    = false;
    bool limTemp     = false;
    bool limCurrent  = false;
    bool limRpm      = false;
    bool driveEn     = false;
};

class TelemetrySource {
public:
    virtual ~TelemetrySource() {}
    virtual void update(uint32_t nowMs, Telemetry& t) = 0;
};
