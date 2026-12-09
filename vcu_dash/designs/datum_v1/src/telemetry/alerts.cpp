#include "alerts.h"

Alert alert_evaluate(const Telemetry& t) {
    if (t.booting) {
        if (t.bootFailed && t.bootStep < cfg::N_BOOT) return {ALERT_FAULT, "CHECK FAILED", cfg::BOOT_NAMES[t.bootStep]};
        return {ALERT_NONE, "", ""};
    }
    // faults: the car has stopped making torque
    if (t.sdcKnown) {
        for (int i = 0; i < cfg::N_SDC; i++)
            if (!(t.sdcClosed & (1u << i))) return {ALERT_FAULT, "SHUTDOWN CIRCUIT OPEN", cfg::SDC_NAMES[i]};
    }
    if (!t.imdOk)      return {ALERT_FAULT, "INSULATION FAULT", "TRACTIVE SYSTEM OFF"};
    if (!t.bmsOk)      return {ALERT_FAULT, "BMS FAULT", "TRACTIVE SYSTEM OFF"};
    if (t.invFault)    return {ALERT_FAULT, "INVERTER FAULT", "TORQUE CUT"};
    if (t.canStale)    return {ALERT_FAULT, "CAN LINK LOST", "TORQUE CUT"};
    if (t.appsImplaus) return {ALERT_FAULT, "APPS IMPLAUSIBLE", "TORQUE CUT"};
    if (t.bppcCut)     return {ALERT_FAULT, "BRAKE + THROTTLE", "RELEASE THROTTLE"};
    // limits: the car is still driving, with less
    if (t.limTemp)     return {ALERT_LIMIT, "TEMPERATURE HIGH", "TORQUE DERATED"};
    if (t.limPower)    return {ALERT_LIMIT, "POWER LIMIT", "TORQUE LIMITED"};
    if (t.limCurrent)  return {ALERT_LIMIT, "CURRENT LIMIT", "TORQUE LIMITED"};
    if (t.limRpm)      return {ALERT_LIMIT, "RPM LIMIT", "TORQUE LIMITED"};
    return {ALERT_NONE, "", ""};
}
