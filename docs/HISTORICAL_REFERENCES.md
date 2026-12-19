# Historical references and glossary

Source comments, schema documents and test names refer to development milestones and to private reports,
for example `reports/FFB/FFB-01-AUDIT/03` or "FFB-02 report 04". Those reports are part of the private
development record and are **not published** in this repository. References to them are kept so that the
code stays traceable to its history; they cannot be followed here. A curated summary of the evidence is in
[EVIDENCE_SUMMARY.md](EVIDENCE_SUMMARY.md). The full milestone history is in [CHANGELOG.md](../CHANGELOG.md).

## Milestone identifiers

Milestone IDs name work packages. They are not version numbers.

| ID | Meaning |
|---|---|
| P00 | Technical discovery |
| P01-WP01 … WP03-R | Input probe, supervised input check, input hardening, recovery |
| REF-01 | Research-only design review of a reference implementation |
| FFB-01 | Offline FFB contracts |
| FFB-01-AUDIT | Independent contract audit |
| FFB-02 | Tier A synthetic solver, detector, virtual plant |
| FFB-03 | Mock output pipeline, lease, watchdog, eligibility |
| FFB-04 (Stage A, T0, T0-R1, T1-OFFLINE) | Non-actuating device bench: offline contract, supervised read-only capability query, rule correction, private offline supervisor prototype |
| INT-00, INT-01A (R1, R2) | Bridge research; synthetic RDB1 records and replay, with audit remediation and rebase |
| UQ-01 | Unified qualification and the public projection |
| INT-02 (Q, R1, R1Q) | Offline integration host, independent review, remediation and final review |
| ADOPT-01, ADOPT-02 | Adoption of reviewed work into the private development tree. Not publications. |
| PUB-02 | Release preparation for `0.5.0-alpha` |
| PUB-01 | Public release engineering, local preparation |
| PUB-01-PUBLISH | License adoption (GPL-3.0-only), engineering changelog and publication |
| PUB-01-FIX1, PUB-01-FIX2 | Hosted-CI fixes before the first release: high-resolution waits, and serial scheduling of the timing groups |
| PUB-F01 … PUB-F06 | Findings recorded during public release engineering. See [LIMITATIONS.md](LIMITATIONS.md). |

## Glossary

| Term | Meaning |
|---|---|
| G01 | Hardware gate: device input plus a verified output path. Currently `PARTIAL` (input only). |
| G04-D, G04-E | FFB-04 gates: read-only capability query (`PASS`, read only) and supervised device bench (`BLOCKED`). |
| G2-TRUST, G3-CLOCK | Open questions on peer trust and clock conversion for the bridge. |
| DR-02, DR-T1-04 | Owner decisions on the participation rule and on cleanup state words. Offline work only. |
| N1, N2 | Open observations on the offline host. See [LIMITATIONS.md](LIMITATIONS.md). |
| RDB1 | Versioned little-endian record format for synthetic input and telemetry. |
| E-1 … E-5 | FFB-03 entry gates: low-frequency growth, damping floor and eligibility, effective lease, dead-sink backstop, thread ownership and watchdog. |
| K-1 | FFB-02 finding: low-frequency growth at zero damping that the original detector did not trip on. |
| X-04, X-05, X-07, X-10, A01 | Legacy findings on lease propagation, reload diagnostics, acknowledgement semantics, time-step plausibility and older echoes. See [LIMITATIONS.md](LIMITATIONS.md). |
| DEF-01 | Device returned a synthetic centred state after acquire; handled with a bounded warm-up. |
| TEL-xx | Telemetry field identifiers in `schemas/telemetry-v2.csv`. |
| Tier A / B / C | Solver tiers: A synthetic rim-only feel, B estimated from vehicle state, C from per-wheel or native torque data. Only Tier A exists. |
| `NORMALIZED`, `SYNTHETIC`, confidence `NONE` | Labels that every Tier A output carries: unitless in `[-1, 1]`, not measured, no confidence claim. |
| Hold | Explicit re-presentation of the last accepted input or telemetry record, keeping its original age. |
| Lease | Absolute expiry attached to each command, derived from the oldest required source. |
