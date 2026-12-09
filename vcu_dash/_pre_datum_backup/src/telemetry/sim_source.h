#pragma once
#include "telemetry.h"

// Live-tweakable knobs, written by the SIM screen, read by SimSource.
struct SimControl {
    bool  manual     = false;   // true: pedal/brake sliders drive the sim
    float pedal      = 0;       // 0..100
    float brake      = 0;       // 0..100
    bool  forceApps  = false;
    bool  forceCan   = false;
    bool  forceInv   = false;
    bool  forceHeat  = false;
};
extern SimControl g_sim;

// Scripted lap: launch, cruise, brake, APPS fault, overheat, repeat.
class SimSource : public TelemetrySource {
public:
    void update(uint32_t nowMs, Telemetry& t) override;
private:
    uint32_t lastMs_ = 0;
    float speed_ = 0, tMotor_ = 35, tInv_ = 32, torque_ = 0, soc_ = 100;
    bool bppcLatched_ = false;
};
