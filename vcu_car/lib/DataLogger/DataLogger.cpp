#include "DataLogger.h"

bool DataLogger::begin(const char* baseName, int csPin) {
    if (!SD.begin(csPin)) {
        Serial.println("SD: SD.begin FAILED - no card, not seated, or not FAT32");
        return (ok_ = false);
    }

    int idx = 0; String fn;
    do { fn = String(baseName) + String(idx++) + ".csv"; } while (SD.exists(fn.c_str()));

    file_ = SD.open(fn.c_str(), FILE_WRITE);
    if (!file_) {
        Serial.println("SD: card OK but file open FAILED - " + fn);
        return (ok_ = false);
    }

    file_.println(
        "t_ms,apps1ADC,apps1Pct,apps2ADC,apps2Pct,pedalPct,bpsADC,brakePct,"
        "bppc,canStale,invFault,implaus,scsOpen,appsOpen,state,brakeLight,torqueCmd,"
        "erpm,duty,vin,iac,idc,ctrlTemp,motTemp,fault,id,iq,vLim,pLim,driveEn");
    file_.flush();
    Serial.println("SD logging -> " + fn);
    lastFlushMs_ = millis();
    failStreak_  = 0;
    return (ok_ = true);
}

void DataLogger::logRow(uint32_t t_ms, const VcuOutputs& o,
                        bool scsOpen, bool appsOpen, uint8_t drvState,
                        const DTI550_Data& d) {
    if (!ok_) return;

    size_t n = file_.printf(
        "%lu,%u,%.1f,%u,%.1f,%.1f,%u,%.1f,"
        "%d,%d,%d,%d,%d,%d,%u,%d,%.1f,"
        "%.0f,%.1f,%.1f,%.1f,%.1f,%.1f,%.1f,%u,%.2f,%.2f,%d,%d,%u\n",
        (unsigned long)t_ms,
        o.appsADC, o.apps1Pct, o.apps2ADC, o.apps2Pct, o.pedalPct,
        o.bpsADC, o.brakePct,
        o.bppcCut ? 1 : 0, o.canStale ? 1 : 0, o.invFault ? 1 : 0,
        o.appsImplaus ? 1 : 0, scsOpen ? 1 : 0, appsOpen ? 1 : 0,
        (unsigned)drvState, o.brakeLight ? 1 : 0, o.torqueCmd,
        d.Actual_ERPM, d.Actual_Duty, d.Actual_InputVoltage,
        d.Actual_ACCurrent, d.Actual_DCCurrent, d.Actual_TempController, d.Actual_TempMotor,
        (unsigned)d.Actual_FaultCode, d.Actual_FOC_id, d.Actual_FOC_iq,
        d.Input_voltage_limit ? 1 : 0, d.Power_limit ? 1 : 0, (unsigned)d.Drive_enable);

    // A write that stores nothing means the card was pulled or the FS is
    // failing. Tolerate a glitch, but after MAX_FAILS in a row give up so the
    // health line reports SD:FAIL instead of silently claiming to log.
    if (n == 0) {
        if (++failStreak_ >= MAX_FAILS) {
            ok_ = false;
            Serial.println("SD: writes failing - logging stopped");
        }
        return;
    }
    failStreak_ = 0;

    if ((uint32_t)(millis() - lastFlushMs_) >= FLUSH_MS) {
        file_.flush();                 // periodic sync, not per row
        lastFlushMs_ = millis();
    }
}
