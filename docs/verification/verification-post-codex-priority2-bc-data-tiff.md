# Post-Codex Priority 2 — BC4/BC5 and TIFF compression

## Scope and compatibility

Baseline: the supplied Post-Codex Priority 2 RLE/KTX2 archive. The earlier
47/47 Meson result belongs to the Codex baseline, not this revision.
The original engineering standards, ABI lists, worker protocol numbers,
security boundaries, resource ceilings, and historical reports are retained.
No default export format or compression has changed.

## Implementation

- Shared unsigned BC4 and BC5 block encoder and decoder, including both
  interpolation endpoint orders. DDS DX10, KTX 1, and KTX2 support single
  images and equal-sized single-level arrays. KTX2 uses the matching Vulkan
  formats and data-format descriptors. Omitted color channels and meaningful
  alpha cannot be silently discarded. Explicit alpha compositing/discard
  remains available through the existing export policy. Display expansion
  fills omitted channels with zero and alpha with one. The worker retains its
  color-managed display normalization; arbitrary raw data interchange is not
  promised. Signed profiles and legacy ATI FourCC variants are not added.
- Explicit PackBits and Zstandard TIFF modes, alongside none, LZW, and Deflate.
  The shared native selection table checks libtiff codec availability. The
  worker maps named compression options for conventional and direct-HDR stills
  and TIFF collections. The native direct-HDR writer and collection assembler
  verify compression tags at read-back. Older workers cannot silently accept
  new requests because the host checks negotiated catalog capabilities.
- Added two native unit targets and expanded existing catalog, cross-format,
  and selected-page integration tests. No previous tests were removed.

## Verification performed on this revision

| Check | Result |
|---|---|
| Python release tests | 68/68 passed |
| Declaration documentation | 1,948/1,948 documented |
| BC4/BC5 native unit tests | Passed, six container/profile combinations; stills and arrays |
| Existing KTX2 BC1–BC3 framing tests | Passed |
| TIFF compression unit tests | Passed, 15 codec/precision combinations with exact sample comparison |
| Native TIFF sequence assembler | Passed, 25 two-page combinations with compression tags and decoded samples checked |
| Sequence writer standalone compilation | Passed with warnings treated as errors |

The standalone tests used GCC with warnings treated as errors and
UndefinedBehaviorSanitizer. The BC tests linked temporary abort-only stubs for
uninvoked legacy Magick and ASTC functions. These are not delivered or used in
the production build. The TIFF tests used the actual local libtiff 4.7.0. The
sequence assembler was additionally exercised by a temporary native harness
with constructed IAS1 input, bounded TIFF raster records, and structural ICC
CICP tags. The harness covered 8-bit SDR, 16-bit SDR, float32, PQ16, and HLG16
for each of the five compression modes. It did not qualify arbitrary ICC
color transformations or the Vala still-image export path.

## Not run

Full Meson/Vala/GTK compilation, newly added public integration cases,
installed ABI/GIR, package/consumer qualification, full native regression
suite, and formatter qualification were not run. Required development tools
and headers are unavailable in this environment. Codex's previously supplied
binaries and logs are retained as historical input artifacts, not new results.

## Remaining Priority 2 work

This is a partial implementation, not full Priority 2 closure. Outstanding:

- Higher-precision JPEG and additional JPEG 2000 precision/component layouts.
- Additional TIFF sample layouts, specialized BMP variants and indexed ICNS.
- Signed BC4/BC5, legacy ATI FourCC, BC6H/BC7, other GPU block codecs, cubemaps,
  mipmaps, and additional KTX2 compression combinations/Basis Universal.
- HDR texture and ASTC color/precision paths.
- OpenEXR tiled output and additional channel layouts, and additional portable
  sample/precision representations.
- Integrated compilation, tests, installed consumers and Debian qualification
  for the entire post-Codex Priority 2 series, including prior PSD/PSB and icon
  changes.

The existing supported representations are not removed to achieve parity.

## Format references

- Khronos KTX 1: https://registry.khronos.org/KTX/specs/1.0/ktxspec.v1.html
- Khronos KTX 2: https://github.khronos.org/KTX-Specification/ktxspec.v2.html
- Khronos data-format descriptor implementation:
  https://raw.githubusercontent.com/KhronosGroup/dfdutils/main/createdfd.c
- libvips TIFF compression selectors:
  https://www.libvips.org/API/current/enum.ForeignTiffCompression.html
