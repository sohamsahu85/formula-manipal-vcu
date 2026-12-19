#include "VcuApp.h"

/*
 * APPS / Brake plausibility (FSAE 25 %/5 % pattern; defense-in-depth, NOT a
 * substitute for the hardware BSPD -- FSG T 11.6 requires that separately).
 *
 * Latches when the brake is actuated AND throttle > 25 %. Once latched the
 * accelerator stays cut until throttle drops below 5 % -- REGARDLESS of whether
 * the brake is still pressed. The two different thresholds are deliberate
 * hysteresis; with a single value it would chatter around the threshold.
 */
bool VcuApp::bppcCheck(float appsPct, float brakePct) {
    if (brakePct > VcuCal::BRAKE_ACTUATED_PCT && appsPct > VcuCal::BPPC_TRIP_PCT)
        bppcLatched_ = true;                      // trip
    if (appsPct < VcuCal::BPPC_CLEAR_PCT)
        bppcLatched_ = false;                     // clear (brake deliberately not consulted)
    return bppcLatched_;
}

void VcuApp::control(const VcuInputs &in, VcuOutputs &out) {
    out.appsADC  = (uint16_t)(appsFilt_  + 0.5f);
    out.apps2ADC = (uint16_t)(apps2Filt_ + 0.5f);
    out.bpsADC   = (uint16_t)(bpsFilt_   + 0.5f);

    // ---- map EACH APPS to pedal % by its own calibration (no fixed deadband) ----
    // The two sensors have deliberately different transfer functions (FSG
    // T11.8.6), so each has its own released/pressed endpoints.
    out.apps1Pct = clampf((float)mapInt(out.appsADC,  cal_.apps1Lo, cal_.apps1Hi, 0, 100),
                          0.0f, 100.0f);
    out.apps2Pct = clampf((float)mapInt(out.apps2ADC, cal_.apps2Lo, cal_.apps2Hi, 0, 100),
                          0.0f, 100.0f);

    // ---- FSG T11.8 dual-APPS implausibility ----
    // Detection runs on the MEDIAN signal (spike-rejected but NOT EMA-smoothed)
    // so it reacts within ~1 control cycle -- the EMA output would add ~20 ms of
    // threshold-crossing lag and push total detection over the 100 ms deadline.
    // (The EMA-based apps1Pct/apps2Pct above are still used for the torque
    // command and telemetry, where smoothness matters.)
    float med1Pct = clampf((float)mapInt((long)(apps1Med_ + 0.5f),
                        cal_.apps1Lo, cal_.apps1Hi, 0, 100), 0.0f, 100.0f);
    float med2Pct = clampf((float)mapInt((long)(apps2Med_ + 0.5f),
                        cal_.apps2Lo, cal_.apps2Hi, 0, 100), 0.0f, 100.0f);
    // If the two disagree by >10 pp for >100 ms, cut motor power. Latches while
    // implausible; clears when they agree again. The timer enforces ">100 ms" --
    // a brief glitch does not trip.
    float deviation = med1Pct - med2Pct;
    if (deviation < 0) deviation = -deviation;
    if (deviation > VcuCal::APPS_IMPLAUS_PCT) {
        if (implausSince_ == 0) implausSince_ = in.nowMs;          // start timing
        else if ((uint32_t)(in.nowMs - implausSince_) >= VcuCal::APPS_IMPLAUS_MS)
            implausLatched_ = true;                                // debounce elapsed -> cut
    } else {
        implausSince_    = 0;                                      // plausible again
        implausLatched_  = false;                                 // power may resume
    }
    out.appsImplausSeen = implausLatched_;                         // always reported
    out.appsImplaus     = implausLatched_ && !VcuCal::APPS_CHECK_BYPASS;

    // Commanded pedal = the lower of the two (conservative when they agree).
    // TEST BYPASS: one sensor only, so the other (bad) one can't hold it at 0.
    float apps = VcuCal::APPS_CHECK_BYPASS
               ? (VcuCal::APPS_BYPASS_SENSOR == 2 ? out.apps2Pct : out.apps1Pct)
               : ((out.apps1Pct < out.apps2Pct) ? out.apps1Pct : out.apps2Pct);
    out.pedalPct = apps;                          // pre-cut value, for logging

    out.brakePct = clampf((float)mapInt(out.bpsADC, VcuCal::BPS_RELEASED_ADC, cal_.bpsHi, 0, 100),
                          0.0f, 100.0f);

    // ---- brake light: simple threshold on the filtered BPS ADC ----
    out.brakeLight = (out.bpsADC > VcuCal::BPS_ON_ADC);

    // ---- APPS/Brake plausibility (BPPC): judge the REAL pedal, then cut ----
    // (Feeding the already-cut value back in would clear the latch instantly.)
    out.bppcCut = bppcCheck(apps, out.brakePct);
    if (out.bppcCut) apps = 0.0f;

    // ---- T11.8 dual-APPS implausibility cut ----
    if (out.appsImplaus) apps = 0.0f;

    // ---- motor-controller faults: never drive into a faulted/silent inverter ----
    out.canStale = (in.dtiLastUpdateMs == 0) ||   // never heard from it = unsafe
                   ((uint32_t)(in.nowMs - in.dtiLastUpdateMs) > VcuCal::CAN_TIMEOUT_MS);
    // Undervoltage = TS off (normal before precharge), handled by the R2D
    // sequence, not here. Every other DTI fault code cuts torque + opens SCS.
    out.invFault = (in.dti.Actual_FaultCode != 0) &&
                   (in.dti.Actual_FaultCode != VcuCal::DTI_FAULT_UNDERVOLTAGE);
    if (out.canStale || out.invFault) apps = 0.0f;

    // ---- start-up sequence: no torque until ready-to-drive is reached ----
    // Cut BEFORE the slew limiter so the command is 0 on entry to DRIVE and
    // then ramps up gradually, instead of jumping to the pedal position.
    if (!in.driveAllowed) apps = 0.0f;

    // ---- torque cap (transmission): scale, don't clip, so the whole pedal
    // travel stays usable. Before the slew limiter, so the ramp acts on it too.
    apps *= VcuCal::TORQUE_LIMIT_PCT / 100.0f;

    // ---- speed limit: taper torque to 0 from 80 % to 100 % of MAX_ERPM ----
    if (VcuCal::MAX_ERPM > 0.0f) {
        float erpm = in.dti.Actual_ERPM < 0 ? -in.dti.Actual_ERPM : in.dti.Actual_ERPM;
        float k = (VcuCal::MAX_ERPM - erpm) / (0.2f * VcuCal::MAX_ERPM);
        apps *= clampf(k, 0.0f, 1.0f);
    }

    // ---- rising slew limit; a cut passes straight through (safe direction) ----
    float d = apps - appsCmdPrev_;
    if (d > VcuCal::APPS_MAX_RISE) d = VcuCal::APPS_MAX_RISE;
    apps = appsCmdPrev_ + d;
    appsCmdPrev_ = apps;

    out.torqueCmd = apps;
    out.sendBrake = (out.brakePct > VcuCal::BRAKE_CMD_PCT);
}
