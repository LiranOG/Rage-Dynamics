# Safety

Force-feedback wheels contain motors that can move a rim quickly and with significant torque. This project
treats any path that could command a motor as safety-critical. This page states what the current release
does and does not do.

This page is engineering guidance. It does not add terms to the GPL-3.0-only license and does not limit any
right that the license grants. "Prohibited" and "not authorized" below describe the project's own
development decisions.

## Current safety position

| Item | Status |
|---|---|
| Physical motor output | **Not implemented and prohibited.** No code in this repository creates device effects or sends force commands to hardware. |
| FFB-04, non-actuating bench | `PARTIAL`: offline contract and one supervised read-only capability query (G04-D). The supervised device bench (G04-E) is `BLOCKED`. No physical access is authorized. |
| FFB-05, first physical output | `NO GO`. |
| Physical expiry, mechanical zero, containment | `UNVERIFIED`. |
| G01 hardware gate | `PARTIAL`: input-only checks passed historically; output was never tested. |
| Calibration | `INVALID`: no validated relation between commands and rim torque exists. |
| Motor polarity | `UNKNOWN`. |
| Game integration | `BLOCKED`. |
| Vehicle physics replacement | `DEFERRED`. The game would remain authoritative for vehicle dynamics. |

## Input probe

`wheel_probe` can read a real controller through DirectInput in non-exclusive, background, read-only mode.
Even read-only access cannot guarantee that a wheel stays still: a wheel base may run its own start-up
calibration when connected or powered. The probe requires an explicit `--supervised` assertion for any
non-mock mode. It is a development measurement tool, not a supported public utility. Use `--mock`.

If you do connect hardware for your own experiments, that is outside this project's tested scope. Mount
the wheel securely, keep hands and objects clear during start-up, and never rely on this software to stop
a moving rim.

## What the mock safety work shows, and what it does not

The offline pipeline implements absolute lease expiry, an independent actuator expiry, a watchdog that
can only close admission, stop confirmation by an observed zero, and fail-closed eligibility. In the
tested mock envelope:

- **Expiry and stop.** Independent expiry, queue blocking, loss of sources, stop, and matching zero
  confirmation were exercised. *Zero requested*, *mock zero observed* and *physical motion stopped* are
  different events. Only the first two exist in this repository.
- **Stuck actuator.** In the negative control where the virtual actuator is stuck, demand stays nonzero,
  no zero is confirmed and re-arming is denied. **A stuck actuator is not contained.** The containment
  claim is conditional on an enforceable actuator expiry.
- **Watchdog and threads.** The watchdog and owner threads behave as specified in the tested schedules. A
  later 1 kHz stress trial closed early after 38 applications. There is no hard deadline guarantee, no
  proof of race freedom and no real-time guarantee on a general-purpose OS.
- **Detector.** The growth monitor caught every growing case in a narrow synthetic held-out family with no
  false alarm in that set. It is not a general oscillation or instability detector.

The offline integration host ends in a sink that only records or rejects commands. Its rejections and its
observed zero are entries in memory. They are not evidence that a device would stop. Ending a test process is also
not driver cancellation, effect expiry or mechanical zero.

## Fixture values are not safety values

Gains, damping, budgets, caps, lifetimes, rates and timing thresholds in fixtures and tests are simulation
settings chosen to exercise code paths. They were not derived from, or validated on, real hardware. Do not
copy them into anything that drives a motor.

## Before any future physical output

A future milestone that sends output to a device would need, at minimum: separate explicit authorization;
a written safety plan with command, gain and session caps; verified finite effect duration and stop
behaviour on the device; containment for hangs, crashes and power loss; observability of a stuck output;
independently validated zero; real-load watchdog evidence; empirical calibration and polarity. None of
these exist today.

## Reporting hazards

Report any path that could create device output or defeat expiry, stop or admission closure **privately**,
as described in [SECURITY.md](../SECURITY.md). Do not reproduce it on hardware.
