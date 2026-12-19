# Security policy

## Supported versions

| Version | Supported |
|---|---|
| `0.5.0-alpha` (latest preview) | Best effort, research preview |
| `0.4.0-alpha` and older snapshots | No |

Alpha software has no service-level commitment. Fixes land on `main` and in the next preview.

## What to report privately

- Vulnerabilities in code, build scripts or CI configuration (for example unsafe parsing, memory safety
  defects, command injection, unsafe workflow permissions).
- Any path by which software in this repository could create device effects, send output to a controller,
  bypass the watchdog, lease expiry or admission closure, or keep a nonzero demand alive after a stop.
- Accidental disclosure of private data in the repository (identifiers, paths, credentials).

## How to report

Use GitHub private vulnerability reporting: open the repository's **Security** tab and choose
**Report a vulnerability**. Reports are visible only to the maintainers.

> **Pending setup.** Private vulnerability reporting must be enabled by the maintainer when the repository
> is published. If the **Report a vulnerability** button is not available, do **not** put technical
> details in a public issue. Open a short public issue titled "Request for private security contact"
> without any details, and wait for a private channel.

No email contact is published at this time.

## Motor and control hazards

This release has no physical output path. If you believe the code could command a real device anyway:

- **Do not** try to reproduce it on real hardware, and do not test with a wheel mounted or within reach.
- Describe the code path and the conditions in your private report. Mock traces or unit tests are enough.
- Do not publish proof-of-concept steps that would drive a motor.

## What to expect

This is a volunteer research project. Response times are not guaranteed. There is no bug bounty. Credit is given in the advisory if you want it. Please allow time for a fix before any public
disclosure.
