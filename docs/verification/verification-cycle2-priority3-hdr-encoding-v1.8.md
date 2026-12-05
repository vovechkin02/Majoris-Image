# Second-cycle Priority 3 — HDR still encoding

Base: `Majoris-Image-2.0.1-Cycle2-Priority2-Still-Format-Coverage(1).zip`.
Engineering standard: v1.8, byte-identical to the supplied document.

## Implementation

- Add explicit PQ, HLG, linear, gain-map and legacy HDR representation
  selection with absolute reference-white and peak-luminance settings.
  Version 5 carries the settings across the worker boundary; old workers
  reject new policies rather than silently ignoring them. Legacy HEIF/AVIF
  HDR still selects gain maps. Matched Core/worker is required for the new
  PNG HDR/preserve requests.
- Add row-based 16-bit RGB(A) Rec.2020 PQ/HLG PNG writing with cICP and
  matching HDR color annotation during decode. Add native high-depth
  Rec.2020 PQ/HLG HEIF/AVIF writing with explicit NCLX, and primary still
  decoding with normalized sample ranges. The writer verifies HEIF/AVIF
  header geometry, depth, alpha presence and color signaling before
  publication. Existing SDR and linear writer paths remain separate.
- Reuse the existing linear-light transform, alpha, source pinning and
  safe publication pipeline. No new Core codec dependencies, video paths
  or public encoder hierarchy. Native transfer-coded output explicitly
  requires metadata removal; it does not promise source ICC retention.
- Full-profile libuhdr >= 2.0.2 with HEIF/AVIF support is mandatory by
  default. Runtime availability tests codec selection and plugins; output
  is checked as a gain map before publication. Full native qualification
  requires JPEG/HEIF/AVIF gain-map round trips. Reduced stock-Debian CI
  remains explicitly diagnostic, not a supported shipping profile.
- The additive `hdr-representations` catalog distinguishes PQ/HLG from
  the existing legacy HDR flags. The existing ABI baseline files and
  benchmark definitions are preserved. Release qualification explicitly
  requires the existing encoder catalog and cross-format test entries.

## Limits and deployment blockers

HLG currently uses the existing 1000-nit display model. PQ accepts an
explicit ceiling up to 10000 nits. These are sample mapping/validation
policies, not mastering-display signaling; no MaxCLL/MaxFALL is invented.
Meaningfully out-of-gamut, nonfinite and above-peak pixels are rejected.
Native direct paths are bounded to 32 Mi pixels. Direct HEIF/AVIF encoding
uses a quality setting, not lossless pixel encoding. PNG quantizes to 16-bit
samples. HDR animation and full metadata preservation remain outside scope.
The existing image/media responsibility boundary is unchanged.

The Debian package index lists libuhdr 2.0.2 in testing/unstable rather than
Trixie. The Majoris repository must supply a compatible backport built with
`UHDR_ENABLE_HEIF=ON`; no backport package or ISO changes are included.
See `docs/hdr-build.md`. Do not label the package installation complete until
that dependency and all native tests are verified.

## Verification performed

- Existing Python release-policy tests: 68 passed.
- Declaration-documentation checker: Vala 604/604; Python 277/277;
  native headers 59/59; native definitions 165/165.
- Production `hdr-transfer.c` compiled independently with a C11 compiler,
  `-Wall -Wextra -Werror`. A standalone ctypes harness checked 19 numerical
  and invalid-input cases using independent PQ/HLG inverse equations. This
  establishes the transfer helper's tested arithmetic, not a full codec test.
- Python, XML/UI and shell syntax checks passed. Supplied standard and old
  ABI symbol baselines retained. ZIP integrity and permissions checked.
- Existing native imaging, headless integration, catalog and worker-protocol
  test executables were extended. No new test executable or benchmark
  registration was added.
- Full Meson/Vala/C codec compilation, actual HDR PNG/HEIF/AVIF and gain-map
  file round trips, package build, installed ABI/GI, GTK/runtime tests and
  hardware HDR: NOT RUN. Required Meson, valac, GLib/libvips development
  dependencies, HEIF encoding plugins and libuhdr are unavailable here.
  The new codec paths are source implementations pending native acceptance.
