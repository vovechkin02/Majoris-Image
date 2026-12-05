# Cycle 3, Priority 4 — Animation codec completion

## Scope and compatibility

Input: `Majoris-Image-2.0.1-Cycle3-Priority3-HDR-Representations-Metadata(1).zip`.
The supplied Majoris Engineering Standards v1.8 is unchanged. Native APNG
composition and JPEG XL/HEIF sequence source paths are added to the existing
worker, preserving public APIs, recipe versions, protocol versions, existing
ABI baselines and benchmark sources. The still-image catalog remains at 33
families. New animation modes are advertised independently of still modes.

The required full sequence profile now fails configuration when the HEIF
image-sequence APIs are absent. Debian 13's current security libheif package
meets the declared >= 1.23 dependency; the local implementation environment
has libheif 1.19.8. libjxl >= 0.11 is required; its local runtime library is
present but its development headers are not. The previous libuhdr deployment
requirement is unchanged. Explicit reduced diagnostic profiles remain.

## Verification performed

| Check | Result |
| --- | --- |
| Existing Python release tests | 68/68 passed |
| Python syntax | 29 files |
| XML/UI syntax | 4 files |
| Shell syntax | 2 files |
| Declaration documentation | Vala 738/738; Python 280/280; native headers 100/100; native definitions 292/292 |
| Native APNG compositor compilation | Passed with `-Wall -Wextra -Werror` |
| Existing sequence writer compilation | Passed with AVIF enabled and reduced, warnings treated as errors |
| Standalone APNG tests | 60 assertions passed |
| Additional native regression tests | 20 assertions passed |
| Full native Meson/Vala/GTK compilation | Not run |
| JPEG XL and HEIF sequence writer/reader compilation and round trips | Not run; development headers / compatible libheif APIs unavailable |
| Full native integration, ABI and GIR tests | Not run |

The independent tests called the actual compiled APNG reader through ctypes
and used generated PQ and HLG delta APNG fixtures, palette/tRNS, Pillow SDR
frames, CRC corruption, truncated data, invalid offsets, oversized pre-IDAT
control areas, and Adam7 data generated independently with ImageMagick. They
checked geometry, exact integer samples for SOURCE and disposal, linear-light
OVER within quantization error, duration, loop count and timestamp. The extra
regressions exercised real APNG/AVIF/TIFF output via the existing native writer;
Pillow reopened APNG and TIFF. TIFF staging used an isolated test `/job`
directory and an ICC-tagged input, as required by the production adapter.
The 80 assertions are standalone checks, not 80 Meson test registrations.

Existing native test executables now include the generated HDR partial-frame
APNGs, JPEG XL and HEIF SDR/HDR conversion, catalog checks and required feature
flags. The JPEG XL/HEIF native tests have not yet executed. No new Meson test
registrations or benchmarks are added. The full release must compile against
real libjxl and libheif headers, run the existing integration/security and
installed consumer/ABI/GIR suites, and confirm both sequence codecs with their
mandatory runtime plugins before claiming native qualification.

## Remaining limitations

See `docs/animation-codecs.md` for supported profiles and bounds. JPEG XL and
HEIF source paths are not independently qualified. Arbitrary ICC/HDR APNG and
JPEG XL profiles, gain-map animations, animated metadata retention and persistent
native decoder/encoder sessions remain outstanding. APNG fallback for unsupported
SDR profiles is retained. HEIF image-sequence support is deliberately not a video
track decoder. The media subsystem is unchanged. Native JPEG XL and HEIF assembly
retain the prior 128-frame aggregate staging budget; the HEIF per-frame limit is
16 Mi pixels. Unsupported contracts fail rather than silently promising parity.
