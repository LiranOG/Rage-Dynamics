# Input contract version 1

The C++ types are in core/hardware/backend.hpp, core/input/normalize.hpp and core/calibration/profile.hpp. Optional values carry field validity. Empty array slots are absent. An unsuccessful read clears the payload. A typed status carries an operation and an optional signed 32-bit HRESULT. Version 1 uses ns for time intervals. Every JSON record has integer v=1. Reject other versions before consumption. Readers can ignore extra JSON members within v1.

## Inventory JSON

The root contains devices[], possibly empty. Identity consists of backend (mock or directinput8), instance (exact GUID string on Windows), name (UTF-8), vid and pid (decimal integers or null), and fingerprint. The latter is a string digest of sorted object and capability information. Empty means discovery incomplete. device_ref is a decimal string encoding a 64-bit FNV-1a reference built from instance, backend, vendor, product and fingerprint. It links rows to the opening record. Neither digest is a security, authenticity or uniqueness guarantee. Selection uses the exact instance and rejects ambiguity. Profiles compare the full identity.

The counts object has axes, buttons and povs, or null when counts_valid is false. objects_valid covers object enumeration. mapping_complete requires consistent total count and resolved slots. For each object, kind is axis, button or pov. id is the device object type/instance identifier. label is descriptive. native_offset and format_offset are byte offsets in distinct layouts. slot is the zero-based field index in its own kind. Unknown offsets, slots and bounds use null. min and max reflect the current DirectInput range where readable. Raw means before project normalization, after any driver processing. advertised_ff and actuator describe metadata only. ff_verified is always false. diagnostics is a list of {code,operation,hr}.

## Recording JSON Lines

One opening event with device and optional profile slot mapping, then attempt rows, closed with shutdown status and interruption flag, then summary. A missing summary means the file is incomplete. Each sample carries host_start_ns (QPC), device_ref, seq, ts_ns, state, status, duplicate and sparse axes, buttons and pov objects keyed by decimal slot strings. Empty slots have no measurement. Values are signed int32 axes, boolean buttons and POV hundredths of a degree clockwise in [0,35999] or 4294967295 for centred. Device ts_ns is QPC at state return for real input and scripted time for mock. Sequence and time must both increase within a backend lifetime. read_error and disconnect omit all input fields. A new valid sample starts a new comparison chain.

Since P01-WP02 the summary also carries warmup_pending_reads and warmup_ns (additive v1 members). DirectInput returned a synthetic midpoint state on the physical T300 for about 188 ms after Acquire (DEF-01). The adapter reports such reads as pending, and the recorder spends at most 500 further reads before the timed window waiting for a usable state. Those reads are not rows. The mock reports 0 and 0. These observations cannot establish USB freshness. The first accepted state establishes readiness and is consumed by the warm-up. Subsequent valid samples may be identical.

input is null without a profile. Otherwise the fields are status, steering [-1,1], steering_rad or null, accelerator, brake, optional clutch [0,1], optional left/right booleans and saturated. InputState inherits the raw sequence, timestamp and buttons in the same row. On invalid normalization discard the whole input object. For per-attempt durations and statistical definitions see the WP01 timing report (private development record, not published; see docs/HISTORICAL_REFERENCES.md).

## Profile text (.rdp1)

Whitespace-delimited fields in exactly this order. The writer uses C++ quoted strings (backslash escapes quotes and backslashes), 17-digit double precision, decimal integers and boolean 0/1. The following grammar uses angle brackets as placeholders.

```text
RD_PROFILE 1 validated <fixture-v1|manual-v1>
identity <backend> <vid> <pid> "<instance>" "<name>" "<fingerprint>"
steer <slot> <low> <high> <inverted>
accelerator <slot> <low> <high> <inverted>
brake <slot> <low> <high> <inverted>
clutch <slot> <low> <high> <inverted>
centre <raw>
deadzone <fraction>
rotation_rad <present> <total>
paddles <left> <right>
```

Backend 0 is mock, 1 is DirectInput. Absent 16-bit IDs use 65536. Clutch absence uses -1 0 0 0. An unmapped paddle uses -1. Slots must be distinct within each kind. Steering and two independent pedal slots are required. Raw bounds must be increasing within int32, centre strictly inside steering bounds. Descending movement is represented by ordered bounds plus explicit inversion. Physical rotation is unknown with 0 0, otherwise positive finite radians lock-to-lock. Deadzone is in [0,1), default 0. The validation marker records a structural check. It cannot verify mechanical calibration. Loading rechecks version, syntax, finite ranges, provenance and bindings. Reject unknown keys, trailing fields, files above 16 KiB or identity mismatch. Writes use a new adjacent .tmp, read-back equality, then MoveFileExW for creation or ReplaceFileW with .bak on replacement. Existing recovery files block unsafe replacement. See [rollback](../profiles/README.md).

## WP03 additions to JSONL v1

Failed rows retain status (effective outcome), primary (original error) and optional recovery (including successful reacquisition). No control payload is valid on a failed row. An initial failure is recorded in the summary as initialization_error with the diagnostics and zero timed attempts. See the WP03 scheduler report (private development record, not published) for slot accounting. A paced mock uses host QPC timestamps. Its source advances by one scripted frame per actual read.

A sample includes event_baseline and events[]. Each event has seq (one-based within the stream), ts_ns (observation time), slot, kind and value. Button, left_paddle and right_paddle values are booleans for pressed/released. POV uses the raw direction convention. Per-row order is ascending button slot then ascending POV slot. A reconnect creates a new baseline. A new process creates a new stream. Optional debounce affects non-paddle buttons only.

## Profile v2

The v1 body is retained, with a new header and two mandatory suffix records.

```text
RD_PROFILE 2 validated <median-v2|migrated-v1>
... same identity through paddles as v1 ...
ranges <min0> <max0> ... <min7> <max7>
quality <windowMs> <poses> <minAccepted> <minFraction> <maxSpreadFraction>
```

Ranges are int32 in slot order. The writer uses 0 0 for unused axes. Quality aggregates the weakest accepted pose count, lowest retained fraction and largest retained spread divided by advertised span. Migration stores five zeros for unknown capture quality. A v1 file loads structurally first. The recorder checks bounds, identity and bindings before migrating in memory. Explicit --migrate-to requires a new .rdp2 name. Captures validate ranges and quality before writing a new file, verify the temporary file by reading it back and commit without replacement. A cancellation can leave a diagnostic .tmp. Only legacy mock fixture writes may replace a file with a backup. No inferred accuracy or confidence in physical degrees is encoded.

## Mock torque v1

See the WP03 mock contract report (private development record, not published) and core/safety/supervisor.hpp. This contract has no hardware transport.
