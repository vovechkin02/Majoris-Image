# Fourth-cycle Priority 2: HDR renditions and source mastering retention

## Scope

Baseline: `Majoris-Image-2.0.1-Cycle4-Priority2-HDR-Interoperability`.
This continuation retains ImageKit's existing public API/ABI names, limits,
sandbox and worker protocol version. It extends private codec behavior and
negotiates APNG source-mastering support through a separate capability fact.
The existing source metadata adapter and sequence transaction remain the owners
of their respective operations; no additional pattern hierarchy is required.

## Implemented

- ISO 21496-1 rational metadata parsing supports forward and backward maps,
  unequal headroom intervals and base/alternate math-space selection. Signed
  weighting and unequal offsets follow the reference reconstruction equation.
- The JPEG XL reader supports structured SDR bases and PQ/HLG HDR bases,
  selecting the higher-headroom rendition and performing bounded structured
  BT.709, Rec.2020 and Display P3 linear RGB conversion as required. The existing
  forward authoring profile remains unchanged. Compressed alternate ICC
  profiles remain unsupported; invalid layouts fail rather than substituting SDR.
- Full gain-map builds require the actual libjxl bundle API link probe.
  Reduced development builds report availability honestly. The encoder catalog
  integration test now receives and checks the actual JPEG XL build flag and
  accepts the correct number of command-line arguments.
- Direct HDR APNG export accepts opt-in source mastering retention from native
  HDR APNG input. Individually staged frames must carry the same validated
  mastering payload. Bounded metadata inspection preserves the staging cursor;
  the final transaction verifies emitted HDR metadata and rejects conflicts or
  missing metadata. Old source content-light measurements are never copied.
  Explicit output measurements remain supported. Older workers fail preflight
  instead of silently discarding the requested retention.

## Verification performed

| Check | Result |
| --- | --- |
| Python release tests | 68/68 passed |
| Vala declaration documentation | 829/829 |
| Python declaration documentation | 281/281 |
| Native header documentation | 175/175 |
| Native implementation documentation | 477/477 |
| Python syntax | 29 files passed |
| XML/UI syntax | 4 files passed |
| Shell syntax | 2 files passed |
| HLG and gain-map reference suite | Passed with UBSan and warnings as errors |
| PQ/HLG APNG metadata and timing suite | Passed with UBSan and warnings as errors |
| HDR ICC matrix suite | Passed with UBSan and warnings as errors |
| JPEG XL box framing suite | Passed with UBSan and warnings as errors |
| Engineering standard v1.8 | Byte-identical to supplied document |
| Complete Meson/Vala/GTK/codec build | Not run |
| JPEG XL gain-map codec round trip | Not run |
| APNG host/worker integration test | Added, not run |
| ABI/GIR, installed packages, formatter qualification | Not run |

The standalone suites exercise actual C implementations, including malformed
metadata, bounded record reads, signed map weights, color-primary conversion,
source metadata retention and conflicting metadata rejection. They do not
establish integrated worker or codec correctness. The implementation environment
lacks the complete development toolchain and the installed libjxl 0.11.1 runtime
has no gain-map bundle API symbols. A compatible dependency and mandatory full
Debian build remain necessary. No new dependency package is shipped here.

## Remaining Priority 2 requirements

- Qualify JPEG XL gain-map encoding and decoding in the full native build,
  including independent forward/backward fixtures. Extend alternate ICC profile
  interoperability and further authoring profiles.
- Implement standardized PNG gain maps when an interoperable specification is
  available. Do not invent a private PNG chunk format.
- Complete arbitrary LUT-based HDR ICC interpretation. Existing matrix CICP
  and structured primary support is not a substitute for this.
- Expand source mastering retention to additional sequence containers where
  the container and codec contracts support it.

The current source is not a fully qualified production release. Priority 2 is
not marked complete while these requirements remain outstanding.

## Reference contracts

- ISO 21496-1 reference implementation in libavif:
  https://github.com/AOMediaCodec/libavif/blob/main/src/gainmap.c
- JPEG XL bundle API:
  https://github.com/libjxl/libjxl/blob/main/lib/include/jxl/gain_map.h
- PNG specifications: https://www.w3.org/TR/png/
- ICC specifications: https://www.color.org/v4spec/
