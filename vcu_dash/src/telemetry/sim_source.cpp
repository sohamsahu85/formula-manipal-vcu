#include "sim_source.h"
#include <math.h>

SimControl g_sim;

static float clampf(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }
static float lerp(float a, float b, float k) { return a + (b - a) * clampf(k, 0, 1); }

void SimSource::update(uint32_t nowMs, Telemetry& t) {
    float dt = lastMs_ ? (nowMs - lastMs_) / 1000.0f : 0.033f;
    lastMs_ = nowMs;
    if (dt > 0.2f) dt = 0.2f;

    // ---- startup sequence: one check every 450 ms, then wait for the "driver" ----
    if (!bootInit_ || g_sim.restartBoot) {
        bootInit_ = true;
        g_sim.restartBoot = false;
        bootStartMs_ = nowMs;
    }
    const uint32_t STEP_MS = 450, HOLD_MS = 1800;
    uint32_t be = nowMs - bootStartMs_;
    t.booting = be < STEP_MS * cfg::N_BOOT + HOLD_MS;
    uint32_t step = be / STEP_MS;
    t.bootStep = step > (uint32_t)cfg::N_BOOT ? cfg::N_BOOT : (uint8_t)step;
    t.bootFailed = false;
    if (t.booting) t.bootElapsedMs = be;
    t.prechargeDone = t.bootStep >= cfg::N_BOOT;
    t.uptimeS = nowMs / 1000;

    float pedal = 0, brake = 0, apps2Extra = 0;

    if (t.booting) {
        // car is stationary during checks
    } else if (g_sim.manual) {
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
    bool cut = t.appsImplaus || t.bppcCut || t.canStale || t.invFault;

    float cmd = cut ? 0 : pedal;
    if (t.limTemp) cmd *= 0.6f;
    torque_ = lerp(torque_, cmd, dt * 8.0f);

    t.driveMode  = MODE_AUTOCROSS;
    t.regenLevel = 2;
    float regenA = (brake > 5 && speed_ > 8 && !cut) ? -fminf(brake, 60.0f) * 0.25f * t.regenLevel : 0;

    // crude vehicle model
    float accel = torque_ * 0.55f - speed_ * speed_ * 0.0032f - brake * 0.9f - 0.8f;
    speed_ = clampf(speed_ + accel * dt, 0, 120);

    t.speedKph  = speed_;
    t.rpm       = speed_ * 66.0f;
    t.apps1Pct  = apps1;
    t.apps2Pct  = apps2;
    t.brakePct  = brake;
    t.torquePct = torque_;
    t.torqueNm  = torque_ * 1.4f + regenA * 1.2f;
    float drive = torque_ * 1.6f * (0.6f + 0.4f * (1 - speed_ / 160.0f));
    if (drive > 1.0f) drive += sinf(nowMs * 0.02f) * 1.5f;
    t.dcAmp = (drive < 0 ? 0 : drive) + regenA;
    t.acAmp = t.dcAmp * 1.25f;

    // pack: 7.2 kWh, drained 8x faster than real so the gauges visibly move; refills when "empty"
    float net = outKwh_ - inKwh_;
    float soc = 100.0f * (1.0f - net / cfg::PACK_KWH);
    float cellBase = 3000.0f + soc * 11.5f - t.dcAmp * 0.35f;
    float sum = 0;
    for (int i = 0; i < cfg::N_CELLS; i++) {
        float dev = 35.0f * sinf(i * 1.7f) * cosf(i * 0.37f);
        t.cellMv[i] = (uint16_t)(cellBase + dev);
        sum += t.cellMv[i];
    }
    t.cellsValid = true;
    t.hvVolt  = sum / 1000.0f;
    t.powerKw = t.hvVolt * t.dcAmp / 1000.0f;

    float dE = t.powerKw * dt / 3600.0f * 8.0f;
    if (dE > 0) outKwh_ += dE; else inKwh_ -= dE;
    distKm_ += speed_ * dt / 3600.0f * 8.0f;
    if (soc < 6.0f) outKwh_ = inKwh_ = distKm_ = 0;
    net = outKwh_ - inKwh_;
    t.socPct        = 100.0f * (1.0f - net / cfg::PACK_KWH);
    t.energyOutKwh  = outKwh_;
    t.energyInKwh   = inKwh_;
    t.energyLeftKwh = cfg::PACK_KWH * t.socPct / 100.0f;
    t.whPerKm = distKm_ > 0.2f ? net * 1000.0f / distKm_ : NAN;
    t.rangeKm = t.whPerKm > 1.0f ? t.energyLeftKwh * 1000.0f / t.whPerKm : NAN;

    // thermal
    float a2 = t.dcAmp * t.dcAmp;
    float heatM = a2 * 0.00085f + (g_sim.forceHeat ? 4.0f : 0);
    tMotor_ += (heatM - (tMotor_ - 30.0f) * 0.045f) * dt;
    tInv_   += (a2 * 0.0005f - (tInv_ - 30.0f) * 0.050f) * dt;
    tCool_  += ((tMotor_ + tInv_) * 0.3f + 12.0f - tCool_) * 0.05f * dt;
    tPack_  += (a2 * 0.00012f - (tPack_ - 30.0f) * 0.02f) * dt;
    if (tMotor_ > 112.0f) tMotor_ = 112.0f;
    t.tempMotor   = tMotor_;
    t.tempInv     = tInv_;
    t.tempCoolant = tCool_;
    static const float segOff[6] = {1, 2, 3, 2, 1, 0}, segSpread[6] = {3, 4, 3, 3, 3, 3};
    for (int i = 0; i < cfg::N_SEGMENTS; i++) {
        t.segTmin[i] = tPack_ + segOff[i % 6];
        t.segTmax[i] = t.segTmin[i] + segSpread[i % 6];
    }
    t.lvVolt = 13.1f + sinf(nowMs * 0.0007f) * 0.05f;

    // node liveness
    if (t.canStale) { if (!staleSinceMs_) staleSinceMs_ = nowMs; } else staleSinceMs_ = 0;
    uint32_t stale = staleSinceMs_ ? nowMs - staleSinceMs_ : 0;
    t.ageInvMs = (uint16_t)(stale ? (stale > 9999 ? 9999 : stale) : 4);
    t.ageBmsMs = 12;
    t.ageImdMs = 20;
    t.bmsOk = t.imdOk = true;
    t.sdcKnown  = true;
    t.sdcClosed = 0xFF;

    t.limTemp    = tMotor_ > cfg::T_MOTOR_LIMIT * cfg::DERATE_FRACTION;
    t.limPower   = t.powerKw > cfg::POWER_LIMIT_KW;
    t.limCurrent = t.dcAmp > 140.0f;
    t.limRpm     = t.rpm > 7600.0f;
    t.driveEn    = !t.booting && !(t.invFault || t.canStale);
    t.r2d        = t.driveEn;
    t.faultCode  = t.invFault ? 4 : 0;
}
