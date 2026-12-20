/*
 * Formula Manipal VCU - CAR firmware on miniOS  -  Teensy 4.1
 * ===========================================================
 * Runs the car-specific VcuApp control law (vendored in lib/VcuApp: dual-APPS
 * T11.8 plausibility, BPPC, stale-CAN / inverter-fault cuts, slew limit) on the
 * validated miniOS kernel (lib/miniOS). This is the car's working copy; the
 * frozen references (../vcu_minios, ../vcu_freertos, ../shared_libs) are not
 * touched by changes made here.
 *
 * Task table (mirrors the FreeRTOS build's ordering)
 *   controlTask    prio 7  1 kHz   sample -> (50 Hz) control -> CAN TX
 *   canRxTask      prio 6  poll    drain CAN -> DTI550_decode()
 *   watchdogTask   prio 5  10 Hz   cooperative check-in monitor
 *   logTask        prio 2  50 Hz   SD writes (blocking I/O, low priority)
 *   telemetryTask  prio 1  10 Hz   Serial (lowest)
 *
 * Two deliberate differences from the FreeRTOS adapter, and why:
 *   - miniOS has no queues yet, so Control hands off a mutex-guarded snapshot
 *     instead. Same "never block the control path" property: Control uses a
 *     0-timeout take and simply skips the handoff if the mutex is busy.
 *   - miniOS mutexes can spuriously fail (documented Phase-1 limitation), so
 *     every take is best-effort with a known-good fallback.
 */

#include <Arduino.h>
#include <FlexCAN_T4.h>
#include <EEPROM.h>
#include "miniOS.h"
#include "DTI550.h"
#include "VcuApp.h"
#include "DriveState.h"
#include "VcuSelfTest.h"
#include "DataLogger.h"

void DTI550_decode(const CAN_message_t &msg);

// ---------------- Pins / rates ----------------
// VCU PCB (confirmed 2026-08-29): APPS1=A8, APPS2=A7, BPS=A6. Both APPS
// channels feed the dual-sensor T11.8 plausibility check; 12-bit reads, with
// the measured calibration in VcuCal (VcuApp.h).
#define APPS_PIN  A8        // APPS1 (5 V sensor via x0.662 divider)
#define APPS2_PIN A7         // APPS2 (3.3 V sensor via x0.675 divider)
#define BPS_PIN   A6         // BPS

// ---- driver-interface I/O (start button, R2D buzzer, brake light) ----------
// BRAKE LIGHT: Teensy pin 33 (MCLK2), net "Brake Light sig" on the VCU PCB.
// START: active LOW in both modes: ~3.3 V at rest (internal 22k pullup), the
//   button pulls the pin to GND. Pin + mode chosen below:
//     digital (START_ANALOG = false): pin 5, HIGH released, LOW pressed
//     analog  (START_ANALOG = true) : e.g. A5 = pin 19, pressed < START_PRESS_ADC,
//                                     released > START_RELEASE_ADC (hysteresis)
//   The pin is 3.3 V only: NEVER feed it 5 V or 12 V directly.
// BUZZER: Teensy pin 34 (active HIGH: LOW at rest, HIGH for the 2 s R2D sound).
#define START_BTN_PIN    A5   // start button input: A5 = pin 19, ANALOG. Digital option: pin 5
static const bool START_ANALOG = true;    // false = digital read, true = analog
#define BUZZER_PIN       34   // R2D buzzer output
#define BRAKE_LIGHT_PIN  33   // MCLK2 -> brake light driver
// Polarity: VERIFY on the bench. Start button: analog, active LOW (see above);
// buzzer / brake-light drivers assumed active HIGH.
static const int OUT_ON_LEVEL        = HIGH;
// Analog read with hysteresis: 12-bit, 3.3 V full scale.
// Measured on the car (A5, pin 19, 2026-12-20): released 1314 (1.06 V; the
// board loads the pin ~10k to GND against the 22k pullup), pressed <= 591
// (0.48 V). Thresholds sit between them with ~200 counts margin each side.
static const uint16_t START_PRESS_ADC   = 800;    // < 0.64 V -> pressed
static const uint16_t START_RELEASE_ADC = 1100;   // > 0.89 V -> released
static volatile uint16_t startAdc = 0;            // last raw reading (telemetry)
static inline bool readStartRaw() {
    static bool pressed = false;
    if (START_BTN_PIN < 0) return false;
    if (!START_ANALOG) {                              // digital: LOW = pressed
        bool high = digitalRead(START_BTN_PIN) == HIGH;
        startAdc = high ? 4095 : 0;                   // shown as HIGH / LOW
        return !high;
    }
    uint16_t v = analogRead(START_BTN_PIN);
    startAdc = v;
    if (v < START_PRESS_ADC)        pressed = true;
    else if (v > START_RELEASE_ADC) pressed = false;   // between: hold
    return pressed;
}
// Debounced start button, called once per 50 Hz command cycle: the state only
// changes after START_DEBOUNCE identical reads in a row (3 x 20 ms = 60 ms), so
// contact bounce or a noise spike on the harness never counts as a press.
// Starts "pressed" so a button held through boot is ignored until released.
static const uint8_t START_DEBOUNCE = 3;

