# Handoff: moving work to another laptop (2026-12-15)

Read this first on the new machine, and point Claude at it ("read HANDOFF.md").

## Setting up on the new laptop (from GitHub)
```
git clone https://github.com/sohamsahu85/formula-manipal-vcu.git D:\FormulaManipal
cd D:\FormulaManipal
git checkout vcu-dash-gui
git worktree add vcu_car_telemetry_v2 telemetry-v2
```
Then open `D:\FormulaManipal\vcu_car`, run `claude`, and say "read HANDOFF.md".

Not on GitHub (the repo is public), so carry these separately if needed: `RESCON_2026/` decks,
the converted CAN logs (`vcu_car_telemetry_v2/vcu_car/tools/out/`) and the Claude chat history.
They are all in `D:\FormulaManipal_handoff_2026-12-15.zip` on the old laptop.

## Repo layout
- Git repo root: `D:\FormulaManipal` (remote: github.com/sohamsahu85/formula-manipal-vcu, **public**)
- Branches:
  - `vcu-dash-gui` (checked out in `D:\FormulaManipal`): last commit bfd8147, dash GUI
  - `telemetry-v2`: a **git worktree** at `D:\FormulaManipal\vcu_car_telemetry_v2`
  - `main`: 63f52fa
- Keep the same drive path (`D:\FormulaManipal`) on the new laptop. The worktree link and
  Claude's session history are both keyed to that absolute path.

## Work in progress (UNCOMMITTED, on branch vcu-dash-gui)

### 1. vcu_car: start-up / ready-to-drive sequence, brake light, richer SD log
- New `vcu_car/lib/VcuApp/DriveState.h`: pure-logic R2D state machine
  IDLE -> TS_ON (bus > 60 V for 500 ms) -> BUZZER (brake + fresh start press, 2 s) -> DRIVE.
  Fault or stale CAN drops back to TS_ON; TS lost drops to IDLE. A reboot never re-arms DRIVE.
- `VcuApp`: `VcuInputs.driveAllowed` (torque forced to 0 before the slew limiter),
  `VcuOutputs.brakeLight` (now a plain BPS ADC > 450 threshold, see update below).
- `main.cpp`: DriveState wired into controlTask; `dtiDriveEnable(drv.driveAllowed())`;
  `relayStates()` is now the single source of truth for relay state (driver, SD log, telemetry);
  telemetry line shows the drive state and LIGHT.
- `DataLogger`: logs both APPS channels, every cut flag, relay states, drive state, brake light;
  it stops logging after 3 consecutive failed writes, so the health line shows SD:FAIL.
- **2026-12-18 update:** TS-on = inverter NOT reporting undervoltage (DTI fault 0x02), debounced 500 ms.
  Undervoltage is no longer an inverter fault, so it no longer opens the SCS relay (before this, the car could not precharge).
  Brake light = filtered BPS ADC > 450 on pin 33 (MCLK2). R2D = BPS > 450 + fresh start press while TS is on.
  Drive-enable and the current command go out on CAN every 20 ms from boot. Drive-enable is 0 until DRIVE.
- **Pedal mapping is LIVE (2026-12-19):** serial console `a` starts it, sweep the pedals, `a` again.
  The result is applied straight away (not while in DRIVE) and saved to EEPROM, then loaded at boot.
  `p` shows the live map, `z` resets to the firmware defaults. No reflash needed.
- **Torque cap:** `VcuCal::TORQUE_LIMIT_PCT` (placeholder 30 %) scales the whole pedal onto 0..cap.
  Also set the DTI max current in the DTI tool (hard limit). The cap is a % of that DTI max current.
- **Start button = A5 (pin 19), ANALOG** (now; measured released 1314 = 1.06 V, pressed <= 591 = 0.48 V; pressed < 800, released > 1100). Before: digital pin 5 (2026-12-20; HIGH released via internal pullup, LOW pressed to GND). A10 never showed 3.3 V; A11 worked electrically. `START_ANALOG = true` + `START_BTN_PIN A5` = analog try on pin 19.
  Active LOW: ~3.3 V at rest (internal 22k pullup on), button to GND. Pressed < ADC 1500 (~1.2 V),
  released > 2500 (~2.0 V), plus 60 ms debounce. Telemetry: `START 0(A5 4095=3.30V)`.
- `R2D_BENCH_TEST` in `vcu_car/src/main.cpp` is **false** (bench start/buzzer check passed 2026-12-20). Setting it
  true again = start sequence without TS/inverter, drive-enable forced 0 (bench use only).
- **FIRST-RUN SETUP (2026-12-20):** pedal = **APPS2 only** (`APPS_BYPASS_SENSOR = 2`), APPS2 0 % = **615**,
  `TORQUE_LIMIT_PCT = 10`, ramp `APPS_MAX_RISE = 0.5 %/20 ms`, speed limit `MAX_ERPM = 3000` (PLACEHOLDER, taper
  from 80 %), BPS 0 % = 400 (`BPS_RELEASED_ADC`, rest offset ~398). APPS1 reads 0 V: its 5 V supply is being traced.
  An EEPROM pedal map (console `a`) overrides the 615 default: boot prints which one is used.
- **!! APPS CHECK BYPASS IS ON (2026-12-20) !!** `VcuCal::APPS_CHECK_BYPASS = true` in `VcuApp.h`: the T11.8
  dual-APPS check does not cut torque or open the APPS relay, and the pedal = APPS1 only. Test use only.
  **Set it false before real running / scrutineering.** Boot and telemetry print `!APPS-BYPASS!`.
- **Buzzer = pin 34** (active HIGH, 2 s). **OPEN TODO:** set `TORQUE_LIMIT_PCT`
  from the transmission rating. Verify on the car that TS off shows `Flt 2`.
- Host test (37 checks pass, 2026-12-19), run from `vcu_car`:
  `g++ -std=gnu++17 -I tools/host_test/shim -I lib/VcuApp -I lib/DTI550 -I lib/SignalFilter tools/host_test/r2d_test.cpp lib/VcuApp/VcuApp.cpp -o r2d_test && ./r2d_test`
- Teensy build OK (2026-12-18, PLATFORMIO_CORE_DIR=D:\platformio). Not flashed yet.

### 2. vcu_car/diagrams (untracked): power_architecture_v2.svg + collage images

### 3. telemetry-v2 worktree (untracked `vcu_car/tools/`)
`log2motec.py` (SD CSV -> MoTeC .ld/.ldx), `make_workbook.py`, and converted logs in `tools/out/`.

### 4. Outside the vcu_car project (untracked)
- `RESCON_2026/`: telemetry-audit deck v1..v5 (pptx/pdf), speech and Q&A scripts, `build_deck_v*.py`.
- `relay_test/`: small PlatformIO relay bench test.

## vcu_dash build notes (from Claude's memory)
- Plain `pio run` failed on the old laptop because C: was full (a truncated framework install).
  It was built with `PLATFORMIO_CORE_DIR=D:\platformio`. On a new laptop with free space,
  a normal PlatformIO install should work.
- Visual check without hardware: `sh tools/hostshot/build.sh` in `vcu_dash`, which renders the
  screens to `tools/hostshot/out` (needs msys2 gcc). Not yet flashed or tested on the panel.
- `vcu_dash/tools/node_modules` is not in the bundle. Run `npm install` in `vcu_dash/tools` if needed.

## Junk to delete (zero-byte files from broken shell redirects, safe to remove)
In `vcu_car/`: `%d 0 1 100%% 105 2 2.5s FLUSH_MS) LVMS Project T(x m)) t.segTmax[hot]) ui_theme_count())`, `lib/torque`.
