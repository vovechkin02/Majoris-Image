# Third-cycle Priority 2 — Still-image format and variant coverage

Base: `Majoris-Image-2.0.1-Cycle2-Priority9-Image-Media-Interoperability(1).zip`.
The closed still encoder catalog grows from 21 to 33 families. New required
modes are PAM, PCX, XBM, XPM, ICNS, WBMP, Farbfeld, PSD, PSB, KTX, KTX2,
and ASTC. Existing format IDs, export signatures, worker protocol versions,
engineering standards and ABI baselines are retained. The catalog requires
matching Core and worker versions as before. All new processing stays in the
existing isolated worker; no video dependencies are introduced.

The new ASTC dependency is mandatory: Debian 13 provides `libastcenc-dev`
5.2.0. The build probes its LDR API at link time. KTX/KTX2 use a bounded
single-level sRGB RGBA8 profile; the explicit descriptor, level framing,
orientation, payload length and geometry are checked. Native ICNS supports
PNG-backed entries and writes one icon at a standard square size. PSD/PSB
use the flattened composite, without claiming layered editing. The local
Magick coder did not preserve partially transparent merged colors on a
transparent PSD/PSB round trip. Consequently these writers intentionally
accept only opaque composites and reject meaningful alpha retention rather
than silently corrupting color. Explicit compositing is supported. The
remaining document/texture collection variants, HDR texture modes, full
ICNS legacy/JP2 decoding, and extended layered document support are not
qualified by this pass. All still materialization remains bounded.

## Verification

- 68 existing Python release tests passed. Python (29), XML/UI (4), and shell
  (2) syntax checks passed. Declaration coverage: Vala 729/729, Python
  278/278, native headers 79/79, native definitions 243/243.
- Production `texture-codecs.c` compiled with `-Wall -Wextra -Werror`.
  Standalone KTX/KTX2 test linking isolated ASTC stubs (never invoked by the
  KTX cases): 41 checks passed for exact pixels, independent field parsing,
  dimensions, truncation, trailing bytes, corrupted offsets/DFD and excessive
  geometry. This is not ASTC testing or external KTX loader qualification.
- Production `icon-container.c` compiled with warnings treated as errors
  against local MagickWand headers and was linked into a standalone harness
  using the installed shared Wand library. An actual 64x64 PNG-backed ICNS
  round-tripped its RGBA pixel exactly, and invalid page access was rejected.
  Explicit PNG32 encoding also recovered the same RGBA pixel in Pillow;
  the initial palette PNG output was not reliable across ICNS readers.
- Local ImageMagick CLI checks independently exercised eight additional raster
  coders, including 16-bit PAM/Farbfeld/PSD/PSB, RGB PCX, palette XPM, and
  monochrome XBM/WBMP. These checks are backend evidence, not a complete
  ImageKit integration test. The PSD/PSB alpha mismatch informed the explicit
  opaque-composite contract above.
- Existing catalog and cross-format integration executables are extended
  with mandatory availability, depth, selected decoder, pixel/alpha and
  PSD alpha rejection checks. No new test registration or benchmarks.
- Full native build, ASTC compilation and actual ASTC round trip, sandboxed
  ImageKit integration, compiled ABI/GIR and Debian package qualification:
  not run. Meson, Vala, GLib/libvips development packages and astcenc are
  absent locally; an attempted dependency download failed because DNS was
  unavailable. The previously documented gain-map dependency remains a
  separate deployment blocker.

References: Khronos KTX v1/v2 specifications
(https://registry.khronos.org/KTX/specs/1.0/ktxspec.v1.html and
https://registry.khronos.org/KTX/specs/2.0/ktxspec.v2.html), Debian trixie
astcenc development package (https://packages.debian.org/trixie/libastcenc-dev),
and ImageMagick format notes (https://imagemagick.com/formats/).