// !!! BENCH TEST SWITCH - start button + buzzer only, NO DRIVING !!!
// true -> the start sequence ignores the TS / undervoltage, CAN-stale and
// inverter-fault conditions (so it runs with no inverter or HV), and
// drive-enable + torque are FORCED to 0 in every state, even DRIVE.
// Sequence on the bench: brake (BPS > threshold) + start -> buzzer 2 s -> DRIVE
// shown on telemetry, but the inverter is never enabled.
// Set false for the real car (undervoltage TS check + drive-enable come back).
static const bool R2D_BENCH_TEST = false;
static bool readStart() {
    static bool    stable = true;
    static uint8_t count  = 0;
    bool raw = readStartRaw();
    if (raw == stable) { count = 0; return stable; }
    if (++count >= START_DEBOUNCE) { stable = raw; count = 0; }
    return stable;
}
static inline void writeOut(int pin, bool on) {
    if (pin >= 0) digitalWriteFast(pin, on ? OUT_ON_LEVEL : !OUT_ON_LEVEL);
}

// ---- 12 V safety relay outputs (VCU PCB, SR11-12V-200-2C via AO3400A) ----
//   APPS RLY (pin 9,  Q18) : implausibility relay
//   SCS  RLY (pin 10, Q16) : shutdown-circuit relay
//
// Wiring (from the relay-logic schematic): AO3400A is an N-channel low-side
// driver (pin HIGH -> coil energized). The SDC passes through the relays' NC
// contacts (SDC IN -> SDC APPS -> SDC OUT). Therefore this is ENERGIZE-TO-OPEN:
//   pin LOW  -> coil de-energized -> NC closed -> SDC loop CLOSED  -> RUN
//   pin HIGH -> coil energized    -> contact open -> SDC loop OPEN -> SHUTDOWN
// So SAFE (shut down) = drive HIGH; RUN (allow) = drive LOW.
//
// >>> VERIFY WITH A METER BEFORE HV: drive the pin HIGH and confirm continuity
//     COM_1<->NC_1 (SDC path) actually OPENS. If HIGH keeps it closed, the two
//     levels below are swapped. Getting this backwards means the VCU cannot open
//     the shutdown circuit on a fault -- the dangerous failure. <<<
#define APPS_RLY_PIN 9
#define SCS_RLY_PIN  10
static const int RELAY_SAFE_LEVEL = HIGH;   // energize -> open SDC -> shutdown
static const int RELAY_RUN_LEVEL  = LOW;    // de-energize -> NC closed -> run
// Hold both relays SAFE (SDC open) for this long after boot, regardless of
// state, so a reset can never release the shutdown circuit before the VCU has
// proven itself healthy.
static const uint32_t RELAY_SAFE_START_MS = 1000;
static const uint32_t CMD_DIVIDER  = 20;     // 1 kHz / 20 -> 50 Hz
static const uint32_t TELEMETRY_MS = 100;
static const uint32_t WATCHDOG_MS  = 100;

// ---------------- DTI command frames (identical to the FreeRTOS adapter) ----
static const uint8_t NODE            = 4;
static const uint8_t PID_REL_CURRENT = 0x05;
static const uint8_t PID_REL_BRAKE   = 0x06;
static const uint8_t PID_DRIVE_EN    = 0x0C;
static inline bool isDtiFeedback(uint32_t id) {
    return id == 0x404 || id == 0x424 || id == 0x444 || id == 0x464 || id == 0x484;
}
static CAN_message_t cmdFrame(uint8_t pid) {
    CAN_message_t m = {};
    m.id = (pid << 5) | NODE;
    m.len = 8;
    for (int i = 0; i < 8; i++) m.buf[i] = 0xFF;
    return m;
}
static CAN_message_t dtiScaled(uint8_t pid, float pct) {
    if (pct < 0)   pct = 0;
    if (pct > 100) pct = 100;
    int16_t v = (int16_t)(pct * 10.0f);
    CAN_message_t m = cmdFrame(pid);
    m.buf[0] = (uint8_t)(v >> 8);
    m.buf[1] = (uint8_t)(v & 0xFF);
    return m;
}
static CAN_message_t dtiDriveEnable(bool en) {
    CAN_message_t m = cmdFrame(PID_DRIVE_EN);
    m.buf[0] = en ? 1 : 0;
    return m;
}

// ---------------- Shared objects ----------------
FlexCAN_T4<CAN2, RX_SIZE_256, TX_SIZE_16> Can2;
static VcuApp     app;                      // <-- the shared control logic
static DataLogger logger;

static OsMutex dtiMtx, canMtx, snapMtx;
static volatile uint32_t dtiLastUpdateMs = 0;

static DriveState drv;                      // start-up / ready-to-drive sequence

// ===================== static APPS / BPS mapping (on the car) =====================
/*
 * Measures the pedal endpoints ON THE CAR, through the same filters the control
 * law uses, and prints paste-ready VcuCal lines. Console 'a' starts, 'a' again
 * finishes. Car must be static: it refuses to start in DRIVE, and while it runs
 * ready-to-drive is blocked and torque / drive-enable are forced to 0.
 */
