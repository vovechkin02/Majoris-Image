# Stabilization Priority 7 — final production qualification infrastructure

## Scope and changes

Input: `Majoris-Image-2.0.1-Stabilization-Priority6-Measured-Performance.zip`.
The runtime and native codec source, VAPI files, public ABI baselines, codec
build requirements and existing fixture data are unchanged. No format or
legacy compatible conversion has been removed. No new editing or codec feature
has been introduced.

The source release helper inventories the actual working source and produces a
normalized POSIX tarball independently of Git HEAD. The full package runner
checks source identity, verifies the source/archive/extraction executable modes,
clears stale evidence, disables reduced and nocheck build profiles, builds the
five packages, and runs all installed consumer and gain-map checks on both
installation cycles, including concurrent consumer stress. The final software
gate checks the source fingerprint and installed payload inventories, and runs
fresh mandatory Meson tests, ABI checks, installed workflows and performance
workloads. The result differentiates workload execution from matched acceptance
and software testing from physical display and GPU measurement. The release
CI retains the exact tested packages, source tarball and qualification logs.

The diagnostic CI dependency installer requests the existing mandatory native
codec development libraries explicitly. It still requires trusted repositories
that supply compatible Majoris vendor packages; those cannot be provisioned by
this source archive. The README links the current release guide and relocates
historical implementation appendices to the verification directory. Historical
root build directories, old binary packages and dependency artifacts are kept
in a separate historical evidence archive, not presented as fresh outputs.

## Verification performed

- `python3 -m unittest discover -s tests/release -p 'test_*.py'`: 86 tests passed
  (82 existing, four new). New coverage exercises deterministic source archive
  creation, exclusion of generated files, executable modes, changed inputs,
  symlink rejection and package identity evidence. Installed package identities
  are mocked in those offline tests; the real Debian package path is untested.
- `python3 tests/release/check_source_docs.py`: Vala 929/929, Python 338/338,
  native headers 411/411, native definitions 1099/1099 (2777/2777 total).
- `sh -n tests/release/qualify-debian.sh`: passed.
- Clean tar creation, extraction and executable-mode checks: passed.
- The final source ZIP retains the runtime source and fixtures byte-for-byte
  and keeps all ABI baseline files. ZIP integrity and archive comparison are
  checked during delivery.

## Qualification still outstanding

Meson, Vala and the complete codec development stack are not available in the
local environment. Full build, native/GTK suites, package installation and GI
checks have not been performed here. The historical Codex 85/88 result still
records three failed suites. Stabilization Priority 3 changed those paths but
there is no subsequent full build log confirming closure. Keep those tests
mandatory. Licensed external camera and still-image inputs, actual application
repositories, matched target performance and physical HDR/GPU testing are not
available here. The maintainer address is still a placeholder and needs an
authorized release owner. Generic Glycin ICC color-state limitations and
wide-gamut SDR sequence staging remain known product limitations.

The source is a release candidate, not a qualified binary release. Follow
[release readiness](../RELEASE.md) to generate fresh software evidence and
complete target-system qualification.
