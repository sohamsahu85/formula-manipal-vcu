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
    bool  restartBoot = false;  // one-shot: replay the startup sequence
};
extern SimControl g_sim;

// Simulated car: startup sequence, then a scripted lap (launch, cruise, brake
// with regen, APPS fault, repeat). Every value it produces is fake by design.
class SimSource : public TelemetrySource {
public:
    void update(uint32_t nowMs, Telemetry& t) override;
private:
    uint32_t lastMs_ = 0, bootStartMs_ = 0, staleSinceMs_ = 0;
    bool bootInit_ = false, bppcLatched_ = false;
    float speed_ = 0, torque_ = 0;
    float tMotor_ = 35, tInv_ = 32, tCool_ = 30, tPack_ = 31;
    float outKwh_ = 0, inKwh_ = 0, distKm_ = 0;
};