static volatile bool     calMode = false;
// A finished mapping is handed to the control task, which applies it at the
// start of its next 50 Hz cycle (VcuApp is only ever touched by that task).
static PedalCal          pendingCal;
static volatile bool     pendingCalReady = false;

// EEPROM record, so the mapping survives a power cycle. Magic + version +
// checksum: anything else on boot -> the compiled-in defaults are used.
static const int      CAL_EE_ADDR  = 0;
static const uint32_t CAL_EE_MAGIC = 0x4C414350;    // "PCAL"
struct CalRecord { uint32_t magic; uint16_t version; PedalCal cal; uint16_t sum; };
static uint16_t calSum(const PedalCal &c) {
    const uint8_t *b = (const uint8_t *)&c; uint16_t s = 0x5A5A;
    for (size_t i = 0; i < sizeof c; i++) s = (uint16_t)((s << 1 | s >> 15) ^ b[i]);
    return s;
}
static void calSave(const PedalCal &c) {        // telemetry task, car static
    CalRecord r{ CAL_EE_MAGIC, 1, c, calSum(c) };
    EEPROM.put(CAL_EE_ADDR, r);
}
static bool calLoad(PedalCal &c) {
    CalRecord r; EEPROM.get(CAL_EE_ADDR, r);
    if (r.magic != CAL_EE_MAGIC || r.version != 1 || r.sum != calSum(r.cal)) return false;
    if (!VcuApp::pedalCalValid(r.cal)) return false;
    c = r.cal; return true;
}
static void calPrint(const char *tag, const PedalCal &c) {
    Serial.printf("%s APPS1 %u..%u  APPS2 %u..%u  BPS 0..%u  | torque cap %.0f %%\n", tag,
                  c.apps1Lo, c.apps1Hi, c.apps2Lo, c.apps2Hi, c.bpsHi,
                  (double)VcuCal::TORQUE_LIMIT_PCT);
}
static volatile uint16_t calLo[3], calHi[3];  // APPS1, APPS2, BPS (filtered ADC)
static volatile uint16_t calNow[3];
static void calReset() {
    for (int i = 0; i < 3; i++) { calLo[i] = 0xFFFF; calHi[i] = 0; }
}
static inline void calSample(const VcuOutputs &o) {
    uint16_t v[3] = { o.appsADC, o.apps2ADC, o.bpsADC };
    for (int i = 0; i < 3; i++) {
        calNow[i] = v[i];
        if (v[i] < calLo[i]) calLo[i] = v[i];
        if (v[i] > calHi[i]) calHi[i] = v[i];
    }
}

struct Snapshot { VcuOutputs out; DTI550_Data dti; uint32_t t_ms; uint8_t drv; bool start; uint16_t startAdc;
                  bool den; bool denOk; bool buz; };  // drive-enable value sent, CAN write ok, buzzer pin
static Snapshot      shared;                // Control -> Log / Telemetry
static volatile bool sharedFresh = false;   // set by Control, cleared by Log

// Measured control-loop rate, target 1000 Hz. Printed alongside the kernel tick
// rate and millis() so the three can be cross-checked: a wrong reading in only
// one of them localises the fault (loop vs kernel tick vs SysTick).
static volatile uint32_t ctrlLoops = 0;

// ===================== signal scope (bench diagnostic) =====================
/*
 * A software oscilloscope on the APPS/BPS chain, tapped exactly where the
 * controller reads it -- raw ADC and the median+EMA output, side by side. This
 * is how you SEE whether the pedal filtering is earning its place instead of
 * guessing: arm a capture, wiggle the pedal (or inject EMI), and compare traces.
 *
 * OFF by default. The capture path is a few array writes guarded by a flag, run
 * inside the 1 kHz control task -- it does NOT touch the control decision, and
 * costs nothing when idle. All output happens in the low-priority telemetry
 * task, so scoping can never delay a torque command.
 *
 * Console commands (see telemetryTask): c=capture  l=live  x=stop  t=telemetry
 */
static const uint16_t SCOPE_N = 1000;        // single-shot depth: 1 s @ 1 kHz
struct ScopeRow { uint16_t rawA, filtA, rawB, filtB; };
static ScopeRow          scopeBuf[SCOPE_N];
static volatile uint16_t scopeIdx   = 0;
static volatile bool     scopeArmed = false; // filling the single-shot buffer
static volatile bool     scopeReady = false; // buffer full, ready to dump
static volatile bool     scopeLive  = false; // continuous Serial-Plotter stream
// latest sample for the live stream (16-bit stores are atomic on Cortex-M)
static volatile uint16_t liveRawA, liveFiltA, liveRawB, liveFiltB;

