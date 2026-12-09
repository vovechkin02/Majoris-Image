# Priority 5: Production cleanup and consumer integration

## Scope

The input is the Priority 4 Codec Performance Qualification source ZIP.
All runtime code, native codecs, bindings, test fixtures, production dependency
and ABI definitions are retained unchanged. Previously retired specialist
operations remain retired. No additional runtime feature or dependency is
introduced. The development package's documentation inventory is extended.

## Implementation

- `qualify.py --preflight` verifies the configured full release profile and
  source identity, absolute fixture paths, checksum-pinned RAW inputs, the
  independent corpus manifest and source packaging modes. It does not create
  passing software evidence or modify installed packages. The Debian gate runs
  it after reconfiguration and before building/installing packages, while the
  final gate retains the actual fixture conversion and installed tests.
- Clear stale qualification JSON and RAW preflight records before a new Debian
  run. Retain the candidate source TAR and five produced packages as soon as
  package compilation succeeds, even if later tests fail. Candidate artifact
  presence is not approval; fresh software and publication evidence are required.
- A successful live application recapture replaces its previous workflow and
  performance record with unchecked values. Publish that worksheet before the
  new runtime evidence; interrupted capture cannot carry over passing results.
  Existing observations for other applications remain unchanged. Capture first,
  establish workload budgets and repeat tests after recapture.
- Add the installed consumer integration guide for Photos, Files and Media;
  document ordinary display, export, crop, sequence conversion, thumbnails,
  cancellation, frame ownership and target acceptance. Include it in the
  development documentation package. The guide does not claim actual integration.
- Update the release and target guides to describe the new gates, the last
  supplied Codex baseline (91 Meson suites passed) and current limitations.
- Preserve all 132 previous historical verification files in a supplementary
  ZIP. Remove 104 archived-only files from the production source, retaining
  directly referenced reports, recent milestones and an index with the archive
  SHA-256. Historical results cannot qualify the current source.

## Verification in this environment

- `python3 -m unittest discover -s tests/release -p 'test_*.py'`: 105 passed,
  including three new preflight and recapture tests. Fixture/profile and installed
  library checks in these new tests use mocked inputs; live process identity
  capture uses the running Python process, not an actual Majoris application.
- `python3 tests/release/check_source_docs.py`: 934/934 Vala, 398/398 Python,
  433/433 native header and 1076/1076 native definition declarations documented.
- `python3 -m compileall -q tests/release tests/benchmarks`: passed.
- `sh -n tests/release/qualify-debian.sh`: passed.
- Compared 237 protected runtime, binding, fixture, ABI and primary build/package
  files byte-for-byte with the input ZIP. All match. Only historical verification
  files were removed from the production archive; all are in the supplementary ZIP.
- The complete native/Vala toolchain and repository-pinned formatters are not
  installed. The full build, native tests, 34-codec matrix, Debian package build,
  installed consumer tests and matched benchmarks were not executed here.

## Remaining release requirements

Perform a fresh full Codex build and test run, execute the ordinary codec matrix,
provide the licensed RAW and independent image corpus, qualify installed
packages, test the actual Photos, Files and Media applications, perform matched
performance and physical display/GPU measurements, supply the authorized Debian
maintainer address, and review publication evidence. The placeholder address is
not changed. The supplied application source archive contains no actual consumer
repositories, licensed external corpus, or hardware measurements. Existing
Glycin ICC, sequence gamut, timed metadata and aggregate resource constraints
remain unchanged. This is a release candidate, not a certified production release.
