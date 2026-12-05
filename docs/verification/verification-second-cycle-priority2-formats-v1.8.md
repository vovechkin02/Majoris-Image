# Second-cycle Priority 2 — Required still-format coverage

Baseline: `Majoris-Image-2.0.1-Priority7-Animation-Sequence-Export(2).zip`.
Engineering standard: v1.8, byte-identical to the supplied document.

## Implemented source changes

- Expanded the closed encoder descriptor from 11 to 21 families. Added BMP,
  ICO, QOI, TGA, DDS, PBM, PGM, PPM (PNM alias), Radiance HDR (RGBE alias),
  and PFM. No arbitrary saver fallback is exposed as a public encoder.
- Added bounded, explicit MagickWand raster decoding and encoding inside the
  existing isolated worker. ImageMagick 7 is a mandatory build dependency;
  existing HEIF/AVIF decode plugins and x265/aomenc encode plugins become
  mandatory Debian dependencies. The Core package requires Glycin loaders.
- Added portable libvips writers and explicit float normalization for Radiance
  RGBE and PFM. PBM exposes actual one-bit precision. No fake HDR mode is
  advertised for formats that lack one.
- Baseline encoder discovery checks the corresponding native loader and saver
  or both Magick coder entry points. `required-baseline` separates required
  modes from installed facts. The catalog and round-trip tests fail if a
  baseline still codec is missing; they do not skip those formats.
- The existing Core, GTK public method signatures and worker request protocol
  are unchanged. Native parsers remain within the existing sandbox, and
  destination publication still uses the existing protected export transaction.
- Documented the image/media split in `docs/format-scope.md`. No video decoder,
  motion-photo demultiplexer or media-library dependency was added.

## Boundaries and decisions

New raster output is conventional 8-bit SDR; ICO is one icon, DDS a single
uncompressed texture. New raster decoding bounds aggregate pixels to 32 Mi
and image entries to 256. New portable/legacy writers require explicit metadata
removal and normalize to the supported color representation. Source ICC is
retained when valid and compatible, but arbitrary source metadata is not
transported by the new raster adapter. PBM quantizes to one bit; PGM and PPM
support 8/16-bit; PNM writes PPM. Radiance RGBE is shared-exponent precision,
not exact float32; PFM stores float32. These are format contracts, not optional
codec availability. No claim is made that every exotic container variant is
supported. SVG authoring and camera-sensor RAW generation are outside raster
encoding. Other installed decoder families outside the required list are not
promoted to writable formats without explicit support.

The still-mode baseline is now mandatory in source and packaging policy;
actual availability on a built installation is not established in this
editing environment. Existing optional libuhdr gain maps and timed sequences
remain unchanged, as do the previously documented fallback and animation
limits. Direct PQ/HLG HDR output and HDR PNG remain the next HDR priority.
Native image animation belongs to ImageKit; embedded or paired video belongs
to the media library and application orchestration.

## Verification performed

| Check | Result |
| --- | --- |
| Existing Python release-policy tests | 68 passed |
| Python syntax | 29 files parsed |
| XML/UI syntax | 4 files parsed |
| Shell syntax | 2 files checked |
| Declaration documentation | Vala 594/594; Python 277/277; native headers 54/54; native definitions 154/154 |
| Engineering standard | Byte-identical |
| Native build, round trips, sandbox execution, compiled ABI and packaging qualification | Not run: Meson, valac, libvips and MagickWand development stack unavailable |

The existing catalog, cross-format and headless API tests were extended;
no new test executable or benchmark registration was added. JP2 fixture
creation now rejects missing support instead of creating an empty file.
Before release, compile on Debian 13 with the required plugins and ImageMagick
7, run the existing integration/security/installed-consumer tests, confirm
all new formats decode from the sandbox's extensionless source path, check
RGBE/PFM extended samples, and verify actual alpha and precision behavior.
Do not infer native qualification from static checks.