// Called every control tick with the values as the controller actually sees
// them. Full-rate (1 kHz) capture is what lets it catch single EMI spikes that
// a decimated print would step right over.
static inline void scopeSample(uint16_t rawA, float filtA,
                               uint16_t rawB, float filtB) {
    uint16_t fA = (uint16_t)(filtA + 0.5f), fB = (uint16_t)(filtB + 0.5f);
    liveRawA = rawA; liveFiltA = fA;
    liveRawB = rawB; liveFiltB = fB;
    if (scopeArmed && scopeIdx < SCOPE_N) {
        scopeBuf[scopeIdx] = { rawA, fA, rawB, fB };
        if (++scopeIdx >= SCOPE_N) { scopeArmed = false; scopeReady = true; }
    }
}

// ===================== canRxTask (prio 6) =====================
static void canRxTask(void *) {
    osWatchdogRegister();
    CAN_message_t rx;
    for (;;) {
        bool got = false;
        if (osMutexTake(&canMtx, 2)) { got = Can2.read(rx); osMutexGive(&canMtx); }
        if (got) {
            if (osMutexTake(&dtiMtx, 2)) { DTI550_decode(rx); osMutexGive(&dtiMtx); }
            if (isDtiFeedback(rx.id)) dtiLastUpdateMs = millis();
        } else {
            osSleep(1);
        }
        osTaskCheckIn();
    }
}

// Drive the two 12 V safety relays from the current safety state, fail-safe.
// SAFE = drive the coil to OPEN the SDC (shutdown). Both relays are in series in
// the shutdown circuit, so opening EITHER shuts the car down.
//   APPS relay <- T11.8 APPS implausibility
//   SCS  relay <- system-loss faults (stale CAN, inverter fault)
// During the safe-start window after boot, both are held SAFE (SDC open) so a
// reset never releases the shutdown circuit before the VCU is proven healthy.
// (Watchdog + full R2D arming gating come with the Phase-2 state machine.)
// Single source of truth for "is this relay commanding the SDC open?", so the
// relay driver, the SD log and the telemetry line can never disagree.
static inline void relayStates(const VcuOutputs &out, uint32_t nowMs,
                               bool &scsOpen, bool &appsOpen) {
    bool bootHold = (nowMs < RELAY_SAFE_START_MS);
    appsOpen = bootHold || out.appsImplaus;
    scsOpen  = bootHold || out.canStale || out.invFault;
}

static void driveRelays(const VcuOutputs &out) {
    bool scsSafe, appsSafe;
    relayStates(out, millis(), scsSafe, appsSafe);
    digitalWriteFast(APPS_RLY_PIN, appsSafe ? RELAY_SAFE_LEVEL : RELAY_RUN_LEVEL);
    digitalWriteFast(SCS_RLY_PIN,  scsSafe  ? RELAY_SAFE_LEVEL : RELAY_RUN_LEVEL);
}

// ===================== controlTask (prio 7) =====================
static void controlTask(void *) {
    osWatchdogRegister();

    // Trim the kernel tick to exactly 1 kHz before any control decision is made.
    // Everything downstream -- the 50 Hz divider, the slew limit, every timeout
    // -- is denominated in ticks, so a few percent here shifts all of it.
    osTickCalibrate(1000);

    uint32_t    div = 0;
    DTI550_Data dtiCopy{};                  // last known-good feedback
    VcuOutputs  lastOut{};                  // previous cycle, feeds the R2D sequence
    uint32_t    nextWake = osTickCount();   // absolute deadline (drift-free)

    for (;;) {
        // --- 1 kHz: filtering only (dual APPS + brake) ---
        uint16_t rawA1 = analogRead(APPS_PIN);    // APPS1 (A8)
        uint16_t rawA2 = analogRead(APPS2_PIN);   // APPS2 (A7)
        uint16_t rawB  = analogRead(BPS_PIN);     // BPS   (A6)
        app.sample(rawA1, rawA2, rawB);
        scopeSample(rawA1, app.appsFiltered(), rawB, app.bpsFiltered());

        // --- 50 Hz: the control decision ---
        if (++div >= CMD_DIVIDER) {
            div = 0;

            // apply a freshly finished pedal mapping (never while in DRIVE)
            if (pendingCalReady && drv.state() != DriveState::DRIVE) {
                app.setPedalCal(pendingCal);
                pendingCalReady = false;
            }

            // best-effort: keep the previous copy rather than stall the safety path
            if (osMutexTake(&dtiMtx, 1)) { dtiCopy = dti550; osMutexGive(&dtiMtx); }

            // ---- start-up sequence: decides whether torque is allowed at all ----
            // Fed from the PREVIOUS cycle's outputs (20 ms old). That lag only
            // affects state transitions; the fault cuts inside control() act on
            // fresh data in the same cycle.
            uint32_t now = millis();
            DriveInputs di;
            di.nowMs        = now;
            di.undervolt    = !R2D_BENCH_TEST &&
                              (dtiCopy.Actual_FaultCode == VcuCal::DTI_FAULT_UNDERVOLTAGE);
            di.dtiFresh     = R2D_BENCH_TEST ||
                              ((dtiLastUpdateMs != 0) &&
                               ((uint32_t)(now - dtiLastUpdateMs) <= VcuCal::CAN_TIMEOUT_MS));
            di.brakePressed = lastOut.bpsADC > VcuCal::BPS_ON_ADC;
            di.startPressed = readStart() && !calMode;   // no R2D while mapping pedals
            di.fault        = !R2D_BENCH_TEST && (lastOut.canStale || lastOut.invFault);
            drv.update(di);
            bool allow = !R2D_BENCH_TEST && drv.driveAllowed() && !calMode;  // bench: never

            VcuInputs  in{ now, dtiLastUpdateMs, dtiCopy, allow };
            VcuOutputs out{};
            app.control(in, out);           // <-- identical call in both kernels
            lastOut = out;
            if (calMode) calSample(out);

            // Hardware safety outputs first: open the SDC on a fault before (or
            // alongside) commanding zero torque over CAN.
            driveRelays(out);

            // Driver-interface outputs. The brake light is purely the pressure
            // threshold; it never depends on the drive state or any fault.
            writeOut(BRAKE_LIGHT_PIN, out.brakeLight);
            writeOut(BUZZER_PIN,      drv.buzzer());

            // Commands go out EVERY 20 ms from boot, in every state, so the
            // inverter always sees a live VCU on CAN. Drive-enable is 0 (and the
            // current command 0) until R2D completes; in DRIVE it is 1 and the
            // pedal command follows, continuously.
            bool denOk = false;                 // did the drive-enable frame go out?
            if (osMutexTake(&canMtx, 2)) {
                denOk = Can2.write(dtiDriveEnable(allow)) > 0;
                Can2.write(out.sendBrake ? dtiScaled(PID_REL_BRAKE, out.brakePct)
                                         : dtiScaled(PID_REL_CURRENT, out.torqueCmd));
                osMutexGive(&canMtx);
            }

            // hand off to the low-priority tasks; skip if busy (never block)
            if (osMutexTake(&snapMtx, 0)) {
                shared = Snapshot{ out, dtiCopy, millis(), (uint8_t)drv.state(), di.startPressed,
                                   startAdc,
                                   allow, denOk, drv.buzzer() };
                sharedFresh = true;
                osMutexGive(&snapMtx);
            }
        }

        ctrlLoops++;                        // for the measured-rate readout
        osTaskCheckIn();
        // Drift-free 1 kHz: osSleep(1) would give 1 ms PLUS the work time, so the
        // period would stretch by however long the cycle took.
        osSleepUntil(&nextWake, 1);
    }
}

