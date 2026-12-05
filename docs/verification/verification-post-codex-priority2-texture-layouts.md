# Priority 2 continuation: signed blocks and texture layouts

## Scope and contracts

This revision extends the BC45/TIFF source baseline without removing existing
features, ABI entries, verification history or runtime restrictions. Existing
worker protocol numbers and default compression modes are unchanged.

- DDS DX10, KTX 1 and KTX2 now support explicit signed normalized BC4/BC5
  stills and equal-sized arrays. A normalized visual sample of 0 maps to -1,
  and 255 maps to +1; omitted channels are zero and alpha must be opaque.
  This is not an arbitrary raw GPU-data transport. Block compression is lossy.
- Bounded canonical uncompressed RGBA8 and BC1–BC5 cube and mip layouts
  have native reader paths. Page order is level, layer, then face. Supported
  cube faces are square; the reader rejects incompatible descriptors,
  unsupported supercompression/layout combinations, and truncated payloads.
- Collection-only `cubemap` and `mip-chain` export selectors write
  uncompressed RGBA8. Cubes contain six explicitly ordered faces; mip chains
  use supplied levels of the exact halved dimensions. There is no automatic
  mip generation. The layout is written from bounded, sequential PNG staging
  records and checked by reopening each selected surface.
- The existing worker catalog negotiates signed BC modes and texture layouts
  independently. Older workers cannot silently accept these new modes.

The existing native texture codec and collection assembler are the appropriate
implementation boundaries. No separate design-pattern hierarchy is warranted.
New source declarations have declaration-level documentation. The standards
and expected public ABI symbol lists remain byte-for-byte unchanged.

Format references:

- https://registry.khronos.org/DataFormat/specs/1.4/dataformat.1.4.html
- https://registry.khronos.org/KTX/specs/1.0/ktxspec.v1.html
- https://registry.khronos.org/KTX/specs/2.0/ktxspec.v2.html

## Verification of this revision

| Check | Result |
| --- | --- |
| New signed BC4/BC5 native still and array tests | Passed, six container/profile combinations |
| New RGBA8 cube/mip native round trips | Passed, six container/layout combinations |
| Production collection assembly with actual staged PNG inputs | Passed, six combinations, geometry rejection and cleanup |
| Existing BC4/BC5 unsigned native tests | Passed |
| Existing KTX2 BC1–BC3 independent block framing tests | Passed |
| Python release suite | 68/68 passed |
| Declaration documentation checker | Vala 839/839, Python 281/281, native headers 232/232, native definitions 611/611 |
| Python, XML/UI and shell syntax | Passed |
| Engineering standards and ABI baseline byte comparison | Passed |
| Full Meson/Vala/GTK build and integrated worker tests | Not run |
| GDK floating-point texture test | Not run; generated header/toolchain unavailable |
| Debian build, installed ABI/GIR and consumer checks | Not run |

The four executed standalone native test programs used GCC with warnings as
errors and UndefinedBehaviorSanitizer. The collection program links the actual
production staging parser, PNG reader, collection writer and texture codec.
Temporary abort-only link stubs were needed for unrelated uninvoked Magick,
ASTC, HEIF and EXR routines; they are not part of the source archive. The
compressed cube/mip reader paths were not independently round-trip qualified;
only uncompressed layouts and single-level BC block cases were exercised.
The new public Vala catalog and still integration cases are registered but
not run. Meson, Vala, GTK and other complete native development dependencies
are absent in this environment. Existing Codex package and test artifacts
belong to earlier revisions and do not qualify this source.

## Outstanding Priority 2 work

Priority 2 is **not complete**. Remaining implementation and qualification
requirements include:

- Higher-precision JPEG (local JPEG headers expose only 8-bit samples),
  JPEG 2000 precision/component variants, TIFF sample layouts, specialized
  bitmap layouts, and legacy indexed ICNS representations.
- BC6H and BC7, additional GPU block types, compressed cube/mip authoring,
  combined cube/mip authoring, automatic mip generation, legacy DDS layout
  variants and KTX2 Basis Universal and other compression combinations.
- HDR ASTC and other HDR texture representations, with explicit color semantics.
- Additional OpenEXR channel/window layouts and tiled authoring; portable
  image precision and sample-layout extensions.
- Complete integration, external fixture interoperability, formatter, installed
  ABI/GIR and Debian package qualification for all cumulative Priority 2 work.

Existing features are not removed or classified as qualified merely because
their source exists. The original Priority 2 scope remains unchanged.
