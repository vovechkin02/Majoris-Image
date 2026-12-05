# Priority 1 — Encoder capability catalog

Baseline: `Majoris-Image(20261203-020400).zip` (2.0.1).
Engineering standard: supplied v1.8, identical to the repository-pinned copy.

## Implementation

- Added the shared internal `EncoderFormat` descriptor for nine implemented
  still-image encoder families and their existing lowercase aliases. The
  descriptor provides mode, precision and compression validation and meaningful
  codec-control descriptions.
- Added additive public `EncoderRegistry.installed_encoders(Cancellable?)`,
  returning a version-1 JSON catalog. The new sandbox operation returns only
  installation facts. Core validates the response shape, version, identifiers,
  mode support and boolean types before generating public descriptions.
- Worker availability distinguishes libvips/libheif SDR savers, TIFF, mandatory
  native HDR EXR/JXL, and optional libuhdr gain-map containers. JPEG coefficient
  transforms remain independent of ordinary JPEG saver availability.
- Static option validation now rejects unsupported mode/depth combinations
  earlier. EXR and Ultra HDR JPEG are exposed only through their implemented
  HDR modes, and EXR/JXL HDR accept 16 or 32 bits. This deliberately excludes
  unverified generic SDR EXR or UHDR saver routes. Gain-map and coefficient
  paths retain legacy accepted depth settings but do not advertise a selectable
  depth. Legacy ignored quality, compression and lossless settings are not
  reinterpreted. Color, metadata, tone mapping and alpha policy are unchanged.
- Export options are snapshotted before asynchronous source preflight, and
  installed-codec checks run before source pixel decoding. Existing native
  source pinning, worker limits, output suffixes, publication, and cancellation
  are retained. No new codec dependencies are added to Core. The existing
  worker request and failure schemas are unchanged; discovery is an additive
  operation and requires a matched worker installation.
- Existing ABI baseline symbols are retained; two expected additive public
  async symbols are recorded. Compiled ABI, GIR and VAPI validation are pending.
  Package version and SONAME remain 2.0.1 and ABI 2.
- Added one focused integration test; no benchmark additions or wider test
  matrix. It checks the actual discovery worker, static validation, optional
  gain-map flags, cancellation and early missing-codec rejection.

## Scope boundaries

The catalog intentionally does not list every libvips saver as supported.
Additional output formats, fallback-decoded export, explicit HDR/SDR and alpha
policy, selected frame/page export, crop controls, and animation encoding
remain separate implementation priorities. Availability is not a guarantee
that a particular input can be encoded. The HEIF family lists HEIC as an
accepted identifier; the exact suffix is checked again at export time.

## Verification performed in the editing environment

- Existing Python release-policy and diagnostic tests: 68 passed.
- Python AST parsing: passed for the existing source tree.
- Declaration documentation: Vala 478/478; Python 277/277; native headers
  45/45; native definitions 141/141 recognized declarations documented.
- Bundled standard: byte-identical to the supplied v1.8 document.
- Native compilation, new Vala integration test, installed ABI/GIR/VAPI
  checks, runtime export tests and performance benchmarks: NOT RUN. Meson,
  valac and required development dependencies are absent in the environment.
- No measured performance improvement is claimed. Discovery runs on demand;
  ordinary export does not launch an additional discovery subprocess.

Before release, build the normal Debian 13 profile and a profile with
`-Dultrahdr=disabled`, run the focused test and existing headless/export and
worker protocol tests, then run installed consumer and ABI checks. When a
container-capable optional libuhdr build is available, run the same focused
integration test with that configuration. The existing benchmark suite need
not be expanded for this change.
