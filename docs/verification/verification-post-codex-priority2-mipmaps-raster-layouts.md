# Post-Codex Priority 2 — Generated mipmaps and raster sample layouts

## Scope

Input: `Majoris-Image-2.0.1-Post-Codex-Priority2-Compressed-Layouts-Indexed-ICNS(1).zip`.
This revision extends still-image format parity without changing existing
public symbol baselines or default export behavior. It does not establish
complete Priority 2 closure.

- DDS, KTX and KTX2 accept the still-only `generate-mipmaps` selector for
  a complete uncompressed RGBA8 chain. It preserves normalized base samples
  exactly. Lower levels use area-weighted sRGB-to-linear filtering with
  premultiplied alpha, followed by conversion back to straight sRGB. Odd
  dimensions use the entire source footprint, and a fully transparent
  generated sample has zero RGB. At most the current and next reduced
  levels are retained; the existing aggregate 128 MiB layout budget and
  maximum 15 levels still apply. The 1x1 case writes a single surface.
- BMP accepts `rgb555` (lossy, opaque RGB bitfields) and `bgra` (top-down
  V4 bitfields with explicit alpha masks and sRGB signaling). Existing
  RGB565 and default BMP encoding remain unchanged.
- PAM accepts `grayscale` and `grayscale-alpha` for neutral RGB samples at
  8 or 16 bits per channel. Native authoring writes the exact grayscale
  tuple, big-endian for 16-bit data. Non-neutral colors fail instead of
  undergoing implicit conversion; opaque gray rejects meaningful alpha
  after the selected export alpha policy is applied.
- The registry negotiates `generated-mipmaps`, `bmp-bitfield-variants`,
  and `pam-gray`; older workers do not advertise or receive the new
  requests. The worker protocol number is unchanged. Public catalog and
  cross-format integration regressions have been extended.
- The native texture adapter owns layout and resampling, the raster adapter
  owns bitmap/PAM encoding, and the existing registry/worker boundary owns
  selection. No additional GoF hierarchy is needed.

## Executed qualification

Native compilation used the local ImageMagick 7.1.2 Q16HDRI build, libpng,
OpenJPEG, zlib and Zstandard. The following seven standalone native test
executables passed with `-Wall -Wextra -Werror -fsanitize=undefined`:

| Test | Result |
| --- | --- |
| `test-generated-mipmaps` | DDS/KTX/KTX2, odd dimensions, one-pixel edges, base sample equality, linear-light alpha-aware reference, invalid input |
| `test-raster-sample-layouts` | RGB555 and BGRA header/sample round trips through Magick; four exact PAM gray/gray-alpha 8/16-bit profiles and rejection cases |
| `test-texture-layouts` | Existing signed blocks and explicit cube/mip layouts |
| `test-bc-data-textures` | Existing BC4/BC5 stills and arrays |
| `test-ktx2-block-layout` | Existing block descriptors and boundaries |
| `test-still-variants` | Existing bitmap, icon and texture profiles |
| `test-texture-collection` | Existing 72 staged-PNG layout combinations |

Temporary abort-only link stubs for uninvoked ASTC, HEIF and OpenEXR
functions were used during standalone linkage; no stubs are shipped. The
collection test links the actual normalized PNG staging decoder and actual
BC encoders. No complete build is implied by these standalone tests.

Python release tests: 68/68 passed. Declaration documentation: Vala 842/842,
Python 281/281, native headers 241/241, native definitions 627/627 (1,991
of 1,991). Python, XML/UI and shell syntax checks passed.

## Qualification not run

Full Meson configuration, Vala/GTK and complete worker compilation, installed
ABI/GIR, Debian packaging, formatter, and full security qualification remain
unrun. Local development headers and tools for Vala, GTK, Vips, ASTC and
OpenEXR are unavailable. The earlier Codex 47/47 result describes the input
baseline prior to the Priority 2 development passes; its binaries and logs
are historical, not qualification evidence for this source. New public
integration regressions have not been executed here.

## Remaining Priority 2 work

The new uncompressed automatic mip-chain, BMP layout, and grayscale PAM
profiles are implemented and focused-tested. Remaining implementation gaps
include higher-precision JPEG, additional JPEG 2000 precision/components,
TIFF sample layouts, BC6H/BC7, automatic compressed mip generation,
cube arrays, additional KTX2 supercompression combinations, Basis Universal,
HDR ASTC, OpenEXR channels/data windows/tiled authoring and additional
portable sample variants. These remain outside the implemented contract;
this report does not classify them as qualification-only gaps.
