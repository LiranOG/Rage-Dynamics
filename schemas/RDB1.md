# G1 input, RDB1 kind 1

Wire v1 is a new protocol. The fixed 292 bytes are defined below. All integers unsigned little-endian. No alignment requirement, no padding, no native ABI. CRC-32/ISO-HDLC reflected polynomial 0xedb88320, all-ones initialization and final xor, covers all preceding bytes. It detects accidental corruption only. A trusted synthetic producer and a separately agreed immutable Binding are required. A hostile peer can recompute the CRC. Do not use for authentication or secure transport.

| Byte | Encoding |
|---|---|
| 0 | ASCII RDB1, u16 version 1 at 4, u8 kind at 6 (1 input, 2 telemetry), u8 flags at 7 exactly 1 synthetic |
| 8 | u32 exact total length, u32 zero |
| 16 | Eight u64 in order. Epoch, sequence, sampled ns, captured ns, logical clock ID, config revision, stream alias, exclusive lease end ns |
| 80 | Eight u8. Code, supported mask, present mask, valid mask, saturated 0/1, left slot, right slot, zero |
| 88 | Seven binary64 in order of bits 0–6. Steering ratio, rim angle rad, angular velocity rad/s, yaw rad/s, accelerator, brake, clutch |
| 144 | 128 u8 button slots. 0 unavailable, 1 released, 2 pressed |
| 272 | Four u32 hats. fffffffe absent, ffffffff neutral, otherwise 0–35999 hundredths of a degree |
| 288 | u32 CRC. Golden trailer bytes 94 31 d5 22 |

Reject unknown versions, kinds, flags, nonzero reserved bits, trailing data and length mismatch. The header represents core schema 2 vehicle axes, left-positive and zero reasons. Use canonical() once on WP03 right-positive normalized InputState. No additional negation or ratio-to-angle inference. Units follow FFB_V2 and FORMATS. Slot aliases 0–127 must be distinct mapped buttons, 255 means unmapped. No physical IDs, operation pointers, vendor names, platform errors or raw layouts. Alias 11 in the fixture is an arbitrary session token. Bind it out of band. Code values 0–12 in order are ok, unavailable, disconnected, denied, notAcquired, invalidSample, unsupported, configuration, api, lost, pending, initializationTimeout, end.

Valid is a subset of present, itself a subset of supported. Bit 7 is reserved. Missing numeric storage is positive zero. A present invalid channel retains a bounded diagnostic value. A valid zero is distinct. Use requires status ok, all six required bits and all supported bits valid. Clutch can be unsupported. Reject nonfinite values, out-of-domain pedals and ratio, and contradictory signs on usable records. Rotation range comes from TEL-03 and core checks. IEEE 754 binary64 preserves finite bits including signed zero for present values, zero ULP transport error. No bound on source calibration error. Timestamp zero, sentinel sequence/epoch/key, wrong binding, future capture and expired or overlong lease fail. Maximum source lease is 50 ms from sample.

Actions consumes decoded snapshots in contiguous order from 1. A transition key is epoch, sequence, slot. Ascending button slots precede hats 128–131. Paddle aliases share button events and never duplicate them. First sample establishes state without action. No debouncing or invented transitions. Drain every snapshot through Actions before downsampling. A duplicate, reversal, gap, changed availability, mapping or identity invalidates the stream. No action after loss, including queue overflow. Start a separately authorized fresh epoch with a new baseline. Samples lost before acquisition or an unreported final edge are unknowable. Expiry inhibits authority. See core/bridge/wire.cpp lines 59,87,358 and tests/int01/golden.py, schemas/rdb1-input.hex, int01_input and int01_actions.
# G2 telemetry, RDB1 kind 2