// ===================== logTask (prio 2) =====================
static void logTask(void *) {
    for (;;) {
        Snapshot s; bool have = false;
        if (osMutexTake(&snapMtx, 5)) {
            if (sharedFresh) { s = shared; sharedFresh = false; have = true; }
            osMutexGive(&snapMtx);
        }
        if (have) {
            bool scsOpen, appsOpen;
            relayStates(s.out, s.t_ms, scsOpen, appsOpen);
            logger.logRow(s.t_ms, s.out, scsOpen, appsOpen, s.drv, s.dti);
        }
        osSleep(20);                        // 50 Hz, matching the command rate
    }
}

// Dump a completed single-shot capture as CSV. Runs in the telemetry task, so
// even though it is a long blocking print it cannot delay the control loop.
static void scopeDump() {
    Serial.println(F("# scope capture: 1000 samples @ 1 kHz"));
    Serial.println(F("i,apps_raw,apps_filt,bps_raw,bps_filt"));
    for (uint16_t i = 0; i < SCOPE_N; i++)
        Serial.printf("%u,%u,%u,%u,%u\n", i,
                      scopeBuf[i].rawA, scopeBuf[i].filtA,
                      scopeBuf[i].rawB, scopeBuf[i].filtB);
    Serial.println(F("# end"));
}

// Phase-3 comparison: run the shared input script through a FRESH VcuApp and
// print each output row as bare CSV (no kernel tag) so the miniOS and FreeRTOS
// logs diff to zero when the kernels are equivalent.
static void selfTestSink(int i, const VcuTestStep &in, const VcuOutputs &out) {
    Serial.printf("%d,%u,%u,%u,%u,%u,%.3f,%.3f,%d,%d,%d,%.3f,%d\n",
        i, in.apps, in.bps, in.fault, in.ageMs,
        out.appsADC, out.pedalPct, out.brakePct,
        out.bppcCut ? 1 : 0, out.canStale ? 1 : 0, out.invFault ? 1 : 0,
        out.torqueCmd, out.sendBrake ? 1 : 0);
}
static void runSelfTest() {
    Serial.println(F("# selftest begin "
        "step,apps,bps,fault,age,appsADC,pedalPct,brakePct,bppc,stale,inv,torque,sendBrake"));
    VcuApp t;                                   // own instance; live controller untouched
    vcuSelfTest(t, selfTestSink);
    Serial.println(F("# selftest end"));
}

