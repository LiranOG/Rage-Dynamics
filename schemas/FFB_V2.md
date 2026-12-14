# RAGE DYNAMICS • FFB schema 2

Only the command and snapshot contracts in core/ffb use this version. Existing v1 records and calibration profiles retain their own versions. The C++ structs describe typed data, never a memory or ABI wire format. Inputs come from offline fixtures. The two persisted formats are a strict key/value configuration and compact JSON diagnostics. See [registry](telemetry-v2.csv) and [JSON shape](ffb-frame-v2.schema.json).

## Common header and ingress

The ordered header is [version, source, epoch, seq, sampled, captured, clock, config, reasons, frame, sign]. Version 2. Source 1 input, 2 telemetry, 3 command, 4 diagnostics. Epoch and sequence are unsigned 64-bit in [1, 2^64−2]. Clock and configuration are nonzero identities. One caller supplies a shared monotonic integer timeline in ns with zero reserved for absence. Source ≤ capture ≤ now. Samples advance strictly, captures cannot regress. A new epoch resets per-stream sequence history. Diagnostics may share a timestamp. Data-stream reason masks must be zero. Diagnostic bit k represents fault code k, zero for healthy.

Frame 2 means +X forward, +Y left, +Z up. Sign 2 means left positive. LegacyObservation requires explicit version 1, frame 1 and sign 1, a good WP03 InputState with steering, angle, accelerator and brake present, optional clutch and supplied right-positive yaw and angular velocity. The ingress changes each signed quantity once. InputFrame steering is in [−1,1], angle in rad, angular velocity and yaw rate in rad/s and pedal fractions in [0,1]. No source mutation.

## Capabilities and telemetry

AdapterCapabilities carries version, positive revision, adapter and build keys, source provenance, layout 1 (four wheels with front steering), canonical frame and sign, capabilities, unit/semantic arrays, native semantics, coverage and a validity bit. TEL-n occupies bit n−1. Supported and unsupported are disjoint, the remainder unknown. Temporary unavailability is a subset of supported. Unknown bits are errors. Each supported descriptor must use semantic number n and its registry unit. Undeclared slots are empty. TEL-29 native semantics 0 unknown, 1 column in N·m, 2 rack in N. TEL-38 also admits a declared N·m assist term.

TelemetryFrame binds the capability revision, adapter, build and layout. Its independent physicsSeq is nonzero and advances. Native period in ns and step in seconds are positive and below one second. Period is fixed within a mock session. TEL-40/41/42/49 must match the corresponding sequence, timestep, source timestamp and build/mask tuple when present.

Every slot contains a typed payload, sample time, quality (1 unverified or 2 verified), provenance and nonzero evidence identity. Global fields occupy lane 0. Wheel lanes 0..3 are FL, FR, RL, RR. Aggregate wheel bits are unions of the per-wheel masks. A wheel field is usable by the declared front-steer policy only with both front lanes valid and fresh. Rear payloads are still structurally checked. Absent slots are empty. Every present value must be finite and type-correct even when marked invalid. Positive quantities exclude zero. Load permits zero. Heading norm tolerance is 1e−9. CG is [a,b,h] with a,b positive and h nonnegative. Dimensions are positive wheelbase and track. Damage codes 1..3 mean intact, deflated, burst. Materials 1..3 mean paved, loose, other. Class 1 car, 2 unsupported. Ownership is a nonzero vehicle key and player flag. TEL-46 is a three-vector.

At equality a field expires. For TEL-01/02 the ceiling is min(input_ns, field_ns). For other slots use min(telemetry_ns, field_ns, 3 × nativePeriod), with 2 periods for TEL-29. A repeated field with the same time must preserve its payload and metadata. Only TEL-03 may be usable unverified under the bench flag. Static values must also be explicitly revalidated within this conservative fixture policy. See the tier rules in FFB-01 report 06 (private development record, not published; see docs/HISTORICAL_REFERENCES.md).

## Torque and command

Each torque carries NM or NORMALIZED and the matching explicit C++ variant. All values are finite. NORMALIZED includes both endpoints of [−1,1]. An FfbComponent has ID, provenance, signed torque, contribution mask, confidence, input and telemetry references, field mask, validity and reasons. Ascending ID order defines summation. IDs 1..8 are native, aligning, centring, damping, friction, lock, assist and texture. Bit ID−1 identifies each contribution. Native includes all declared included bits. Extras must be explicitly excluded from native coverage. Alignment and centring also conflict with each other and with native. Provenance codes 1 synthetic, 2 estimated model, 3 measured from a referenced source. Confidence codes 0 none, 1 low, 2 medium, 3 high.

TorqueCommandV2 carries header, issued, lifetime, torque, validity and both source sequences. Command sample cannot predate either capture or arming. Capture ≤ issued ≤ now. Each replacement requires advancing source, physics and command streams. First check the previous lease. Test now−issued < lifetime after checking order. Same-domain sum must equal the supplied command. No inference or conversion of physical units. An explicit bridge exposes the accepted limited NM command in v1 sign, preserving sequence, issue time and lifetime and enforcing v1 maximum lifetime.

TorqueCalibration v2 accepts only the empty invalid state. Device, hardware, driver, firmware, method, measurement source, date, setup revision, min/max and uncertainty are reserved optional fields. Estimated and measured rim data stay absent.

## Configuration grammar

