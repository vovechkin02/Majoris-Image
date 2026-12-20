# Viewing Priority 2: bounded large still rasters

## Current contract

The bounded viewing policy remains unchanged: 64 Mi-pixels for eligible
RGBA8 JPEG/PNG/QOI, 32 Mi-pixels for other qualified integer stills and
16 Mi-pixels for ordinary float/ICC conversions. The side, encoded byte,
256 MiB response, worker memory/CPU, deadline and concurrency limits are
unchanged. No preview resampling, public API, new production dependency,
new runtime abstraction, editing, or conversion feature is introduced.

AVIF, HEIF and JPEG XL now share the existing reference ICC recognition
for eligible oversized stills. AVIF checks before and after decoding;
HEIF owns a single bounded ICC buffer and checks encoded, transformed and
decoded geometry, rejecting conflicting encoded PQ/HLG before codec output
allocation and checking decoded metadata only when encoded NCLX is absent.
JPEG XL obtains the actual data ICC profile at the color-encoding event
and reuses that buffer for ordinary conversion. Sequences, gain maps,
floating-point data and nonmatching profiles retain their existing policy.

The ICC recognizer compares v2.1–2.4 against the serialized Little CMS
v2 reference, including the exact sampled curves, and v4 through 4.4
against the parametric reference. It does not accept arbitrary v2 profiles,
a v4 profile with a changed version header, alternate LUTs, unknown color
tags or approximate profile matching. The v2 reference is a conventional
sampled sRGB encoding, not a claim of identical continuous curve values
at every possible precision.

The mandatory inventory contains 27 Meson tests. Separate fresh-process PQ
and HLG cases exercise compact 24 MP asymmetric PNG16 sources. Both measure
actual isolated loading, SDR fallback, mapped viewport rendering and viewport
readback, before downloading the full source texture for numerical validation.
Each reports its own positive elapsed time and consumer peak RSS. The PQ case
also cancels at the existing real fallback checkpoint. The two cases, maximum
SDR and worker resource tests run exclusively to avoid competing for memory.
Installed maximum SDR and HDR require positive elapsed time and peak RSS;
both require a synchronized viewport readback and passing pixel verification.
The installed SDR source is opaque red; the installed HDR float TIFF uses
uniform linear RGB (4.0, 0.5, 0.25) to check a red-dominant opaque pixel
independent of repeating tile patterns. The HDR comparison tolerates
destination-specific tone mapping.

Additional large reference-ICC regressions check three distinct color and
alpha regions in AVIF RGBA8, HEIF 10-bit RGBA in 16-bit storage, and JPEG XL
RGBA16. ICC-bearing AVIF and HEIF fixtures explicitly combine the reference profile with conflicting PQ and
HLG declarations and verify rejection under the existing policy. Selected
48 MP JPEG and PNG regressions retain distinct region, rotation and alpha
checks. A conflicting PQ HEIF with a deliberately undecodable single item
requires metadata rejection ahead of decoding. Baseline catalogs, the public
API, wire format and resource limits are unchanged.

## Verification

- Independent libheif 1.23.7 decoded the new 4096 x 4098 reference-ICC
  alpha HEIF at its native 10-bit precision under the existing worker AS/CPU
  caps. All three RGBA sample regions matched exactly, and the ICC color
  tags match the Little CMS reference. This verifies the asset and native
  codec, not the full production adapter. Independently, libheif accepts
  the shortened conflicting HEIF metadata and returns an invalid-input
  error when asked to decode its one-byte extent.
- Declaration documentation: 1249/1249. Python documentation and qualification
  regression suites: 31 tests passed. All 27 required literal registrations
  are present.
  Fixture regression: 25 passed. Frozen catalog: 100 cases, 37/37 families.
  Focused native orientation, encoded-input, and numerical tone-mapping
  tests passed. The actual tone mapper yields RGBA8 (255, 99, 71, 255)
  after quantizing the installed HDR fixture color, within its assertion
  bounds; this does not replace mapped-renderer execution.
- In the preceding candidate, independent Pillow AVIF decoding confirmed all three expected colored
  RGBA8 regions within three RGB codes with exact alpha. Direct libjxl
  runtime decoding of the new ICC-only 4096 x 4098 RGBA16 asset under the
  unchanged worker AS/CPU limits returned all three exact color/alpha
  samples. Independent libheif runtime checks confirmed both conflicting
  ICC/NCLX fixtures retain their ICC and intended PQ or HLG transfer. These
  checks validate fixture contents, not end-to-end production adapters.
- In the preceding candidate, the actual ICC matcher was extracted and
  compiled against the local
  Little CMS runtime using ABI declarations outside the repository:
  reference v2.1/v2.4 and v4.0/v4.3/v4.4 accepted; a v4 profile with
  changed v2 version header rejected. Independent 65,536-pixel RGB8
  relative-colorimetric conversion comparison between the v2 and v4
  references yielded identical integer output. The focused extracted native
  BMP reader and common geometry/input/response code accepted a full-size
  v2-profiled BMP and rejected a modified sampled curve under the original
  worker address-space and CPU limits. Unused conversion/RAW paths abort in
  that external harness; no stubs are included in the archive.