// Soak diagnostic: per-task stack high-water. Prints the WORST-CASE stack use
// seen so far (total - free). If these numbers grow between the start and end
// of a long soak, a task is leaking stack. Also prints uptime and the CAN
// freshness so one line captures overall health.
static void stackDump() {
    Serial.printf("# stacks uptime_ms %lu\n", (unsigned long)millis());
    uint32_t total = osStackTotalWords();
    for (int i = 0; i < osTaskCount(); i++) {
        const char *nm = osTaskName(i);
        if (!nm) continue;
        uint32_t freeW = osStackFreeWords(i);
        Serial.printf("#   %-6s used %4lu / %lu words  (free %lu)\n",
                      nm, (unsigned long)(total - freeW), (unsigned long)total,
                      (unsigned long)freeW);
    }
}

// Static pedal mapping: 'a' starts, 'a' again prints the result.
static void calReport() {
    static const char *nm[3] = { "APPS1 (A8)", "APPS2 (A7)", "BPS   (A6)" };
    Serial.println(F("\n# ===== APPS / BPS mapping result (filtered ADC, 12-bit) ====="));
    bool ok = true;
    for (int i = 0; i < 3; i++) {
        uint16_t lo = calLo[i] == 0xFFFF ? 0 : calLo[i], hi = calHi[i];
        Serial.printf("#   %s  rest %4u   full %4u   span %4u\n", nm[i], lo, hi,
                      hi > lo ? hi - lo : 0);
        if (hi <= lo || hi - lo < 500) {
            Serial.printf("#   !! %s barely moved: sweep it fully, or check wiring\n", nm[i]);
            ok = false;
        }
        if (hi >= 4094) Serial.printf("#   !! %s hits the 4095 rail at full travel\n", nm[i]);
    }
    uint16_t bLo = calLo[2] == 0xFFFF ? 0 : calLo[2];
    if (bLo >= VcuCal::BPS_ON_ADC)
        Serial.printf("#   !! BPS rest %u >= BPS_ON_ADC %u: brake light would stay ON\n",
                      bLo, (unsigned)VcuCal::BPS_ON_ADC);
    if (!ok) { Serial.println(F("# mapping NOT valid - old mapping kept. Run it again ('a')")); return; }

    // Endpoints 3 % of span inside each end, so a pedal at rest reads a solid
    // 0 % and full travel reliably reaches 100 %.
    auto lo = [](int i) { return (uint16_t)(calLo[i] + (calHi[i] - calLo[i]) * 3 / 100); };
    auto hi = [](int i) { return (uint16_t)(calHi[i] - (calHi[i] - calLo[i]) * 3 / 100); };
    PedalCal c{ lo(0), hi(0), lo(1), hi(1), hi(2) };
    if (!VcuApp::pedalCalValid(c)) {
        Serial.println(F("# mapping failed the sanity check - old mapping kept"));
        return;
    }
    pendingCal = c; pendingCalReady = true;     // control task applies it next cycle
    calSave(c);                                 // and it survives a power cycle
    calPrint("# APPLIED + saved:", c);
    Serial.println(F("# (to make it the firmware default too, copy into VcuCal)"));
    Serial.println(F("# =============================================================="));
}
static void calToggle() {
    if (!calMode) {
        if (drv.state() == DriveState::DRIVE) {
            Serial.println(F("[cal] refused: car is in DRIVE. Leave DRIVE first."));
            return;
        }
        calReset();
        calMode = true;
        Serial.println(F("[cal] APPS/BPS mapping ON - R2D blocked, torque 0."));
        Serial.println(F("[cal] 1) pedals released 2 s  2) accelerator fully down/up x3"));
        Serial.println(F("[cal] 3) brake firmly x3  4) press 'a' again for the result"));
    } else {
        calMode = false;
        calReport();
        Serial.println(F("[cal] mapping OFF"));
    }
}

// Console: single non-blocking char selects the output mode.
static void scopeConsole() {
    while (Serial.available()) {
        switch (Serial.read()) {
            case 'T': runSelfTest(); break;     // Phase-3 kernel-equivalence test
            case 'k': stackDump();   break;     // soak: stack high-water marks
            case 'a': calToggle();   break;     // static APPS/BPS mapping on the car
            case 'z':                           // forget the saved mapping
                if (drv.state() == DriveState::DRIVE) {
                    Serial.println(F("[cal] refused: car is in DRIVE")); break;
                }
                pendingCal = PEDAL_CAL_DEFAULT; pendingCalReady = true;
                { CalRecord r{}; EEPROM.put(CAL_EE_ADDR, r); }
                calPrint("[cal] reset to firmware defaults:", PEDAL_CAL_DEFAULT);
                break;
            case 'p': calPrint("[cal] live:", app.pedalCal()); break;
            case 'c':                       // single-shot capture
                scopeIdx = 0; scopeReady = false; scopeArmed = true;
                Serial.println(F("[scope] capturing 1 s @ 1 kHz..."));
                break;
            case 'l':                       // live Serial-Plotter stream
                scopeLive = true;
                Serial.println(F("[scope] live (apps_raw apps_filt bps_raw bps_filt)"));
                break;
            case 'x':                       // stop live, back to telemetry
            case 't':
                scopeLive = false;
                Serial.println(F("[scope] telemetry"));
                break;
            case 'h':
                Serial.println(F("[scope] c=capture  l=live plot  x=stop  t=telemetry  a=pedal mapping  p=show mapping  z=reset mapping"));
                break;
            default: break;
        }
    }
}