UTF-8 ASCII subset, maximum 4096 bytes. One key=value per LF or CRLF line, last newline optional. Decimal integers or locale-independent decimal floating point with optional exponent. All keys mandatory exactly once, no comments, extra whitespace, unknown keys, defaults or partial replacement.

| Keys | Constraint |
|---|---|
| schema, policy_revision | 2 and 1 |
| revision, capability_revision | 1..2^64−2, reload revision strictly increases |
| flags | 0 or 1, bit 0 permits a labelled unverified bench range |
| required | extra required TEL mask, 0..2^49−1 |
| domain | NM or NORMALIZED |
| magnitude_nm, slew_nm_s | only for NM |
| magnitude_normalized, slew_normalized_s | only for NORMALIZED, magnitude ≤1 |
| user_gain, mix_gain | each ≤1, normal product |
| input_ns, telemetry_ns, field_ns, service_ns | integer 1..1,000,000,000 |
| lifetime_ns, max_life_ns | positive integer, command life ≤ lifetime_ns ≤ max_life_ns ≤ service_ns |

Magnitude, slew per second and gain are positive normal doubles capped at 1e100 for arithmetic headroom, with the stricter limits above. Bounds describe a software format. No device tuning or rating follows. See tests/fixtures/mock-*.cfg for both complete fixture configurations.

## Diagnostics

One compact JSON object per line, classic locale, max_digits10 double precision, integer flags 0/1. The serializer uses the key order in tests/fixtures/expected.golden. Use exact integers for ns and masks. The JSON schema specifies the shape. Semantic checks remain in C++.

| Key | Ordered content |
|---|---|
| header, tier, domain | header above, tier 1 A / 2 B / 3 C1 / 4 C2 and one domain string |
| ages_ns, periods_ns | [input, telemetry, oldest required], [native period, elapsed since previous accepted command or arm] |
| fields | [required mask, missing optional mask] |
| components | up to eight [ID, provenance, signed value, inclusion, confidence, input sequence, telemetry sequence, TEL mask, valid, reasons] |
| target, post_gain, limited | sum and gain result nullable before first accepted mix, limited mock target always present |
| clip, slewed, blend | [clipped command count, sum of their elapsed intervals in ns, clipped flag], slew flag, 0 off |
| fault, mode | ordinal in core/ffb/contracts.hpp Fault, mode 1 armed / 2 active / 3 fault / 4 shutdown |
| lease | [command seq, input seq, telemetry seq, issued, lifetime], zeros when invalidated |
| zero | [requested, mock acknowledged] |
| requested_nm or normalized_demand | active request only, never a physical measurement |

A fault may retain the prior accepted composition for diagnosis. Lease and observations clear and limited becomes zero. A rejected candidate is never recorded as an accepted mix. No physical acknowledgement or independent monitoring is represented.

## FFB-01-AUDIT amendments (schema 2, additive)

These rules tighten acceptance only. No field, key, enumerator, wire tag or JSON member was added or renumbered, so FFB-01 records, fixtures and the golden replay remain valid. See FFB-01-AUDIT report 04 (private development record, not published).

**Rim authority (A01).** The InputFrame is the only source of rim angle and angular velocity for any solver. TEL-01/02 are echoes of an input observation. A valid echo may not be newer than the authoritative input. At the input's sample time, or at the sample time of one of the last 16 accepted inputs of the epoch, it must be bit-identical (zero tolerance, same canonical sign). An older unmatched echo is unverified, is never read as a value and expires on its own sample time. InputFrame steering and angle must agree in sign, zero with zero, because WP03 derives the angle by a positive scale. Violations fault with `reference` (code 25), the code already used for value binding to a source. InputFrame yaw is not a solver source. Yaw rate comes from TEL-06 only.

**Per-lane chronology (A02).** For each field lane the session keeps the last present sample and its validity for the whole epoch. Absence does not erase it. A reappearing lane must be newer, or bit-identical with unchanged or reduced validity. Older, altered same-time and invalid-to-valid same-time samples fault with `order`. Age is always measured from the original sample time. A new epoch clears the history. `inspect` without a history keeps the FFB-01 comparison with the immediately previous frame only.

**Held sources (A03).** `submit(now, signals, Hold{input, telemetry}, ...)` accepts a source only as the exact record accepted last. Fresh sources must advance as before. The command sequence, sample and issue time always advance. Nothing is renewed: ages, leases and expiry derive from original sample times. The six-argument `submit` is unchanged and still rejects a held sequence. `validUntil()` returns the effective lease, the minimum of command, service, input, telemetry and required-field expiries. Servicing succeeds strictly before it and fails at it.

**Tier and native gates.** Tier A components must be SYNTHETIC with confidence NONE. A native component binds only to column semantics in N·m. Rack force faults with `reference` until a separately reviewed conversion contract exists.

**Fixture text.** Fixture comparisons map each CRLF pair to LF on every platform. A lone CR is kept and fails. Numeric content is compared exactly. The stored golden keeps its original bytes.

## FFB-02 amendments (schema 2, additive)

Fault code 32 `oscillation` is appended. Codes 0–31 and every earlier record are unchanged, and the JSON schema maximum rises from 31 to 32. `MockSession::inhibit(now, signals, fault)` lets an external offline supervisor (a solver candidate fault or the oscillation detector) latch an immediate zero. Signals are observed first, emergency keeps precedence, and nothing re-arms. Rejected arms are logged as separate session events, see [FFB_SOLVER_V1.md](FFB_SOLVER_V1.md). The Tier A solver uses only the existing `submit` paths and never the v1 bridge.
