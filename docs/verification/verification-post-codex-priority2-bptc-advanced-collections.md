# Post-Codex Priority 2: full BPTC decoding and advanced collections

## Implementation scope

Input: Majoris-Image 2.0.1, Post-Codex Priority 2 Advanced HDR Textures.
The existing public ABI and export defaults are unchanged.

- Native BC6H decoding supports all 14 standardized modes in both unsigned
  and signed HDR profiles. Native sRGB BC7 decoding supports all eight modes,
  including partitions, anchors, endpoint precision, P-bits, separate index
  streams and channel rotation. Reserved block codes are rejected. Encoders
  retain the existing valid BC6H mode 11 and BC7 mode 6 strategies; no claim
  is made about compression optimization across all modes.
- DDS DX10, KTX and KTX2 advanced still profiles can be assembled into
  2D arrays, cubemaps, mip chains, cube mip chains, cube arrays, mip arrays,
  and mipmapped cube arrays. The assembler validates each staged surface
  and copies the exact encoded payload; it does not re-encode compressed
  blocks. Mip arrays require full chains down to 1 x 1, with level/layer/face
  selection order and unchanged geometry for explicit mip input.
- RGBA16F, RGBA32F, signed and unsigned BC6H and sRGB BC7 are implemented
  in the tested collection path. KTX2 HDR ASTC profiles are also connected
  to the collection writer, but the existing astcenc-dependent implementation
  remains unqualified in this environment.
- Added negotiated `bptc-all-mode-decode` and `advanced-texture-collections`
  capabilities, public export selection, and integration regression cases.
  Older workers retain their narrower advertised decode scope.
- Existing bounded staging, sandbox, metadata and alpha policies remain.
  No new public ABI entries or worker protocol versions are introduced.

## Verification performed

| Check | Result |
| --- | --- |
| Native advanced texture test executable | Passed with warnings as errors and UBSan |
| Finite binary16 round trips | 63,488 passed |
| Existing still profiles | 15/15 passed |
| Independent Mesa software OpenGL BPTC comparison | 5,056 blocks, exact decoded sample agreement |
| Checked-in independent reference regression corpus | 4,608 blocks across 36 mode/sign profiles passed |
| Advanced collection geometry/profile matrix | 105/105 passed (5 profiles x 3 containers x 7 layouts) |
| Invalid collection geometry, page selection and lossless rejection | Passed |
| Python release tests | 68/68 passed |
| Declaration documentation | Vala 851/851; Python 281/281; native headers 265/265; native definitions 703/703 (2,100 total) |
| Python, XML/UI and shell syntax | Passed |
| Full Meson/Vala/GTK and worker integration | Not run |
| HDR ASTC actual-library qualification | Not run |
| Installed ABI/GIR and Debian packaging | Not run |

The independent decoder used Mesa 25.0.7 llvmpipe via surfaceless EGL/OpenGL.
BC6H results matched float32 samples exactly. BC7 results matched decoded
8-bit samples exactly after applying the corresponding normalized readback.
The committed reference checksums are independent of the implementation under
test and require no Mesa runtime during normal unit testing. The collection
matrix uses real native texture writes and reads and the actual IAS1 staging
parser. Standalone linkage uses abort-only stubs for uninvoked HDR ASTC
routines; no stubs are shipped. The Vala integration tests are registered
but not locally executed. The existing qualified baseline does not establish
qualification of the newly modified source.

## Remaining Priority 2 requirements

Full Priority 2 closure is not achieved. The BPTC decoder no longer has a
single-block-mode restriction, and advanced explicit collection encoding is
implemented. Remaining texture work includes automatic advanced mip generation,
additional linear/unorm and external container profiles, advanced
supercompression and Basis Universal, HDR ASTC library qualification and
raw ASTC profile signaling, and broader interoperability fixtures. Mipmapped
cube-array encoding is implemented for advanced profiles, not all legacy
BC1–BC5 and RGBA8 selectors. Other outstanding still-image parity groups
include high-precision JPEG, signed/subsampled JPEG 2000, explicit PQ/HLG TIFF
layouts, OpenEXR tiled/channel/data-window authoring, and remaining portable
and icon collection representations. Complete current worker integration and
packaging qualification remain necessary. The local environment lacks the
complete development toolchain and upstream dependency access was unavailable.

## Specification source

- Khronos `EXT_texture_compression_bptc` layout and numeric tables:
  https://registry.khronos.org/OpenGL/extensions/EXT/EXT_texture_compression_bptc.txt