// ===================== telemetryTask (prio 1) =====================
static void telemetryTask(void *) {
    // Timebase for the rate readouts. DWT_CYCCNT counts CORE cycles, so it is
    // only a valid clock while the core is actually running -- it halts on wfi.
    // That is exactly why miniOS's idle task spins instead of sleeping; see the
    // note on idleTask in miniOS.cpp. Do not reintroduce wfi without also
    // moving these measurements (and millis()-based timeouts) off this counter.
    ARM_DEMCR    |= ARM_DEMCR_TRCENA;
    ARM_DWT_CTRL |= ARM_DWT_CTRL_CYCCNTENA;
    const uint32_t cycPerMs = F_CPU_ACTUAL / 1000UL;

    uint32_t lastLoops = 0, lastMs = millis(),
             lastTick  = osTickCount(), lastCyc = ARM_DWT_CYCCNT;
    for (;;) {
        scopeConsole();                     // check for a mode command every pass

        // A finished capture takes priority: dump it, then carry on.
        if (scopeReady) { scopeDump(); scopeReady = false; lastCyc = ARM_DWT_CYCCNT; }

        // Live plot: stream the latest raw+filtered pair fast enough to see the
        // signal move. Tab-separated for the Arduino Serial Plotter.
        if (scopeLive) {
            Serial.printf("%u\t%u\t%u\t%u\n",
                          liveRawA, liveFiltA, liveRawB, liveFiltB);
            osSleep(20);                    // ~50 Hz
            continue;
        }

        // Mapping mode: show live value + min/max per channel, ~5 Hz.
        if (calMode) {
            Serial.printf("[cal] A1 %4u [%4u..%4u]  A2 %4u [%4u..%4u]  BPS %4u [%4u..%4u]\n",
                calNow[0], calLo[0] == 0xFFFF ? 0 : calLo[0], calHi[0],
                calNow[1], calLo[1] == 0xFFFF ? 0 : calLo[1], calHi[1],
                calNow[2], calLo[2] == 0xFFFF ? 0 : calLo[2], calHi[2]);
            osSleep(200);
            continue;
        }

        uint32_t cyc    = ARM_DWT_CYCCNT;
        uint32_t realMs = (cyc - lastCyc) / cycPerMs;      // TRUE elapsed time
        if (realMs < TELEMETRY_MS) { osSleep(5); continue; }

        Snapshot s; bool have = false;
        if (osMutexTake(&snapMtx, 5)) { s = shared; have = true; osMutexGive(&snapMtx); }

        uint32_t now   = millis();
        uint32_t loops = ctrlLoops, tick = osTickCount();
        uint32_t hz    = ((loops - lastLoops) * 1000UL) / realMs;  // control loops/sec
        uint32_t tps   = ((tick  - lastTick)  * 1000UL) / realMs;  // kernel ticks/sec
        uint32_t mps   = ((now   - lastMs)    * 1000UL) / realMs;  // millis()/sec: 1000 = honest
        lastLoops = loops; lastTick = tick; lastMs = now; lastCyc = cyc;

        if (have) {
            bool scsOpen, appsOpen;                              // relay -> SDC open
            relayStates(s.out, s.t_ms, scsOpen, appsOpen);
            char startStr[24];
            if (START_ANALOG) snprintf(startStr, sizeof startStr, "%u=%.2fV",
                                       (unsigned)s.startAdc, s.startAdc * 3.3f / 4095.0f);
            else              snprintf(startStr, sizeof startStr, "%s", s.startAdc ? "HIGH" : "LOW");
            Serial.printf("[mini] %s%s START %d(pin%d %s) A1 %u(%.0f%%) A2 %u(%.0f%%) %s BPS %u(%.0f%%)%s BPPC %s "
                          "stale %d inv %d | RLY scs:%s apps:%s | DEN %d(%s) BUZ %d | trq %.1f erpm %.0f Vin %.1f Flt %u | "
                          "ctrl %lu tick %lu millis %lu\n",
                VcuCal::APPS_CHECK_BYPASS ? (R2D_BENCH_TEST ? "!APPS-BYPASS! !BENCH-NO-DRIVE! " : "!APPS-BYPASS! ")
                                          : (R2D_BENCH_TEST ? "!BENCH-NO-DRIVE! " : ""),
                DriveState::name((DriveState::State)s.drv), s.start ? 1 : 0, (int)START_BTN_PIN, startStr,
                s.out.appsADC, s.out.apps1Pct, s.out.apps2ADC, s.out.apps2Pct,
                s.out.appsImplaus ? "IMPL" : (s.out.appsImplausSeen ? "IMPL*" : "ok  "),
                s.out.bpsADC, s.out.brakePct, s.out.brakeLight ? " LIGHT" : "",
                s.out.bppcCut ? "CUT" : "ok", s.out.canStale, s.out.invFault,
                scsOpen ? "OPEN" : "run", appsOpen ? "OPEN" : "run",
                s.den ? 1 : 0, s.denOk ? "sent" : "TXFAIL", s.buz ? 1 : 0,
                s.out.torqueCmd, s.dti.Actual_ERPM, s.dti.Actual_InputVoltage,
                s.dti.Actual_FaultCode,
                (unsigned long)hz, (unsigned long)tps, (unsigned long)mps);
        }

        // Periodic health line for soak testing: one line every ~10 s carrying
        // uptime + per-task stack high-water. A reboot is then unmissable (uptime
        // jumps back to near 0) and a stack leak shows as a task's number
        // climbing over the run -- both visible in a plain continuous capture,
        // with no dependence on when the port happens to be read.
        static uint32_t lastHealth = 0;
        if (now - lastHealth >= 10000) {
            lastHealth = now;
            uint32_t total = osStackTotalWords();
            Serial.printf("# health up %lu ms SD:%s |", (unsigned long)now,
                          logger.ok() ? "ok" : "FAIL");
            for (int i = 0; i < osTaskCount(); i++) {
                const char *nm = osTaskName(i);
                if (nm) Serial.printf(" %s %lu", nm,
                                      (unsigned long)(total - osStackFreeWords(i)));
            }
            Serial.println();
        }
        osSleep(5);
    }
}

