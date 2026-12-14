/*
 * Formula Manipal - 12 V SAFETY RELAY TEST  -  Teensy 4.1 (VCU PCB)
 * =================================================================
 * Directly drives the two safety-relay control pins so you can (1) confirm each
 * relay physically actuates and (2) VERIFY THE POLARITY with a meter. No HV, no
 * CAN, no control logic.
 *
 * PINS (VCU PCB, AO3400A N-channel low-side drivers):
 *     APPS RLY = pin 9  (Q18)   SCS RLY = pin 10 (Q16)
 *
 * Expected wiring (energize-to-open): pin HIGH -> coil energized -> relay picks
 * up -> the NC contact carrying the SDC OPENS. pin LOW -> de-energized -> NC
 * closed -> SDC path closed.
 *
 * ----------------------------------------------- POLARITY VERIFICATION -------
 * For EACH relay, with the accumulator DISCONNECTED (12 V logic supply only):
 *   1. Put a multimeter in continuity across the relay's SDC contact
 *      (KI1 COM_1<->NC_1 for SCS, KI2 COM_1<->NC_1 for APPS).
 *   2. Drive the pin LOW  -> meter should read CLOSED (continuity / ~0 ohm).
 *   3. Drive the pin HIGH -> relay should CLICK and the meter should read OPEN.
 *   4. If HIGH does NOT open it (or LOW opens it), the firmware polarity in
 *      vcu_car (RELAY_SAFE_LEVEL / RELAY_RUN_LEVEL) must be swapped.
 * You should also HEAR the relay click on each energize/de-energize.
 *
 * ----------------------------------------------------------------- COMMANDS --
 *   a / A   APPS relay (pin 9)  HIGH (energize) / LOW (de-energize)
 *   s / S   SCS  relay (pin 10) HIGH (energize) / LOW (de-energize)
 *   b       BOTH HIGH (energize)
 *   n       BOTH LOW  (de-energize)  <- default at boot
 *   t       auto-toggle both at 1 Hz (hands-free click test); any key stops
 *   ?       print state + help
 */

#include <Arduino.h>

static const int APPS_RLY_PIN = 9;
static const int SCS_RLY_PIN  = 10;

static bool autoToggle = false;

static void report() {
  Serial.printf("[relay] APPS(pin9)=%s   SCS(pin10)=%s\n",
                digitalReadFast(APPS_RLY_PIN) ? "HIGH(energized)" : "LOW(off)",
                digitalReadFast(SCS_RLY_PIN)  ? "HIGH(energized)" : "LOW(off)");
}

static void help() {
  Serial.println(F("\n=== 12 V safety relay test ==="));
  Serial.println(F("pins: APPS RLY = 9, SCS RLY = 10  (N-ch low-side: HIGH energizes)"));
  Serial.println(F("  a/A  APPS relay  HIGH/LOW"));
  Serial.println(F("  s/S  SCS  relay  HIGH/LOW"));
  Serial.println(F("  b    both HIGH        n  both LOW (safe/default)"));
  Serial.println(F("  t    auto-toggle 1 Hz (click test)"));
  Serial.println(F("  ?    state + help"));
  Serial.println(F("Verify with a meter: HIGH should OPEN the SDC contact.\n"));
}

void setup() {
  pinMode(APPS_RLY_PIN, OUTPUT);
  pinMode(SCS_RLY_PIN,  OUTPUT);
  digitalWriteFast(APPS_RLY_PIN, LOW);       // default de-energized
  digitalWriteFast(SCS_RLY_PIN,  LOW);
  pinMode(LED_BUILTIN, OUTPUT);

  Serial.begin(115200);
  uint32_t t0 = millis();
  while (!Serial && (millis() - t0) < 1500) {}
  help();
  report();
}

void loop() {
  while (Serial.available()) {
    char c = Serial.read();
    if (c == 't') { autoToggle = !autoToggle;
      Serial.printf("[relay] auto-toggle %s\n", autoToggle ? "ON" : "OFF"); continue; }
    if (autoToggle && c != '?') { autoToggle = false; Serial.println(F("[relay] auto-toggle OFF")); }
    switch (c) {
      case 'a': digitalWriteFast(APPS_RLY_PIN, HIGH); report(); break;
      case 'A': digitalWriteFast(APPS_RLY_PIN, LOW);  report(); break;
      case 's': digitalWriteFast(SCS_RLY_PIN,  HIGH); report(); break;
      case 'S': digitalWriteFast(SCS_RLY_PIN,  LOW);  report(); break;
      case 'b': digitalWriteFast(APPS_RLY_PIN, HIGH); digitalWriteFast(SCS_RLY_PIN, HIGH); report(); break;
      case 'n': digitalWriteFast(APPS_RLY_PIN, LOW);  digitalWriteFast(SCS_RLY_PIN,  LOW);  report(); break;
      case '?': help(); report(); break;
      default: break;
    }
  }

  if (autoToggle) {
    static uint32_t last = 0;
    static bool on = false;
    if (millis() - last >= 1000) {
      last = millis(); on = !on;
      digitalWriteFast(APPS_RLY_PIN, on ? HIGH : LOW);
      digitalWriteFast(SCS_RLY_PIN,  on ? HIGH : LOW);
      digitalWriteFast(LED_BUILTIN,  on);
      report();
    }
  }
}
