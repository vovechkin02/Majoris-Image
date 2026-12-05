# Cycle 3, Priority 5 — Independent image collections and multipart encoding

Input: `Majoris-Image-2.0.1-Cycle3-Priority4-Animation-Codec-Completion(2).zip`.
Engineering Standards v1.8 remains byte-identical to the provided standard.
The existing `encode_multipage()` API, TIFF output, still formats and timed
sequence contracts are retained. The new protocol 9 collection operation
selects independent image containers; version 7 remains the timed sequence
and TIFF operation. Source protection, cancellation, bounded staging and safe
publication are unchanged. No new external dependencies or ABI baseline
changes are introduced. See `docs/image-collections.md` for the exact supported
profiles and restrictions.

## Verification performed

| Check | Result |
| --- | --- |
| C11/gnu11 compilation of production collection writer, HEIF item adapter, texture adapter and shared sequence writer | Passed, `-Wall -Wextra -Werror` |
| Standalone collection and regression assertions | 97 passed |
| Existing Python release tests | 68/68 passed |
| Python/XML/UI/shell syntax | 29 / 4 / 2 files passed |
| Declaration documentation | Vala 743/743, Python 280/280, native headers 116/116, native definitions 321/321 |
| HEIF and AVIF item encoder runtime tests | Not run: libheif 1.19.8 has decoder plugins but no HEVC/AV1 encoder plugins in this environment |
| OpenEXR multipart C++ compilation and round trips | Not run: development headers absent |
| Complete Meson/Vala/GTK build, integrated native tests, installed API/ABI/GIR qualification | Not run: target toolchain and development dependencies unavailable |

Standalone checks used the actual C production collection and texture adapters
linked to libpng, zlib, libtiff, libheif and libavif. EXR and ASTC functions were
isolated by test-only linker stubs and never exercised. Three independently
created PNG payloads were assembled into actual ICO, ICNS, DDS, KTX and KTX2
files. Pillow independently read each ICO and ICNS entry with exact RGBA
values; the native texture page reader recovered exact RGBA for all three
layers. Independent parsing checked DDS DX10 array fields and KTX/KTX2 level
and layer lengths. Tests exercised truncated/trailing staging, nonzero delays
and loops, duplicate icon sizes, mismatched array geometry, truncated/trailing
texture bytes, out-of-range layer selection, failed-output cleanup, and
single-level KTX/KTX2 read/write compatibility. All 97 assertions passed.
These are native subset checks, not 97 registered Meson tests. The local
libheif codec availability check correctly reported both item encoders missing.
The full HEIF reader changes and Vala routing are not covered by the standalone
native harness.

The existing imaging, Core API, encoder catalog and worker protocol executables
are extended with collection-specific cases. No new test executable, Meson
test registration, or benchmark is added. The imaging executable adds one
focused collection case. Tests for HEIF SDR, AVIF PQ, EXR, texture page
selection and new protocol 9 must run on the target Debian build.

## Outstanding qualification and limitations

The new modes are bounded and do not claim arbitrary variants. ICO/ICNS
requires distinct sizes and modern PNG-backed entries. HEIF/AVIF uses normalized
NCLX SDR or direct PQ/HLG, quality-controlled still items, and no gain-map item
assembly. OpenEXR requires equal display/data windows and normalized RGB(A)
scanline parts. DDS/KTX/KTX2 supports uncompressed equal-size 2D RGBA8 arrays,
not mipmaps, compressed textures, cubemaps or texture authoring. Per-page
metadata and independent per-page export options remain separate work. No
video encoding or playback is introduced. Full native qualification remains
an outstanding release gate, including the earlier mandatory codec closures.
