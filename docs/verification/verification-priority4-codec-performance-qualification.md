# Priority 4: Codec conversion and performance qualification

## Scope

Use the supplied Priority 3 Practical Fidelity source as the baseline. Preserve
all production source, VAPI, codec dependencies, Debian package definitions and
ABI baseline inventories. Previously retired independent rendition authoring
and generated mipmaps remain retired. No new runtime feature or dependency is
introduced.

## Implementation

- Added the required `Consumer codec conversion matrix` integration suite:
  34 advertised still encoders in a full build, with the explicit Ultra HDR
  diagnostic exception (33) when its dependency is absent. It uses default
  filename-driven conversion, a known asymmetric original-resolution crop,
  numeric linear RGBA checks, reopened format/geometry/range, representative
  bit depth, gain-map identity and source byte integrity.
- Retained the existing full-resolution conversion, alpha, HDR, ICC, animation,
  collection and specialist-layout regression suites. The new test is one
  representative case per format, not a Cartesian product of codec options.
- Added a deterministic 4000 × 3000 JPEG workload to the existing fixture
  generator without altering the tiny navigation fixture.
- Fingerprinted five ordinary workloads (open, JPEG, render, thumbnail,
  animation). Thumbnail validation decodes the PNG after the timed request
  so path-dependent metadata does not affect the fingerprint or request latency.
  Raw process measurements still include validation. Animation hashes include
  timing and loop count. Matched qualification requires each workload's output
  fingerprint and complete independent timing samples.
- Added three Python regression cases for consumer comparison and raw sample
  reduction; integrated the conversion suite with mandatory release validation.

## Verification in this environment

- `python3 -m unittest discover -s tests/release -p 'test_*.py'`: 102 passed.
- `python3 tests/release/check_source_docs.py`: 934/934 Vala, 393/393 Python,
  433/433 native header, 1076/1076 native definition declarations documented.
- `python3 -m compileall -q tests/release tests/benchmarks`: successful.
- The Vala compiler and Meson are not installed locally, and the full codec
  development stack is unavailable. The new matrix, fixture generator and
  benchmark executables have not been compiled or executed here. A fresh
  full-profile Codex build, complete regression run, and matched benchmark
  comparison must establish their actual results. No performance improvement
  or 34/34 executed conversion result is claimed for this revision.
- Physical display, actual Photos/Files/Media application and real-image corpus
  testing remain target-system requirements. Existing Glycin ICC, sequence
  gamut/metadata and resource restrictions are unchanged.
