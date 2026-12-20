// Host (PC) test for the start-up sequence, brake light and torque gating.
// Build + run from the vcu_car folder:
//   g++ -std=gnu++17 -I tools/host_test/shim -I lib/VcuApp -I lib/DTI550 -I lib/SignalFilter
//       tools/host_test/r2d_test.cpp lib/VcuApp/VcuApp.cpp -o r2d_test && ./r2d_test
#include <stdio.h>
#include <string.h>
#include "VcuApp.h"
#include "DriveState.h"

static int fails = 0;
#define CHECK(cond, msg) do { if (!(cond)) { printf("FAIL: %s  (line %d)\n", msg, __LINE__); fails++; } \
                              else printf("ok:   %s\n", msg); } while (0)

// Run the DriveState for `ms` at 20 ms steps with fixed inputs; returns time after.
static uint32_t run(DriveState &d, uint32_t t, uint32_t ms, DriveInputs in) {
    for (uint32_t e = 0; e < ms; e += 20) { t += 20; in.nowMs = t; d.update(in); }
    return t;
}

int main() {
    // ---------------- DriveState sequence ----------------
    DriveInputs in{}; in.undervolt = true; in.dtiFresh = true; in.brakePressed = false;
    in.startPressed = false; in.fault = false;
    DriveState d; uint32_t t = 1000;

    t = run(d, t, 200, in);
    CHECK(d.state() == DriveState::IDLE, "undervoltage (TS off) -> IDLE");

    in.undervolt = false; t = run(d, t, 300, in);
    CHECK(d.state() == DriveState::IDLE, "TS on but not debounced yet (300 ms) -> still IDLE");
    t = run(d, t, 300, in);
    CHECK(d.state() == DriveState::TS_ON, "TS held 500+ ms -> TS_ON");

    in.startPressed = true; t = run(d, t, 100, in);
    CHECK(d.state() == DriveState::TS_ON, "start pressed WITHOUT brake -> stays TS_ON");
    in.startPressed = false; t = run(d, t, 40, in);

    in.brakePressed = true; in.startPressed = true; t = run(d, t, 20, in);
    CHECK(d.state() == DriveState::BUZZER && d.buzzer(), "brake + fresh start press -> R2D buzzer");
    CHECK(!d.driveAllowed(), "no torque while buzzer sounds");
    in.startPressed = false; t = run(d, t, 1800, in);
    CHECK(d.state() == DriveState::BUZZER, "buzzer still sounding at 1.8 s");
    t = run(d, t, 300, in);
    CHECK(d.state() == DriveState::DRIVE && d.driveAllowed() && !d.buzzer(), "after 2 s -> DRIVE");

    in.fault = true; t = run(d, t, 40, in);
    CHECK(d.state() == DriveState::TS_ON && !d.driveAllowed(), "fault in DRIVE -> TS_ON, torque off");
    in.fault = false; t = run(d, t, 100, in);
    CHECK(d.state() == DriveState::TS_ON, "fault clears -> still TS_ON (driver must redo start)");

    // back into DRIVE, then lose TS
    in.startPressed = true; t = run(d, t, 20, in); in.startPressed = false; t = run(d, t, 2100, in);
    CHECK(d.state() == DriveState::DRIVE, "second start sequence -> DRIVE");
    in.undervolt = true; t = run(d, t, 20, in);
    CHECK(d.state() == DriveState::IDLE && !d.driveAllowed(), "undervoltage in DRIVE -> IDLE at once, torque off");

    // stale inverter feedback
    in.undervolt = false; in.brakePressed = false; t = run(d, t, 700, in);
    CHECK(d.state() == DriveState::TS_ON, "TS back -> TS_ON");
    in.dtiFresh = false; t = run(d, t, 40, in);
    CHECK(d.state() == DriveState::IDLE, "stale inverter feedback -> IDLE");

    // a brief undervoltage blip restarts the 500 ms TS debounce
    DriveState h; in = DriveInputs{}; in.dtiFresh = true; in.undervolt = false; t = 5000;
    t = run(h, t, 400, in); in.undervolt = true; t = run(h, t, 20, in); in.undervolt = false;
    t = run(h, t, 400, in);
    CHECK(h.state() == DriveState::IDLE, "undervoltage blip restarts TS debounce");
    t = run(h, t, 200, in);
    CHECK(h.state() == DriveState::TS_ON, "500 ms clean after blip -> TS_ON");

    // boot with start button HELD, TS already on: must not start
    DriveState b; in = DriveInputs{}; in.dtiFresh = true; in.undervolt = false;
    in.brakePressed = true; in.startPressed = true; t = 9000;
    t = run(b, t, 1500, in);
    CHECK(b.state() == DriveState::TS_ON, "reboot with TS on + button held -> TS_ON, never DRIVE");
    in.startPressed = false; t = run(b, t, 40, in);
    CHECK(b.state() == DriveState::TS_ON, "button released alone does not start");

    // ---------------- VcuApp gating + brake light ----------------
    VcuApp app; DTI550_Data dti{};
    uint32_t now = 100000;
    auto step = [&](uint16_t a1, uint16_t a2, uint16_t bp, bool allow, VcuOutputs &o) {
        for (int i = 0; i < 20; i++) app.sample(a1, a2, bp);          // 20 ms of 1 kHz samples
        now += 20; VcuInputs vi{ now, now, dti, allow }; o = VcuOutputs{}; app.control(vi, o);
    };
    VcuOutputs o;
    uint16_t full1 = VcuCal::APPS1_PRESSED_ADC, full2 = VcuCal::APPS2_PRESSED_ADC;
    for (int i = 0; i < 30; i++) step(full1, full2, 0, false, o);
    CHECK(o.torqueCmd == 0.0f && o.pedalPct > 90.0f, "full pedal, R2D not reached -> torque 0");
    step(full1, full2, 0, true, o);
    CHECK(o.torqueCmd > 0.0f && o.torqueCmd <= VcuCal::APPS_MAX_RISE + 1e-3f, "entering DRIVE: torque ramps from 0 (<= APPS_MAX_RISE/step)");
    step(full1, full2, 0, true, o);
    if (VcuCal::APPS_MAX_RISE < 50.0f)
        CHECK(o.torqueCmd > VcuCal::APPS_MAX_RISE && o.torqueCmd <= 2 * VcuCal::APPS_MAX_RISE + 1e-3f, "keeps ramping, no jump");
    else
        CHECK(o.torqueCmd > 99.0f * VcuCal::TORQUE_LIMIT_PCT / 100.0f, "no ramp: full pedal -> full command at once");
    step(full1, full2, 0, false, o);
    CHECK(o.torqueCmd == 0.0f, "leaving DRIVE cuts torque instantly");

    // ---------------- torque cap (transmission) ----------------
    const int SETTLE = (int)(VcuCal::TORQUE_LIMIT_PCT / VcuCal::APPS_MAX_RISE) + 20;   // ramp time + margin
    for (int i = 0; i < SETTLE; i++) step(full1, full2, 0, true, o);
    CHECK(o.torqueCmd > VcuCal::TORQUE_LIMIT_PCT - 0.01f && o.torqueCmd < VcuCal::TORQUE_LIMIT_PCT + 0.01f,
          "full pedal settles at the torque cap, never above");
    for (int i = 0; i < SETTLE; i++) step((VcuCal::APPS1_RELEASED_ADC + full1) / 2,
                                     (VcuCal::APPS2_RELEASED_ADC + full2) / 2, 0, true, o);
    CHECK(o.torqueCmd > VcuCal::TORQUE_LIMIT_PCT * 0.45f && o.torqueCmd < VcuCal::TORQUE_LIMIT_PCT * 0.55f,
          "half pedal -> half of the cap (scaled, whole travel usable)");

    // ---------------- live pedal mapping ----------------
    {
        VcuApp m; PedalCal bad = PEDAL_CAL_DEFAULT; bad.apps1Hi = bad.apps1Lo + 100;
        CHECK(!m.setPedalCal(bad) && m.pedalCal().apps1Hi == VcuCal::APPS1_PRESSED_ADC,
              "insane mapping (span 100) rejected, old one kept");
        PedalCal c{ 400, 3000, 300, 2000, 3000 };
        CHECK(m.setPedalCal(c), "sane mapping accepted");
        VcuOutputs mo{};
        for (int i = 0; i < 200; i++) m.sample(1700, 1150, 0);       // mid-travel on the NEW map
        now += 20; VcuInputs vi{ now, now, dti, false }; m.control(vi, mo);
        CHECK(mo.apps1Pct > 45 && mo.apps1Pct < 55 && mo.apps2Pct > 45 && mo.apps2Pct < 55,
              "new mapping used live: both sensors read ~50 %");
        CHECK(!mo.appsImplaus, "no false implausibility after remap");
        for (int i = 0; i < 200; i++) m.sample(400, 300, 0);
        now += 20; VcuInputs v2{ now, now, dti, false }; m.control(v2, mo);
        CHECK(mo.apps1Pct == 0 && mo.apps2Pct == 0, "rest on the new map -> 0 %");
    }

    VcuApp app2; // fresh: brake light = filtered BPS ADC > BPS_ON_ADC
    auto bl = [&](uint16_t bp) {
        for (int i = 0; i < 200; i++) app2.sample(0, 0, bp);   // let the EMA settle
        now += 20; VcuInputs vi{ now, now, dti, true }; VcuOutputs oo{}; app2.control(vi, oo); return oo; };
    CHECK(!bl(0).brakeLight,   "brake light off at rest (BPS 0)");
    CHECK(!bl(VcuCal::BPS_ON_ADC - 20).brakeLight, "off just below the BPS threshold");
    CHECK(bl(VcuCal::BPS_ON_ADC + 30).brakeLight,  "on just above the BPS threshold");
    CHECK(bl(3000).brakeLight, "on at hard braking");
    CHECK(!bl(40).brakeLight,  "off again when released");
    {   // brake light works with no TS, no CAN, no R2D
        VcuApp a3; for (int i = 0; i < 200; i++) a3.sample(0, 0, VcuCal::BPS_ON_ADC + 200);
        VcuInputs vi{ now, 0, dti, false }; VcuOutputs oo{}; a3.control(vi, oo);
        CHECK(oo.brakeLight && oo.canStale, "brake light on even with CAN stale + R2D not reached");
    }

    // ---------------- DTI undervoltage is TS-off, not a fault ----------------
    {
        VcuApp a4; DTI550_Data uv{}; uv.Actual_FaultCode = VcuCal::DTI_FAULT_UNDERVOLTAGE;
        for (int i = 0; i < 40; i++) a4.sample(0, 0, 0);
        VcuInputs vi{ now, now, uv, false }; VcuOutputs oo{}; a4.control(vi, oo);
        CHECK(!oo.invFault, "undervoltage (TS off) does NOT count as inverter fault -> SCS stays closed");
        DTI550_Data ot{}; ot.Actual_FaultCode = 0x05;
        VcuInputs v2{ now, now, ot, true }; VcuOutputs o2{}; a4.control(v2, o2);
        CHECK(o2.invFault && o2.torqueCmd == 0.0f, "any other fault code -> invFault, torque 0");
    }

    // ---------------- first-run limits ----------------
    {
        VcuApp q; VcuOutputs qo{}; DTI550_Data dd{};
        uint16_t f1 = VcuCal::APPS1_PRESSED_ADC, f2 = VcuCal::APPS2_PRESSED_ADC;
        auto run = [&](uint16_t a1, uint16_t a2, float erpm, int n) {
            dd.Actual_ERPM = erpm;
            for (int k = 0; k < n; k++) {
                for (int i = 0; i < 20; i++) q.sample(a1, a2, 0);
                now += 20; VcuInputs vi{ now, now, dd, true }; qo = VcuOutputs{}; q.control(vi, qo);
            }
        };
        run(VcuCal::APPS1_RELEASED_ADC, VcuCal::APPS2_RELEASED_ADC, 0, 50);
        CHECK(qo.pedalPct == 0 && qo.torqueCmd == 0, "APPS2 at its rest value (615) -> pedal 0 %, torque 0");
        CHECK(qo.brakePct == 0 && !qo.sendBrake, "BPS at 0 -> brake 0 %, current command (not brake)");
        run(f1, f2, 0, 100);
        CHECK(qo.torqueCmd <= VcuCal::TORQUE_LIMIT_PCT + 0.01f, "full pedal never exceeds the torque cap");
        if (VcuCal::MAX_ERPM > 0.0f) {
            run(f1, f2, VcuCal::MAX_ERPM * 0.9f, 1);
            CHECK(qo.torqueCmd < VcuCal::TORQUE_LIMIT_PCT * 0.6f, "at 90 % of MAX_ERPM torque is tapered");
            run(f1, f2, VcuCal::MAX_ERPM * 1.05f, 1);
            CHECK(qo.torqueCmd == 0, "above MAX_ERPM -> torque 0");
            run(f1, f2, -VcuCal::MAX_ERPM * 1.05f, 1);
            CHECK(qo.torqueCmd == 0, "reverse ERPM counts too (abs)");
        } else {
            run(f1, f2, 20000.0f, 3);
            CHECK(qo.torqueCmd > 99.0f * VcuCal::TORQUE_LIMIT_PCT / 100.0f, "speed limit OFF: full command at any ERPM");
        }
    }
    {   // BPS rest offset: ~398 at rest must NOT look like braking
        VcuApp r; VcuOutputs ro{};
        for (int i = 0; i < 200; i++) r.sample(0, VcuCal::APPS2_RELEASED_ADC, 398);
        now += 20; VcuInputs vi{ now, now, dti, true }; r.control(vi, ro);
        CHECK(ro.brakePct == 0 && !ro.sendBrake && !ro.bppcCut, "BPS 398 at rest -> brake 0 %, no brake cmd, no BPPC");
    }

    // ---------------- APPS check bypass (test switch) ----------------
    {
        VcuApp bp; VcuOutputs bo{};
        // the chosen sensor at 50 %, the other one dead at 0
        uint16_t a1 = VcuCal::APPS_BYPASS_SENSOR == 2 ? 0
                    : (VcuCal::APPS1_RELEASED_ADC + VcuCal::APPS1_PRESSED_ADC) / 2;
        uint16_t a2 = VcuCal::APPS_BYPASS_SENSOR == 2
                    ? (VcuCal::APPS2_RELEASED_ADC + VcuCal::APPS2_PRESSED_ADC) / 2 : 0;
        for (int k = 0; k < 10; k++) {
            for (int i = 0; i < 20; i++) bp.sample(a1, a2, 0);
            now += 20; VcuInputs vi{ now, now, dti, true }; bo = VcuOutputs{}; bp.control(vi, bo);
        }
        if (VcuCal::APPS_CHECK_BYPASS) {
            CHECK(bo.appsImplausSeen && !bo.appsImplaus, "BYPASS: disagreement seen but no cut / relay");
            CHECK(bo.pedalPct > 45 && bo.torqueCmd > 0, "BYPASS: pedal from the chosen APPS only, torque flows");
        } else {
            CHECK(bo.appsImplaus && bo.torqueCmd == 0, "checks ON: disagreement cuts torque");
        }
    }

    printf("\n%s (%d failures)\n", fails ? "FAILED" : "ALL PASSED", fails);
    return fails ? 1 : 0;
}
