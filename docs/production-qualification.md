# Production qualification — 0.1.16

## Scope and decisions

This stabilization release extends verification and packaging without changing
production image processing, codec support, the worker protocol, or ABI 3.
The five public component capabilities remain viewing, cropping, conversion,
mutable pixel manipulation, and thumbnails. No specialist features were added.

The existing release tools own the qualification policy. No new runner or
parallel publication framework is introduced.

| Boundary | Change and rationale |
| --- | --- |
| Meson qualification | Require the shared SDR tone-mapping and typed component regression tests. For the full release profile, also reject any omitted or non-passing test in the selected suites. |
| Installed consumers | Reuse the typed component integration scenario to test cache misses, generation and cache reuse for all four desktop sizes in a private XDG environment. Verify the new async methods in the installed GIR. |
| Package identity | Capture each successful installation cycle separately; require matching source and package identities and bind both log hashes. Validate the package version against the current changelog. |
| ABI | Expand the expected ABI 3 symbol inventory to protect the typed Core and GTK interfaces, retaining the retired API exclusions. Historical compiled exports are a naming reference, not proof of a current ABI. |
| Source archives | Verify exact ZIP entries, modes and bytes before publishing atomically; retain matching TAR and ZIP artifacts during release qualification. |
| Publication | Require both cycle logs and the exact source ZIP in addition to the existing TAR, package, software and target evidence. |

## Verification performed

- Python release-policy suite: 112 tests passed, including negative tests for
  omitted/skipped regressions, mismatched cycle identities, modified or missing
  logs, and changed ZIP content or file modes.
- Declaration-adjacent documentation checker: passed for 1,059 Vala, 421 Python,
  434 native header and 1,046 native definition declarations recognized.
- Debian changelog parsing and release shell syntax: passed.
- Source ZIP and TAR creation and identity checks: use the existing
  `tests/release/source_release.py` tool; see [release instructions](RELEASE.md).

The local environment lacks Meson, valac and the full development stack. No
compiled test, package installation, ABI comparison, performance or physical
qualification result is asserted for this revision. The earlier Codex build
was for 0.1.9 and is historical evidence only.

## Release owner actions

Follow [RELEASE.md](RELEASE.md) on the provisioned Debian 13 runner. Supply the
real authorized maintainer and changelog identity, licensed RAW and image
corpora, and complete dependency stack. Rebuild and run the full release gate.
Then complete application, performance, HDR display, GPU and stylus checks on
actual target systems. Generate publication evidence only after reviewing the
real results. Do not replace missing dependencies or fixtures with diagnostic
profiles or synthetic success records.

Known scope, fidelity and engineering limitations from previous stabilization
stages remain documented in [product scope](product-scope.md),
[conversion fidelity](conversion-fidelity.md) and [engineering cleanup](engineering-cleanup.md).
