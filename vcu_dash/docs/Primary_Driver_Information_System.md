# Primary Driver Information System

**Function.** The dashboard is the driver's only real-time view of vehicle state. It shows speed, delivered power, energy, temperatures and fault status. Its job is to give the driver the one thing that needs attention, and to get the car's state across in under a second of looking. It only displays: readiness to drive, torque cuts and shutdown decisions stay with the VCU. The dash reports those decisions and never makes them.

**Hardware.** The dash runs on a Waveshare ESP32-S3-Touch-LCD-4.3B:
- a 4.3-inch 800 × 480 IPS panel driven over a parallel RGB interface;
- a GT911 capacitive touch controller;
- a dual-core 240 MHz ESP32-S3 with 16 MB flash and 8 MB PSRAM.

The interface is built with LVGL 8.3. All text uses Barlow Condensed, a narrow typeface whose large numerals stay legible at arm's length and under vibration.

**Information architecture.** The interface has five pages, switched by a swipe:
1. **Race** is the default page while driving. It shows:
   - speed as the largest element;
   - delivered power as a segmented bar running from regeneration (negative) to the power limit;
   - throttle and brake demand drawn on the same axis as power, so a gap between what the driver asked for and what the car delivered is visible at once;
   - torque, motor RPM, state of charge, drive mode, regen level, and motor, inverter and pack temperatures.
2. **Energy** shows state of charge, energy remaining, energy used per km, energy deployed against energy recovered, the lowest cell voltage, and pack temperature by segment.
3. **Health** puts every temperature on one scale with its own limit marker, so the remaining margin can be compared by eye. It also shows the deviation of every cell from the pack mean.
4. **Diagnostics** is for the pit lane. It shows the state of each subsystem and when each one last sent a message. The shutdown circuit is drawn as a chain (BSPD, IMD, AMS, inertia switch, BOTS, both E-stops, TSMS), so an open circuit points directly at the faulty node.
5. **Startup** appears at power-on and steps through the boot checks: VCU, CAN, BMS, IMD, inverter, sensors and precharge. The check in progress is the largest item on screen, and a failed check is named.

**Alert hierarchy.** A single footer band is shared by every page. When something is wrong, the band is replaced by one message that states the problem and the car's response, for example "INSULATION FAULT — TRACTIVE SYSTEM OFF" or "TEMPERATURE HIGH — TORQUE DERATED". Alerts are ranked so the driver is never shown a list:
- **Faults (red)** mean the car has stopped making torque: shutdown circuit open, IMD, BMS, inverter, CAN link lost, APPS implausibility, or brake and throttle pressed together.
- **Limits (amber)** mean the car is still driving with reduced torque: temperature, power, current or RPM.

**Design rules.**
- **Colour carries meaning only.** Bone white and greys are used for normal values, teal for energy recovered, amber for a limit and red for a fault.
- **A channel with no data source shows "--".** The dash never displays an estimated or default number.
- **Each display element encodes one quantity.**
- **Pages switch without scrolling**, because redrawing a full 800 × 480 frame costs about 100 ms on this panel.
- **Redraw only what changes.** The display updates at 30 Hz. Speed and the bars refresh every frame; secondary numbers refresh at 10 Hz. Large numerals are split into one cell per digit, so a change redraws only the digits that changed.

**Integration.** All pages read a single telemetry structure through a data-source interface. A simulator currently feeds this structure for bench work. The planned on-car source reads the vehicle CAN bus through the ESP32-S3's built-in CAN controller and its on-board transceiver, and can replace the simulator without changing any display code. Message age is tracked for each node, so stale data can be detected.

**Status.** The interface is complete and has been tested against simulated data. Two pieces of work remain before it can be used on the car:
- implement the CAN data source;
- replace the placeholder vehicle constants with the real accumulator configuration and component limits.
