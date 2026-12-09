# Priority 1: specialist authoring retirement

## Scope and compatibility

Baseline: the 552-file clean source ZIP embedded in Codex qualification
`build-qualification-db85751`, with 91 passing Meson suites in the historical
build. That evidence does not qualify the revised source.

- Removed the independent rendition Core and worker adapters. The four public
  asynchronous methods retain their signatures but return unsupported (or
  cancellation), before staging or modifying destinations. The former private
  pair envelopes 17, 19, 20 and 21 are rejected, as are downgraded pair fields.
  Legacy pair capability keys are always false, even with an older worker.
- Removed automatic DDS/KTX/KTX2 mipmap selection and runtime generation.
  Former selectors fail export validation. Existing texture decoding,
  single-surface compression, and explicit supplied-level layouts are retained.
- Isolated native independent rendition and mipmap generation in test-only
  compilation. Existing native fixture/decoder tests remain registered. The
  runtime worker and thumbnailer do not link the fixture variant. Existing
  ordinary gain-map generation, reconstruction, ICC interpretation and source
  texture interpretation remain required. No format or codec family is removed.
- Updated public integration and protocol tests to require explicit rejection,
  including unchanged destinations and legacy capability behavior. Retained
  the baseline public symbol inventories. This is an intentional behavioral
  compatibility change, not a claim of unchanged authoring functionality.

Other explicit storage/sample layout options, named EXR channels and generated
EXR levels, supplied texture hierarchies, advanced sequence assembly and neutral
legacy adjustment fields remain. Their removal needs separate analysis of
source-preserving conversion, and in some cases a deliberate ABI migration.
The broader specialist removal priority is therefore not fully closed.

## Local checks

- All 99 Python release tests passed.
- Declaration documentation: 927 Vala, 388 Python, 419 native header and
  1,110 native definition declarations, all documented.
- Standalone HDR display/ISO gain-map references and custom ICC SDR/PQ/HLG
  endpoint suites compiled and passed with warnings as errors and undefined
  behavior sanitization, using the test fixture definition.
- Compiled the production gain-map math object without the fixture definition;
  its global defined functions retain ordinary generation, parsing and
  reconstruction, and omit the independent pair authoring functions.
- All four required executable modes restored from the embedded source ZIP.
- Full native codec, Vala, GTK, ABI, installed-package and Debian qualification
  was not executed here. The local toolchain does not contain the full build
  dependencies. In particular, fixture-library linkage and the updated
  integration/worker tests require a fresh complete Codex build.

## Required follow-up

Run the complete production configuration and test suite, verify the ABI
baseline and installed consumers, and build the five Debian packages. Verify
that no retired generator functions are linked into production binaries and
that ordinary conversion across every existing codec remains operational.