- Independent Pillow and libheif runtime checks confirmed the new
  ICC-bearing AVIF/HEIF fixture structure, original geometry and profile
  identities. The libjxl runtime confirms both compact ICC-only JXL
  fixtures expose the actual intended data profile; the matcher accepts
  the reference and rejects the modified curve. Direct libjxl runtime
  decoding of the 4096 x 4098 reference-profile source under the original
  AS/CPU caps produced the full RGBA8 geometry and correct sample values.
  It is not a compiled production adapter test. Independent Pillow checks
  confirmed both 24 MP HDR fixtures' exact three sample regions.
- During the source-only implementation, native Meson/Vala/GTK, complete
  production decoder/sandbox, installed rendering and physical HDR
  qualification had not been run: development headers and target toolchain are unavailable.
  The Python release checker uses synthetic positive outputs in its
  regression tests; no native renderer timings or peak RSS are claimed.


## Implementation history and boundary details

Baseline: `c09c117c901f1ff4129ef91791408da09cca06a8` (uploaded GitHub archive).
Priority 2 initially raised eligible JPEG/PNG integer stills from 16 to
32 Mi-pixels, then added WebP, QOI, integer PQ/HLG PNG, TIFF and modern
still codecs. The complete RGBA8 budget was subsequently enabled for
eligible JPEG, PNG and QOI. Other eligible integer stills use 32 Mi-pixels:
single-frame GIF, WebP, TIFF, AVIF, HEIF, JPEG XL, BMP, TGA, JP2/J2K,
PSD/PSB composites, PCX, XBM, XPM, WBMP, single-image Netpbm and
single-surface DDS/KTX/KTX2/ASTC. Uncompressed formats including Farbfeld
and PPM are constrained by the ordinary encoded input budget. GIF stops
at a second frame for an oversized canvas; Netpbm and texture containers
check their presentation topology. Float textures, multi-presentation
sources, nonmatching ICC transforms and gain-map reconstruction retain
the ordinary layout limit.

The shared worker geometry/layout validation and independent Vala host
validation enforce the 8192 side and 256 MiB response caps. Ordinary
encoded input is capped at 32 MiB (recognized RAW 64 MiB), worker address
space at 768 MiB and CPU at five seconds. PCX row padding remains bounded.
The 32 Mi-pixel allowance for integer HDR uses the existing strip-based
fallback and 256 MiB RGBA16 output ceiling. Larger admissions do not
guarantee every internal codec allocation fits those limits, or reduce
aggregate native/fallback texture memory.

The reference ICC path covers eligible RGB JPEG, PNG, WebP, TIFF,
PSD/PSB, BMP, JP2, AVIF, HEIF and JPEG XL. It recognizes reordered tags,
informational description changes and optional missing chromaticity;
if supplied, chromaticity must match. Required PCS matrix, white point,
adaptation and transfer tags must match exactly. Ordinary-size profiles
retain the existing transform, as do supported CMYK and calibrated
sources. No approximate color matching is introduced.

Earlier targeted evidence (not a current full native build):

- Extracted native JPEG/PNG, WebP, QOI, orientation, geometry and response
  code passed 24 MP integer cases, including PQ/HLG PNG, and geometry
  rejection probes under worker limits.
- Focused native legacy/texture/Photoshop/BMP/QOI readers and allocation
  code passed large raster, padded PCX, ICC PSD/PSB and exact 256 MiB QOI
  cases. Strict C syntax checks passed for legacy, PSD, texture and
  invalid-response readers. Unused RAW and arbitrary ICC conversion
  paths were stubbed only in external harnesses; none ship.
- Independent Pillow checks of the 48 MP oriented JPEG and alpha PNG,
  progressive JPEG, Adam7 PNG, boundary PNG16, BMP and JP2 fixtures
  confirmed geometry and expected samples. The JP2 production adapter
  was not compiled or executed locally. Direct libjxl decoding of the
  large fixture succeeded under the address-space cap even when the
  FFmpeg wrapper exceeded it.
- The reference ICC matcher passed canonical, reordered, informational,
  version, altered transfer/matrix/adaptation/white point, truncated
  and unexpected-tag probes against the local Little CMS runtime.

## Deliberate boundaries and release gate

Large sources exceeding existing budgets continue to report resource
errors rather than silently reducing resolution or precision. A new
source/presentation geometry contract for reduced-resolution previews or
a tiled engine is outside this bounded viewing scope. Full target
Meson/Vala/GTK, worker, sandbox, installed API/renderer and package construction
subsequently passed on Debian 13. See the current candidate report in
[qualification](qualification.md). Physical display qualification remains
pending. Positive timing and peak RSS are observations, not machine-specific
performance thresholds.
