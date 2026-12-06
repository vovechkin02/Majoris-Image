# Post-Codex format and codec coverage audit

## Verified baseline

Input: `Majoris-Image(20261206-014958).zip`, 551 files (590 entries including
folders). The archive passed ZIP integrity. All 438 files outside the three
qualification-artifact directories matched the included qualified source TAR
byte for byte. The newest evidence is in `build-parity-8c60706`, not the older
`build-closure` or `build-qualification` trees. Its 63 Meson JSON results are
all OK. The verification record reports a clean 356-step build, 62 selected
release tests, all 41 benchmark workloads, nine real RAW files, a Debian gate
of 59 passes and one external-RAW skip, five installed binary packages and four
debug packages, installed consumers, ABI baselines (293 Core and 77 GTK
exports), and a local sanitizer harness with 369,759 executions. These are
results for the unchanged Codex input, not the new changes below.

The explicit opt-in AVIF sequence content-light test separately crashed with
SIGSEGV in `avifEncoderFinish` on libavif 1.2.1. The guarded default profile
passed. Physical HDR scanout and physical touch were not measured.

## Coverage inventory

There are 34 canonical encoder identifiers in `EncoderFormat.all()`. The table
covers each identifier exactly once. A row records a behavioral test (not only
a capability flag); it does not imply all optional representations have an
independent external fixture. Tests generally generate small deterministic
fixtures; RAW and selected animations also use independently generated sources.

| Canonical format IDs | Primary existing tests and additional coverage |
| --- | --- |
| jpeg | Full-resolution cross-format export; Lossless JPEG public export; Specialist JPEG, Basis and OpenEXR layouts; new specialist public round trips (12-bit DCT, predictive 8/12/16) |
| png, tiff | Full-resolution cross-format export; Headless Core API; Native image processing references; TIFF compression/precision/collection suites; APNG/HDR sequence suites |
| webp, gif | Full-resolution cross-format export; Decoder selection and composited APNG frames (timing and animated export) |
| avif, heif, jxl | Full-resolution cross-format export; Native image processing references (HDR transfers and gain maps); Decoder selection and composited APNG frames; JXL gain map and HEIF HDR metadata suites |
| exr | Headless Core API (linear HDR, named channels, collections); OpenEXR region decoding; Specialist JPEG, Basis and OpenEXR layouts |
| uhdr | Native image processing references; installed gain-map consumer; new build-tree Ultra HDR public gain-map round trip |
| jp2, j2k | Full-resolution cross-format export; JPEG 2000 precision and TIFF sample layouts; signed/subsampled profiles in Explicit sample grids, icon collections and HDR gray profiles |
| bmp, ico, icns | Full-resolution cross-format export; BMP RLE packet round trips; BMP and PAM sample layouts; Classic indexed ICNS palette and mask round trips; icon collection tests |
| qoi, tga | Full-resolution cross-format export; QOI wide-image/alpha and crop cases |
| dds, ktx, ktx2 | Full-resolution cross-format export; Headless Core API; advanced texture, block layout, signed data, generated mipmap and collection native tests; new Basis public and native geometry tests |
| pbm, pgm, ppm, pam | Full-resolution cross-format export; BMP and PAM sample layouts; Explicit sample grids (MAXVAL, tuples and invalid grids) |
| hdr, pfm | Headless Core API (HDR signed samples, RGBE rejection and positive samples); Specialist JPEG, Basis and OpenEXR layouts (grayscale PFM) |
| pcx, xbm, xpm, wbmp | Full-resolution cross-format export (geometry, precision, monochrome/color samples) |
| farbfeld | Full-resolution cross-format export (RGBA16, edge region) |
| psd, psb | Full-resolution cross-format export (8/16-bit merged transparency and flattening); Still-image variant round trips and malformed framing |
| astc | Full-resolution cross-format export; HDR ASTC KTX2 texture profiles (all 14 footprints, raw, linear and sRGB LDR) |

Decode-only SVG has region and public viewer coverage. The input lacked a dedicated SVGZ fixture; this revision adds its compressed
vector counterpart and public preview and region comparison. Nine real RAW samples exercise eight
container extensions (CR2, CRW, RAF, NEF, ORF, DNG, PEF, ARW). The decoder catalog
also lists CR3, NRW, SR2, RW2, SRW and MRW; those six families lack their own
real-camera fixture in the manifest. The installed Glycin and libvips catalogs
include additional environment-dependent MIME types and loader operations;
there is no claim of exhaustive fixtures for all third-party plugins or every
camera model. Synthetic RAW authoring and vector authoring are outside the
raster library contract. Motion video is the Media library's responsibility.