// ===================== watchdogTask (prio 5) =====================
static void watchdogTask(void *) {
    for (;;) {
        if (!osWatchdogHealthy())
            Serial.println("[mini] WATCHDOG: a task missed its check-in");
        osWatchdogSweep();
        osSleep(WATCHDOG_MS);
    }
}

// ===================== boot =====================
void setup() {
    // Safety relays FIRST, before waiting on Serial or anything else: force both
    // to SAFE (SDC open / shutdown) the moment we have control of the pins.
    pinMode(APPS_RLY_PIN, OUTPUT); digitalWriteFast(APPS_RLY_PIN, RELAY_SAFE_LEVEL);
    pinMode(SCS_RLY_PIN,  OUTPUT); digitalWriteFast(SCS_RLY_PIN,  RELAY_SAFE_LEVEL);
    // Buzzer and brake light OFF (LOW) straight away too, so they don't float
    // while we wait for USB serial below. (Before setup() runs at all the pins
    // are high-impedance: a pulldown on each driver gate keeps them off then.)
    if (BUZZER_PIN      >= 0) { pinMode(BUZZER_PIN, OUTPUT);      writeOut(BUZZER_PIN, false); }
    if (BRAKE_LIGHT_PIN >= 0) { pinMode(BRAKE_LIGHT_PIN, OUTPUT); writeOut(BRAKE_LIGHT_PIN, false); }

    Serial.begin(115200);
    while (!Serial && millis() < 2000) {}

    pinMode(APPS_PIN,  INPUT);
    pinMode(APPS2_PIN, INPUT);
    pinMode(BPS_PIN,   INPUT);
    if (START_BTN_PIN   >= 0) pinMode(START_BTN_PIN, INPUT_PULLUP);
    if (START_BTN_PIN < 0)
        Serial.println("WARNING: START_BTN_PIN unassigned - ready-to-drive unreachable, torque stays 0");
    if (BUZZER_PIN < 0)
        Serial.println("WARNING: BUZZER_PIN unassigned - R2D sound disabled");
    analogReadResolution(12);       // 12-bit (0..4095) to match the calibration
    analogReadAveraging(16);

    Can2.begin();
    Can2.setBaudRate(500000);
    logger.begin("minilog");

    // Pedal mapping: the one saved on the car if valid, else firmware defaults.
    {
        PedalCal c;
        if (calLoad(c)) { app.setPedalCal(c); calPrint("Pedal map (EEPROM):", c); }
        else            { calPrint("Pedal map (DEFAULTS - run 'a' on the car):", PEDAL_CAL_DEFAULT); }
    }

    osMutexInit(&dtiMtx);
    osMutexInit(&canMtx);
    osMutexInit(&snapMtx);

    osCreateTask(controlTask,   "CTRL",  7, nullptr);
    osCreateTask(canRxTask,     "CANRX", 6, nullptr);
    osCreateTask(watchdogTask,  "WDOG",  5, nullptr);
    osCreateTask(logTask,       "LOG",   2, nullptr);
    osCreateTask(telemetryTask, "TELEM", 1, nullptr);

    if (R2D_BENCH_TEST)
        Serial.println("!!! R2D_BENCH_TEST = true - no TS/undervoltage check, drive-enable FORCED 0 (buzzer + start test only) !!!");
    if (VcuCal::APPS_CHECK_BYPASS) {
        Serial.println("!!! WARNING: APPS_CHECK_BYPASS = true - T11.8 dual-APPS check OFF, pedal = APPS1 only !!!");
        Serial.println("!!! Test use only. Set it false in VcuApp.h before running for real / scrutineering. !!!");
    }
    Serial.println("VCU on miniOS - starting scheduler");
    osStart(1000);                          // 1 ms tick; never returns
}

void loop() {}
