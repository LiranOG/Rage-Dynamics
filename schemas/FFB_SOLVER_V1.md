# RAGE DYNAMICS • Tier A solver, detector and event formats (FFB-02)

Offline formats only. Grammar for both configuration files: the schema-2 rules of [FFB_V2.md](FFB_V2.md) (ASCII, ≤ 4096 bytes, one `key=value` per LF or CRLF line, every key exactly once, no defaults, comments, whitespace or unknown keys, whole-token numbers, errors as `config.<key>`).

## Solver configuration, solver_schema 1

| Key | Constraint |
|---|---|
| solver_schema, revision | 1, and 1..2^64−2 |
| domain | `NORMALIZED` only. NM and any other value: `config.domain` domain (X-09) |
| command_lifetime_ns | 1..1,000,000,000 and ≤ the session lifetime_ns (checked when the solver is created) |
| `<term>_enabled` for centring, damping, friction, lock | 0 or 1. At least one enabled |
| `<term>_budget` | 0 or a normal number, ≤ 1. Disabled ⇒ exactly 0. Ascending-order binary64 sum of enabled budgets ≤ 1 (`config.budget_total`) |
| centring_per_rad, damping_s_per_rad, friction_level | [0, 100], [0, 10], [0, 1] |
| friction_speed_rad_s, lock_half_angle_rad, lock_ramp_rad | (0, 1000], (0, 1000], (0, 10] |
| lock_stiffness_per_rad, lock_damping_s_per_rad | [0, 1000], [0, 100] |

Every real value must be 0 or a normal number. Subnormals, NaN and infinities are rejected. The bounds are parser limits, not recommendations. Runtime: the soft-lock half-angle must be strictly below TEL-03 / 2 when the lock is enabled (`dependency`). The TierASolver refuses any session whose domain is not NORMALIZED (`session.domain`).

## Detector configuration, detector_schema 1

band_rad_s (normal, ≤ 1000), amplitude_rad_s (normal, ≤ 10^4, ≥ band), ratio (0, 2], half_cycles 2..16, window_ns 1..10^10, max_gap_ns 1..10^9. Frozen file: tests/fixtures/ffb02/detector.cfg (freeze 2).

## Solver diagnostics record v1 ([JSON schema](ffb-solver-v1.schema.json))

`{"solver":[1,revision,evaluation,time_ns,input_seq,telemetry_seq],"rim":[theta_rad,omega_rad_s,half_range_rad],"terms":[[id,enabled,raw,limited,clip,clipped,budget] × 4 in IDs 3,4,5,6],"total":sum,"fault":code}`

All four terms always appear. A disabled term has enabled 0 and zeros. limited = clamp(raw, ±budget), clip = raw − limited, clipped = raw ≠ limited, total = the ascending-order sum of enabled limited values, |total| ≤ 1. Classic locale, max_digits10, canonical +0.

## Session event record v1 ([JSON schema](ffb-event-v1.schema.json))

`{"event":[1,kind,time_ns],"epoch":[candidate,session],"config":revision,"fault":code,"mode":mode}`. Kind 1 = arm rejected, 2 = rearm rejected, 3 = inhibited. These records live outside the epoch-bound frame stream, so a rejected first arm (session epoch 0) is logged (X-06).
