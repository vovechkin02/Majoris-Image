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

The initial local environment lacked Meson, valac and the full development
stack. Subsequent Codex qualification of the 0.1.16 baseline recorded 101
passing Meson tests, 112 passing Python policy tests, 406 required Core and
139 required GTK ABI exports, and two package installation cycles. The formal
release gate remained blocked by the maintainer identity and licensed corpus.
These results do not qualify 0.1.17; see [conversion fidelity](conversion-fidelity.md).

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

## 0.1.21 qualification extension

The installed Core consumer now exercises the 24 MP mutable import/export
regression, including regional export, HDR alpha, cancellation and mutation
rejection. The canvas consumer retains both display scales. The release gate
checks the complete registered benchmark inventory against a fresh Meson log;
publication revalidates that log and its raw raster observations. See
[large-raster performance qualification](large-raster.md#performance-qualification-0121).
The target checklist additionally requires real Files cache reuse across
restarts and large Paintbrush import, editing and regional export.

The 0.1.21 changes do not alter production codec or public ABI source. Full
compilation, installed-package execution, actual target application workflows,
matched performance and physical HDR/GPU/stylus qualification remain to be
performed on the provisioned runner. No external evidence is inferred from
source-policy tests.

## 0.1.22 qualification extension

The supplied Codex 0.1.21 evidence recorded 102 passing Meson regressions,
115 policy tests, 44 benchmarks, 558 required ABI symbols and two installed
package cycles. These results do not qualify the 0.1.22 source. Both installed
consumer cycles now reuse the expanded raster and canvas regression programs.
The performance gate requires nine phases (27 observations) per complete
three-sample benchmark run across the two raster executables. Requalification
must cover full-width PNG strips, rotated imports, alpha-aware reduced samples,
fit and actual-size presentation, and the two new additive ABI symbols.
Physical GPU and combined worker/application memory measurements, actual
application integration and matched performance acceptance remain separate.


## 0.1.26 qualification extension

Both installed package cycles compile the desktop-cache security client against
the installed Core VAPI and run the existing cross-process regression suite,
including larger-tier reuse, cancellation, identity changes and symlink rejection.
The Files example uses `ThumbnailGenerator` for both shared local thumbnails
and private previews; the GI check includes canvas sampling and pixel sampling.
The release suite adds the shared desktop thumbnail cache performance benchmark.
Its four phases record wall-clock client invocation time and observed sandbox
starts, not application or GPU RSS. Three isolated samples of each phase are
required; missing, malformed, reordered, duplicate or unexpected measurements
block publication. The same raw measurements are reconstructed from the
fingerprinted Meson log during final publication verification.

The target record includes larger-tier Files reuse, fitted and actual-size
Paintbrush presentation at two scales, and provenance-preserving imports.
These are required scenarios, not recorded successes. The supplied archive
contains only Majoris-Image and its sample consumers. Actual application source,
rebuilds, target observations, matched performance, licensed fixtures and the
authorized maintainer remain external prerequisites. The historical Codex
0.1.21 results do not qualify 0.1.26.

## 0.1.30: standard-conversion and installed ABI 4 qualification

The component is pre-integration. ABI 4 is the current release contract, not
an obligation to retain specialist authoring interfaces. Both installed
package cycles now compile and run the full public conversion matrix against
the installed Vala binding and worker. The release matrix additionally
checks JPEG quality 20 versus 95 on a deterministic raster, lossless PNG
compression modes, and all five explicit TIFF compression methods using
actual encoded TIFF compression tags. Reopened lossless variants must contain
identical canonical pixels. The typed component test validates applicable
quality and compression controls for all 34 output identities and rejects
lossless requests on inherently quantized outputs. Source-dependent range,
alpha, depth, and codec-availability checks remain in conversion planning.

The installed ABI check now also verifies C header, GIR and VAPI visibility,
rejects internal encoder/decoder/request type families and requires the current
typed facade. The existing symbol, SONAME, GTK dependency and package checks
remain mandatory. The full profile requires the existing TIFF compression
stack, including Zstandard; this is not an excuse to substitute a different
compression or remove a test.

Local verification: all 117 Python release-policy tests pass, including a
synthetic installed-binding inventory and negative cases. The declaration
checker passes. Meson, valac, GLib development headers and the full codec
stack are unavailable locally; the new compiled matrix and installed ABI 4
visibility checks have not been executed. The prior Codex 0.1.26 evidence
cannot qualify this source revision. No actual consuming application source
or physical hardware was supplied. Release owner identity, licensed corpus,
matched performance, actual application integration and physical display,
GPU and stylus qualification remain outstanding.

The non-installed private codec test target and some private authoring paths
remain from 0.1.29. They are not supported public APIs. Their physical removal,
and a full review of remaining ordinary codec controls, are outstanding
scope work; verification infrastructure alone does not complete that work.

## 0.1.33: performance and fidelity follow-up

See [performance and fidelity closure](performance-fidelity.md) for the
source changes, profiling instructions, independent verification and remaining
release limitations. The 39 required raster/thumbnail observations remain
unchanged; the optional PNG level diagnostic is separate from acceptance.

## 0.1.34: independent candidate and installed consumer qualification

The packaged candidate profile now reuses the complete codec feature checks,
package build, exact two-cycle payload validation, installed consumer tests,
extended local suites and performance execution. It excludes only the external
interoperability suite and platform qualification from those local checks. The
formal release profile is unchanged in its mandatory external prerequisites.
Candidate evidence has a distinct filename and status and is rejected by the
publication gate even if renamed.

Both installation cycles require public editable metadata round trips and
all five large PNG diagnostic levels with equal decoded pixel fingerprints.
The same public metadata regression now runs in Meson rather than being
embedded in the private coefficient-export test. GI exercises the new typed
conversion controls. The original 34-format matrix and other existing
installed workflows remain required.

Local verification: 123 Python release-policy tests passed, including candidate
profile validation, selected-suite omission rejection, PNG diagnostic parsing
and publication rejection of candidate status. Source declarations were checked.
Full Meson, native, package, installed consumer and benchmark executions were
not run: the environment has no Meson, valac or required development stack.
Actual application repositories, licensed corpus, authorized maintainer,
matched performance measurements and physical HDR/GPU/stylus qualification
remain outstanding. Remaining private specialist paths are outside this
qualification-focused change and remain documented in authoring-retirement.md.


## 0.1.39: actual application integration readiness

Candidate software evidence can now initialize an explicitly candidate-only
application worksheet. The same four application identity, scenario and
performance validators are used as in formal target qualification. Candidate
checks neither require nor claim calibrated physical display or matched GPU
measurements and never emit formal target evidence. Live library capture
checks mapped device and inode against installed files, rather than trusting
path strings alone. Recapture clears prior observations for the affected app.

The matched runner fingerprints the raw reference and candidate measurements.
Formal target validation checks both attached files and repeats the existing
41-workload comparison; no regression thresholds have been relaxed. Debian
GTK and thumbnailer runtime dependencies now require the exact Core package
version, complementing the existing exact worker and development dependencies.
Installed consumers require compatible, matching 4.2.0-or-newer API versions.

Local verification: 130 Python release-policy tests pass, including new
candidate profile separation, incomplete/tampered matched evidence rejection,
and mixed installed API version rejection. Declaration documentation and
source packaging checks pass. No native build, installed-package execution,
real application integration, matched performance or physical hardware
measurement was performed locally. Meson, valac and the development stack
are unavailable; the consuming application repositories and external release
prerequisites were not supplied. Previously compiled 0.1.34 evidence is
historical and does not qualify this release. Remaining scope and fidelity
limitations from prior priorities are unchanged.


## 0.1.43: installed HDR regression and source-bound qualification

The existing public editable metadata test now exercises independent HDR source
metadata, post-deletion editing, automatic light measurement and preserve/remove/
preserve exports. Both installed cycles run it as well as the existing public
rational-clock conversion matrix. No production processing or public ABI changes
are made by this release.

Raw matched measurements now include the complete source digest and the shared
harness digest. The collector checks the configured Meson source and build paths
before and after collection. The matched runner verifies both prepared trees and
both raw measurement identities. Target qualification rejects source/harness
substitution even if the attachment has been rehashed. This binds the recorded
software inputs; it does not cryptographically attest physical measurements.

Candidate and release target worksheets now copy and validate the original
software test, benchmark and two installation-cycle logs. The same recorded-log
validator is used at publication, with the candidate profile excluding only the
existing external fixture suites. No mandatory threshold has been changed.

Run the candidate profile from [release instructions](RELEASE.md), then run the
matched procedure with an earlier source archive and the synchronized harness.
The 0.1.39 Codex results remain historical. Local validation is limited to Python
policy tests, source documentation, independent PNG fixture validation and
archive reproducibility. Native build and installed tests, all 41 matched
measurements, retained viewer memory diagnosis, actual application integration,
licensed corpus, authorized maintainer and physical target tests remain unverified.
Earlier physical scope and metadata limitations remain documented in their
respective guides. No publication evidence is produced by this source pass.
