#include "sim_source.h"
#include <math.h>

SimControl g_sim;

static float clampf(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }
static float lerp(float a, float b, float k) { return a + (b - a) * clampf(k, 0, 1); }

void SimSource::update(uint32_t nowMs, Telemetry& t) {
    float dt = lastMs_ ? (nowMs - lastMs_) / 1000.0f : 0.033f;
    lastMs_ = nowMs;
    if (dt > 0.2f) dt = 0.2f;

    float pedal = 0, brake = 0, apps2Extra = 0;

    if (g_sim.manual) {
        pedal = g_sim.pedal;
        brake = g_sim.brake;
    } else {
        float s = fmodf(nowMs / 1000.0f, 32.0f);       // 32 s scripted lap
        if      (s < 2)  { pedal = 0; }
        else if (s < 9)  { pedal = lerp(0, 90, (s - 2) / 4.0f); }
        else if (s < 13) { pedal = 55; }
        else if (s < 17) { pedal = 0; brake = lerp(0, 80, (s - 13) / 1.5f); }
        else if (s < 19) { pedal = 0; }
        else if (s < 22) { pedal = 70; apps2Extra = (s > 20) ? 18 : 0; }   // APPS disagree
        else if (s < 28) { pedal = 95; }
        else             { pedal = 0; brake = 35; }
    }

    float apps1 = pedal;
    float apps2 = clampf(pedal * 0.98f + apps2Extra + (g_sim.forceApps ? 20 : 0), 0, 100);

    // plausibility / BPPC (mirrors the VCU rules)
    t.appsImplaus = fabsf(apps1 - apps2) > 10.0f;
    if (brake > 10 && pedal > 25) bppcLatched_ = true;
    if (pedal < 5) bppcLatched_ = false;
    t.bppcCut  = bppcLatched_;
    t.canStale = g_sim.forceCan;
    t.invFault = g_sim.forceInv;

    float cmd = pedal;
    if (t.appsImplaus || t.bppcCut || t.canStale || t.invFault) cmd = 0;
    if (t.limTemp) cmd *= 0.6f;
    torque_ = lerp(torque_, cmd, dt * 8.0f);

    // crude vehicle model
    float accel = torque_ * 0.55f - speed_ * 0.12f - brake * 0.9f - 0.8f;
    speed_ = clampf(speed_ + accel * dt, 0, 120);

    t.speedKph = speed_;
    t.rpm      = speed_ * 66.0f;
    t.apps1Pct = apps1;
    t.apps2Pct = apps2;
    t.brakePct = brake;
    t.torquePct = torque_;
    t.dcAmp    = torque_ * 1.6f * (0.6f + 0.4f * (1 - speed_ / 160.0f)) + sinf(nowMs * 0.02f) * 1.5f;
    if (t.dcAmp < 0) t.dcAmp = 0;
    t.acAmp    = t.dcAmp * 1.25f;
    t.hvVolt   = 398.0f - t.dcAmp * 0.18f + sinf(nowMs * 0.003f) * 0.6f;
    t.powerKw  = t.hvVolt * t.dcAmp / 1000.0f;

    // 7 kWh pack, drained fast enough to watch it move; refills when "empty"
    soc_ -= t.powerKw * dt / 252.0f * 100.0f * 8.0f;
    if (soc_ < 6.0f) soc_ = 100.0f;
    t.socPct = soc_;

    float heatM = t.dcAmp * t.dcAmp * 0.00085f + (g_sim.forceHeat ? 14.0f : 0);
    float heatI = t.dcAmp * t.dcAmp * 0.0005f;
    tMotor_ += (heatM - (tMotor_ - 30.0f) * 0.045f) * dt;
    tInv_   += (heatI - (tInv_   - 30.0f) * 0.050f) * dt;
    t.tempMotor = tMotor_;
    t.tempInv   = tInv_;

    t.limTemp    = tMotor_ > 80.0f;
    t.limPower   = t.powerKw > 55.0f;
    t.limCurrent = t.dcAmp > 140.0f;
    t.limRpm     = t.rpm > 7600.0f;
    t.driveEn    = !(t.invFault || t.canStale);
    t.faultCode  = t.invFault ? 4 : 0;
}