## Changes after audit

- Added permanent public specialist codec tests: four JPEG precision routes,
  three Basis still routes, and three Basis two-page array routes. They assert
  decoder identity, source precision, geometry, sample tolerance, layer order
  and opaque alpha. Seven earlier still probes had only separate Codex logs.
- Extended the existing texture collection native test with 21 Basis cases:
  three compressors by seven geometries (2D arrays, cubes, supplied mip chains,
  cube arrays, cube/mip chains, mip arrays and mipmapped cube arrays). Tests
  select every page, validate color and dimensions, reject out-of-range pages
  and invalid staged geometry, and require failed-output cleanup.
- Reused the installed Ultra HDR scenario as a build-tree integration test
  when that configured backend is present; it is mandatory for release mode.
- Added deterministic SVGZ and public preview/region equivalence coverage.
- Baseline still exports now assert actual decoded color or monochrome
  neutrality in addition to the previous dimensions and routing checks.
- Fixed a decoder capability omission in `native/codec-catalog.c`: DDS, KTX,
  KTX2 and ASTC now report HDR/high-depth potential; extended JPEG has its own
  high-depth decoder entry. Per-file capability negotiation is unchanged. The
  existing decoder catalog integration scenario asserts these properties.
- Expanded `tests/release/qualify.py` mandatory inventory from 44 to 64 in full
  release mode (49 Core, 10 GTK, 5 release). Every previous full-run target is
  mandatory in the release profile except the environment-dependent Wayland
  lifecycle test. Two new integration targets are registered. No existing
  assertions or test registrations were removed. The expected full profile has
  65 Meson targets, including Wayland where available.
- Restored qualified POSIX source-file permissions from the matching source TAR;
  the incoming ZIP had no Unix mode for `debian/rules` and the installed
  consumer script. Existing build evidence, standards and ABI baselines are
  retained byte for byte.

## Checks executed on the revised source

- Python release unit tests: 68/68.
- Declaration documentation: current checker reports 867 Vala, 281 Python,
  290 native header, and 772 native implementation declarations (2,210 total).
  The checker excludes Vala/C test declarations; new test functions have explicit
  comments.
- Native Basis-only replay: all 21 added geometry cases passed with warnings as
  errors and UBSan against the actual libktx 4.4.2 binaries and headers extracted
  from the supplied Codex dependency packages. This isolated replay invoked the
  production `image_basis_collection_write`, `image_basis_read`, staging reader
  and PNG decoder directly. It did not execute the public collection dispatcher
  or the full texture collection test target. No codec stubs were used.
- Complete Meson/Vala compilation, new public integration cases, full current
  native suite, packaging and ABI/GIR: not run on this modified source. Codex
  must execute them. The existing qualification logs are preserved as baseline
  evidence only.

## Remaining implementation and qualification work

The defined practical still-format parity scope has source paths and passed
full baseline qualification. It is reasonable to close the implementation
stage after the new test revision passes, rather than demand exhaustive optional
subformats. Explicit limits remain: raw ASTC does not signal linear versus sRGB
LDR, typed new EXR UINT/HALF and deep planes are not authored, arbitrary external
texture arrangements require fixtures, and the BPTC encoder does not search
every possible mode. Valid single-/multi-mode encoders already support both
formats. These are distinct from missing baseline codec families.

The next implementation priority is HDR/color-management correctness: bounded
arbitrary LUT-based HDR ICC interpretation, iccMAX policy, broader consistent
HDR metadata and rendition handling, and AVIF sequence content-light support
only after an actual dependency fix. The PNG gain-map contract remains a
standards/interoperability research question, not an invented output format.
Further work includes persistent native sequence sessions, timeline-only
inspection (`FrameTimeline.extend` currently opens each indexed preview),
bounded streaming processing, metadata retention across containers, physical
HDR compositor/display qualification, and real Photos/Files/Media/ISO consumer
integration. Deep-image authoring and video playback are not baseline image
control requirements.

For coverage, the next useful additions are external fixtures per specialist
representation (particularly independent JPEG 2000, Basis, EXR and ASTC
encoders), the missing six RAW families and repeatable public
fixture probes for advanced KTX/DDS orientation and alpha metadata. The latest
Codex logs show those public texture probes succeeded, but their temporary
fixture replay is not a permanent Meson target. Do not equate 34/34 baseline
formats or 65 passing targets with every bit-depth/compression/color/metadata
combination or third-party decoder being tested.