Use the same 80-byte prefix, error rules and trailing CRC as G1. Stream alias 12 identifies the synthetic source in tests. The maximum telemetry lease is 70 ms. No untrusted sizes, pointer fields, sample arrays allocated at runtime, implicit variant storage or schema guessing. Require exactly 9628 bytes. The decoder returns a record only after wire checks: format, binding, record lease and core/ffb/telemetry.cpp structure() (capabilities, header binding, frame timing, masks, payload domains, quality and provenance tags, chronology). It never applies a policy, tier or lifecycle rule (INT-01A-R1, AUD-03). TEL-45 focused false, TEL-44 paused true, TEL-43 player false, TEL-48 unsupported, and present invalid, unverified or stale required lanes are valid wire states and round-trip. Eligibility is decided separately by eligibility(): inspect() under the binding policy and domain, then lifecycleDenial(), which refuses those four denial states in every context. A decoded record carries no permission. Failure produces no substitute values and reports a wire reason, with the exact structure() fault where one applies.

| Offset | Layout |
|---|---|
| 80 | u8 domain 1 Nm or 2 normalized, u8 layout 1 four front steer, six zero bytes |
| 88 | u64 capability revision, adapter alias, build alias, physics sequence |
| 120 | binary64 step seconds then u64 native period ns |
| 136 | u64 present, valid. Bit n−1 names TEL-n. Bits above 49 zero |
| 152 | Four u64 wheelPresent masks FL FR RL RR |
| 184 | Four u64 wheelValid masks, same order |
| 216 | 49 rows × four 48-byte lanes. Lane n,j at 216 + 192(n−1) + 48j |
| 9624 | CRC trailer. Golden bytes 57 e1 f4 e4 |

Lane bytes 0/1/2 are tag, quality (1 unverified, 2 verified) and provenance (1 synthetic only). A present lane needs quality 1 or 2; these bytes are checked as read. Bytes 3–7 zero. At 8 and 16 are u64 sample time and evidence alias. At 24, 32 and 40 are three eight-byte words with unused words zero. Absent or unused lanes are 48 zero bytes. Scalar uses lane 0. Present invalid and absent remain distinct. No conversion or quantization of binary64 or integer IDs.

| Tag | Words |
|---|---|
| 0 | absent |
| 1 | binary64 scalar |
| 2 | binary64 x y z |
| 3 | binary64 wheelbase track |
| 4 | u64 boolean 0/1 |
| 5 | u64 damage 1 intact, 2 deflated, 3 burst |
| 6 | u64 material 1 paved, 2 loose, 3 other |
| 7 | u64 tick or timestamp |
| 8 | u64 vehicle alias and player boolean |
| 9 | u64 vehicle 1 car, 2 unsupported |
| 10 | u64 build alias and supported mask |

The normative field table is core/ffb/telemetry.hpp registry, entries 1–49 in order. Its type, wheel flag, unit and semantics are bound by validated AdapterCapabilities, including availability, coverage, native column Nm versus rack N and assist ratio versus Nm. Binding is an immutable precondition shared out of band. No capability negotiation, real identity, calibration evidence or uncertainty estimate is transported. TorqueCalibration remains empty-invalid. Confidence in physical torque is none. Verified means a checked fixture value only. A measured or estimated tag is rejected. Frame vehicle is +X forward, +Y left, +Z up, left positive. TEL-01/02 remain echoes.

Use core/ffb/telemetry.cpp structure() at 305 for wire validity and inspect() at 314 with dependencies at 158, fieldExpiry at 237 and coherent at 254 for eligibility. A requires 1,2,3,42,45. Fixture context adds 40,41,43,44,48,49. B adds motion 4–6, steering and acceleration evidence, plus profile fields in Nm. C1 requires measured native 29, coverage/binding and geometry where needed, hence cannot be enabled here. C2 requires 10,12–14, slip or patch kinematics, and force or the supported model alternative. These are dependency checks only. Usability requires required front lanes and applicable quality and time rules. Full-field and negative fixtures in int01_tiers test dependencies through eligibility(), independently of the decoder and of actuation.

See core/bridge/wire.cpp lines 147, 238, 314 and 348, int01_fields, int01_tiers, int01_denial, tests/int01/golden.py, tests/int01/vectors.py and schemas/rdb1-telemetry.hex. INT-01A-R1 changes no byte, offset, length, CRC or golden vector. No downgrade or forward fallback. A changed registry, representation, provenance or unit profile needs a new agreed version.
