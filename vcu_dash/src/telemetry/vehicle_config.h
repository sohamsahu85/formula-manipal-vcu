#pragma once
#include <stdint.h>

// Car-specific constants the dash scales its instruments by.
// PLACEHOLDERS: replace with the real accumulator layout, datasheet limits and
// shutdown-circuit order before trusting anything on screen.
namespace cfg {
constexpr float POWER_LIMIT_KW = 80.0f;    // FS rules limit; the blade's fixed notch
constexpr float KW_PER_SEGMENT = 2.5f;     // one blade segment
constexpr float PACK_KWH       = 7.2f;
constexpr int   N_CELLS        = 96;       // series cells
constexpr int   N_SEGMENTS     = 6;        // accumulator segments with temperature sensing

constexpr float T_MOTOR_LIMIT   = 100.0f;  // deg C
constexpr float T_INV_LIMIT     = 85.0f;
constexpr float T_COOLANT_LIMIT = 65.0f;
constexpr float T_PACK_LIMIT    = 60.0f;
constexpr float DERATE_FRACTION = 0.9f;    // derating zone starts at this fraction of a limit

constexpr int   CELL_DEV_FULLSCALE_MV = 50;   // cell strip full height
constexpr float TS_ON_VOLT            = 60.0f;

// Shutdown circuit, in series order. Bit i of Telemetry::sdcClosed = node i closed.
constexpr int N_SDC = 8;
constexpr const char* SDC_NAMES[N_SDC] = {"BSPD", "IMD", "AMS", "INERTIA", "BOTS", "E-STOP L", "E-STOP R", "TSMS"};

// Boot checks, in order. Telemetry::bootStep = number of checks passed.
constexpr int N_BOOT = 7;
constexpr const char* BOOT_NAMES[N_BOOT] = {"VCU", "CAN BUS", "BMS", "IMD", "INVERTER", "SENSORS", "PRECHARGE"};
constexpr const char* BOOT_WAIT[N_BOOT]  = {"STARTING CONTROL LOOP", "WAITING FOR BUS TRAFFIC", "WAITING FOR CELL DATA",
                                            "WAITING FOR INSULATION STATUS", "WAITING FOR CAN HEARTBEAT",
                                            "VALIDATING APPS AND BRAKE", "CHARGING DC LINK"};
}  // namespace cfg
