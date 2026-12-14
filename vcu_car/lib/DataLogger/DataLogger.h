/*
 * DataLogger - fail-safe CSV logging to the Teensy 4.1 built-in microSD.
 * Logs the control state (both APPS channels, brake, every cut flag, relay
 * state) + the DBC-decoded DTI550 feedback struct.
 *   - begin() picks the next free "<base>N.csv" and writes the header.
 *   - logRow() writes one row; SD buffers it, we flush at most once/sec.
 *   - Never blocks the control path; if the card is absent or starts failing,
 *     ok() goes false and the caller keeps running (logging is optional, never
 *     safety-critical).
 */
#pragma once
#include <Arduino.h>
#include <SD.h>
#include "DTI550.h"
#include "VcuApp.h"

class DataLogger {
public:
    bool begin(const char* baseName, int csPin = BUILTIN_SDCARD);

    // scsOpen / appsOpen = the commanded state of the two safety relays
    // (true -> SDC opened by that relay).
    // drvState = DriveState::State (0 IDLE, 1 TS_ON, 2 R2D_BUZZ, 3 DRIVE)
    void logRow(uint32_t t_ms, const VcuOutputs& o,
                bool scsOpen, bool appsOpen, uint8_t drvState,
                const DTI550_Data& d);

    bool ok() const { return ok_; }

private:
    File     file_;
    bool     ok_ = false;
    uint8_t  failStreak_ = 0;
    uint32_t lastFlushMs_ = 0;
    static constexpr uint32_t FLUSH_MS = 1000;
    static constexpr uint8_t  MAX_FAILS = 3;   // consecutive failed writes -> stop logging
};
