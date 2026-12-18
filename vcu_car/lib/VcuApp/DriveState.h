/*
 * DriveState - the start-up / ready-to-drive (R2D) sequence.
 * ===========================================================
 * Pure logic, no hardware and no RTOS (same rule as VcuApp), so it can be
 * tested on a PC. The caller feeds it the car's observable state every command
 * cycle and acts on driveAllowed() / buzzer().
 *
 * Precharge itself is HARDWARE (precharge PCB + AMS) and is not controlled here.
 * The VCU only OBSERVES the result: tractive-system "ON" = the inverter is
 * talking on CAN and is NOT reporting its undervoltage fault, held for
 * TS_DEBOUNCE_MS. (The DTI raises undervoltage whenever its DC bus is below its
 * own limit, so it is the inverter's own judgement of "TS is up".)
 *
 *   IDLE     TS off (undervoltage, or inverter feedback lost). No torque.
 *      | no undervoltage for TS_DEBOUNCE_MS
 *   TS_ON    TS energised, waiting for the driver. No torque.
 *      | BPS above threshold AND start button pressed (a fresh press, not held)
 *   BUZZER   R2D buzzer sounds for BUZZER_MS. No torque.
 *      | BUZZER_MS elapsed
 *   DRIVE    torque allowed.
 *
 * Exits (always to a state that needs the driver to repeat the sequence):
 *   any state  -> IDLE   : TS lost (undervoltage) or inverter feedback stale
 *   BUZZER/DRIVE -> TS_ON: stale CAN or inverter fault
 * A car that resets while the TS is already on comes up in TS_ON, never DRIVE:
 * a reboot can never silently re-arm torque.
 */
#pragma once
#include <stdint.h>

namespace DriveCal {
    constexpr uint32_t TS_DEBOUNCE_MS = 500;     // no-undervoltage must hold this long
    constexpr uint32_t BUZZER_MS      = 2000;    // FS: R2D sound 1-3 s
}

struct DriveInputs {
    uint32_t nowMs;
    bool     undervolt;     // inverter reports its undervoltage fault (TS off)
    bool     dtiFresh;      // inverter feedback is recent (not stale)
    bool     brakePressed;  // BPS above VcuCal::BPS_ON_ADC
    bool     startPressed;  // start button currently pressed (debounced by caller or not: edge logic below)
    bool     fault;         // stale CAN or inverter fault
};

class DriveState {
public:
    enum State : uint8_t { IDLE = 0, TS_ON = 1, BUZZER = 2, DRIVE = 3 };

    void update(const DriveInputs &in) {
        // ---- tractive-system observed ON/OFF: drops at once, rises debounced ----
        if (!in.dtiFresh || in.undervolt) {
            tsOk_ = false; tsSince_ = 0;
        } else {
            if (tsSince_ == 0) tsSince_ = in.nowMs ? in.nowMs : 1;
            if ((uint32_t)(in.nowMs - tsSince_) >= DriveCal::TS_DEBOUNCE_MS) tsOk_ = true;
        }

        // ---- start button: act only on a fresh press ----
        bool startEdge = in.startPressed && !startPrev_;
        startPrev_ = in.startPressed;

        switch (state_) {
        case IDLE:
            if (tsOk_) state_ = TS_ON;
            break;
        case TS_ON:
            if (!tsOk_)                              state_ = IDLE;
            else if (startEdge && in.brakePressed && !in.fault) {
                state_ = BUZZER; buzzStart_ = in.nowMs;
            }
            break;
        case BUZZER:
            if (!tsOk_)                              state_ = IDLE;
            else if (in.fault)                       state_ = TS_ON;
            else if ((uint32_t)(in.nowMs - buzzStart_) >= DriveCal::BUZZER_MS)
                                                     state_ = DRIVE;
            break;
        case DRIVE:
            if (!tsOk_)                              state_ = IDLE;
            else if (in.fault)                       state_ = TS_ON;
            break;
        }
    }

    State state()        const { return state_; }
    bool  driveAllowed() const { return state_ == DRIVE; }
    bool  buzzer()       const { return state_ == BUZZER; }

    static const char *name(State s) {
        switch (s) { case IDLE: return "IDLE"; case TS_ON: return "TS_ON";
                     case BUZZER: return "R2D_BUZZ"; default: return "DRIVE"; }
    }

private:
    State    state_     = IDLE;
    bool     tsOk_      = false;
    uint32_t tsSince_   = 0;
    bool     startPrev_ = true;   // true at boot: a button held through power-up
                                  // must be released and pressed again
    uint32_t buzzStart_ = 0;
};
