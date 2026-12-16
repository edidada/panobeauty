# Security Policy

panobeauty parses untrusted image files through `load_ppm` / `load_image` and processes
attacker-controlled pixel data and dimensions. Robustness of this parsing and processing code is
treated as a security property.

## Supported versions

Only the latest release on `main` receives security fixes.

## Reporting a vulnerability

Please report suspected vulnerabilities privately through GitHub's
[Security Advisories](https://github.com/edidada/panobeauty/security/advisories/new)
rather than opening a public issue. Include a minimal reproducer (image bytes, API call,
compiler/sanitizer configuration) if possible.

## Hardening already applied

- PNM headers are parsed with strict digit-only integer parsing and explicit upper bounds on
  dimensions and `maxval`.
- Buffer sizes are checked against the remaining input before any pixel is read.
- All public entry points validate arguments (finite numbers, positive dimensions, parameter
  ranges) and throw typed exceptions (`std::invalid_argument`, `std::out_of_range`, `IoError`).
- CI runs the full test suite under AddressSanitizer + UndefinedBehaviorSanitizer with leak
  detection and `halt_on_error`.