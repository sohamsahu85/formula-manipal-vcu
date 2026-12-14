// Host (PC) test for the start-up sequence, brake light and torque gating.
// Build + run from the vcu_car folder:
//   g++ -std=gnu++17 -I tools/host_test/shim -I lib/VcuApp -I lib/DTI550 -I lib/SignalFilter \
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
    DriveInputs in{}; in.busV = 0; in.dtiFresh = true; in.brakePressed = false;
    in.startPressed = false; in.fault = false;
    DriveState d; uint32_t t = 1000;

    t = run(d, t, 200, in);
    CHECK(d.state() == DriveState::IDLE, "TS off -> IDLE");

    in.busV = 380; t = run(d, t, 300, in);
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
    in.busV = 10; t = run(d, t, 40, in);
    CHECK(d.state() == DriveState::IDLE, "TS lost (bus 10 V) -> IDLE");

    // stale inverter feedback
    in.busV = 380; in.brakePressed = false; t = run(d, t, 700, in);
    CHECK(d.state() == DriveState::TS_ON, "TS back -> TS_ON");
    in.dtiFresh = false; t = run(d, t, 40, in);
    CHECK(d.state() == DriveState::IDLE, "stale inverter feedback -> IDLE");

    // hysteresis band: 55 V holds whatever it had
    DriveState h; in = DriveInputs{}; in.dtiFresh = true; t = 5000;
    in.busV = 380; t = run(h, t, 700, in); in.busV = 55; t = run(h, t, 300, in);
    CHECK(h.state() == DriveState::TS_ON, "bus in 50..60 V band holds TS_ON (no flap)");

    // boot with start button HELD, TS already on: must not start
    DriveState b; in = DriveInputs{}; in.dtiFresh = true; in.busV = 380;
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
    CHECK(o.torqueCmd > 0.0f && o.torqueCmd <= 5.0f + 1e-3f, "entering DRIVE: torque ramps from 0 (<=5 %/step)");
    step(full1, full2, 0, true, o);
    CHECK(o.torqueCmd > 5.0f && o.torqueCmd <= 10.0f + 1e-3f, "keeps ramping, no jump");
    step(full1, full2, 0, false, o);
    CHECK(o.torqueCmd == 0.0f, "leaving DRIVE cuts torque instantly");

    VcuApp app2; // fresh: brake light hysteresis
    auto bl = [&](uint16_t bp) {
        for (int i = 0; i < 40; i++) app2.sample(0, 0, bp);
        now += 20; VcuInputs vi{ now, now, dti, true }; VcuOutputs oo{}; app2.control(vi, oo); return oo; };
    uint16_t bpsAt10 = (uint16_t)(VcuCal::BPS_PRESSED_ADC * 0.12), bpsAt8 = (uint16_t)(VcuCal::BPS_PRESSED_ADC * 0.08),
             bpsAt3  = (uint16_t)(VcuCal::BPS_PRESSED_ADC * 0.03);
    CHECK(!bl(0).brakeLight, "brake light off at rest");
    CHECK(bl(bpsAt10).brakeLight, "brake light on at ~12 % pressure");
    CHECK(bl(bpsAt8).brakeLight, "stays on at ~8 % (hysteresis band)");
    CHECK(!bl(bpsAt3).brakeLight, "off again below 6 %");

    printf("\n%s (%d failures)\n", fails ? "FAILED" : "ALL PASSED", fails);
    return fails ? 1 : 0;
}
