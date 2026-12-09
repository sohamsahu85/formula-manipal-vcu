#pragma once
#include <math.h>
#include <stdint.h>
#include "vehicle_config.h"

// Everything the UI is allowed to know about the car. The UI only reads this;
// swap SimSource for a CAN/UART source later without touching any UI code.
//
// A float left at NAN means "no source for this yet": the UI draws "--" for it
// and never invents a number.
enum DriveMode : uint8_t { MODE_ACCEL, MODE_SKIDPAD, MODE_AUTOCROSS, MODE_ENDURANCE, MODE_UNKNOWN };

struct Telemetry {
    // driving
    float speedKph   = 0;
    float rpm        = 0;
    float apps1Pct   = 0;
    float apps2Pct   = 0;
    float brakePct   = 0;
    float torquePct  = 0;      // final torque command after cuts
    float torqueNm   = NAN;
    float powerKw    = 0;      // negative while regenerating
    uint8_t driveMode  = MODE_UNKNOWN;
    uint8_t regenLevel = 0;    // 0 = off

    // HV battery
    float hvVolt     = 0;
    float dcAmp      = 0;      // negative while regenerating
    float acAmp      = 0;
    float socPct     = NAN;
    float energyOutKwh  = NAN; // deployed this session
    float energyInKwh   = NAN; // recovered this session
    float energyLeftKwh = NAN;
    float whPerKm    = NAN;
    float rangeKm    = NAN;
    float segTmin[cfg::N_SEGMENTS];
    float segTmax[cfg::N_SEGMENTS];
    uint16_t cellMv[cfg::N_CELLS];
    bool cellsValid  = false;

    // health
    float tempMotor   = NAN;
    float tempInv     = NAN;
    float tempCoolant = NAN;
    float lvVolt      = NAN;
    uint8_t faultCode = 0;
    bool bmsOk = true;
    bool imdOk = true;
    uint16_t ageInvMs = 0;     // time since the last message from each node
    uint16_t ageBmsMs = 0;
    uint16_t ageImdMs = 0;

    // protections and limits
    bool appsImplaus = false;
    bool bppcCut     = false;
    bool canStale    = false;
    bool invFault    = false;
    bool limPower    = false;
    bool limTemp     = false;
    bool limCurrent  = false;
    bool limRpm      = false;
    bool driveEn     = false;

    // system state
    bool    sdcKnown  = false;
    uint8_t sdcClosed = 0;         // bit i = shutdown-circuit node i closed
    bool    prechargeDone = false;
    bool    booting   = false;     // startup screen shown while true
    bool    bootFailed = false;
    uint8_t bootStep  = 0;         // checks passed, 0..cfg::N_BOOT
    uint32_t bootElapsedMs = 0;
    bool    r2d       = false;     // ready to drive, as decided by the VCU
    uint32_t uptimeS  = 0;

    Telemetry() {
        for (int i = 0; i < cfg::N_SEGMENTS; i++) segTmin[i] = segTmax[i] = NAN;
        for (int i = 0; i < cfg::N_CELLS; i++) cellMv[i] = 0;
    }

    float packTmax() const {
        float m = NAN;
        for (float v : segTmax) if (!isnan(v) && (isnan(m) || v > m)) m = v;
        return m;
    }
    float cellMinV() const {
        if (!cellsValid) return NAN;
        uint16_t m = cellMv[0];
        for (uint16_t v : cellMv) if (v < m) m = v;
        return m / 1000.0f;
    }
    float cellMaxV() const {
        if (!cellsValid) return NAN;
        uint16_t m = cellMv[0];
        for (uint16_t v : cellMv) if (v > m) m = v;
        return m / 1000.0f;
    }
    float packTmin() const {
        float m = NAN;
        for (float v : segTmin) if (!isnan(v) && (isnan(m) || v < m)) m = v;
        return m;
    }
};

class TelemetrySource {
public:
    virtual ~TelemetrySource() {}
    virtual void update(uint32_t nowMs, Telemetry& t) = 0;
};
