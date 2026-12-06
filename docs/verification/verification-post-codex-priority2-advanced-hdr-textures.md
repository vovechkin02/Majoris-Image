# Post-Codex Priority 2: advanced HDR textures

Input: `Majoris-Image(20261205-100417).zip`. The user's successful Codex build
is accepted as the baseline. This revision extends its texture adapters rather
than repeating compilation-only work. The public ABI baselines, protocol
version, defaults, and sandbox constraints are retained.

## Implementation

- DDS DX10, KTX 1, and KTX2: explicit linear RGBA16F and RGBA32F still encoding
  and decoding. Float16 uses IEEE binary16 round-to-nearest-even conversion;
  nonfinite samples, overflow and invalid straight alpha fail explicitly.
  Canonical level/layer/face selection is bounded; advanced writers emit one
  surface. The still writer limits input to 8 Mi pixels.
- Valid, restricted BPTC encoding and decoding: unsigned and signed BC6H mode
  11 and sRGB BC7 mode 6 in all three containers. BC6H is opaque. BC7 preserves
  continuous alpha approximately. Other modes are explicitly rejected rather
  than interpreted as an unsupported block layout. This is not full BPTC parity.
- Explicit HDR ASTC in KTX2: all 14 standardized 2D footprints, SFLOAT Vulkan
  format identifiers, F32 transport and the existing required astcenc library.
  Raw ASTC retains its previous LDR behavior. The HDR ASTC paths are implemented
  in source but not locally compiled or exercised with astcenc.
- The private native adapter, public selector validation and installed worker
  catalog support these modes without changing existing public symbols. Older
  workers do not advertise the new profiles. The release qualification test
  inventory requires the two new targets and the previous 12 parity targets.
- Restore executable permissions on `debian/rules` and
  `tests/release/installed_consumers.py`, as required by the original qualified
  source TAR; the supplied ZIP had stripped these permissions.

## Executed checks

| Check | Result |
| --- | --- |
| Native advanced texture suite | Passed, all 15 container/profile combinations, malformed payloads, 12 independently staged array/mip page selections |
| IEEE binary16 conversion | All 63,488 finite representations passed round trip, with rounding and invalid-value cases |
| Independent Pillow DDS decoder | BC7 matched exactly; signed/unsigned BC6H clamped 8-bit display comparisons within one sample |
| Python release tests | 68/68 passed |
| Declaration documentation | 849 Vala, 281 Python, 263 native header and 691 implementation declarations documented (2,084 total) |
| HDR ASTC native test C source | Compiled as an object only |
| HDR ASTC library and C++ integration | Not run; development headers/library unavailable |
| Full Meson/Vala/GTK and worker integration | Not run on this revision |
| Installed ABI/GIR, Debian package and consumer qualification | Not run on this revision |

The standalone C suite compiled with warnings as errors and UBSan. The local
link used temporary abort-only stubs for the two uninvoked HDR ASTC functions;
these are not shipped. Pillow verifies interoperability of the emitted BPTC
blocks in its 8-bit display decode, not the full HDR precision. Native tests
exercise signed values and extended-range values separately. The independent
array/mip fixtures exercise float data; the new cube read path and arbitrary
external container variants are not independently qualified. The full required
astcenc integration target and new public worker regressions are registered,
but not executed here. No fresh full-build claim is made for these changes.

## Outstanding Priority 2 requirements

Full all-mode BC6H/BC7 decoding, advanced floating-point and block collection
encoding, HDR ASTC qualification, raw ASTC explicit HDR representation policy,
Basis Universal, additional texture layout and supercompression combinations,
OpenEXR authoring parity, higher-precision JPEG and further JPEG 2000 profiles,
PQ/HLG TIFF explicit layouts, remaining portable and icon collection variants,
and complete updated integration qualification remain outstanding. The existing
mandatory ASTC dependency is retained; attempts to obtain missing dependencies
from upstream failed. No missing functionality is marked complete to reduce
iteration count.

## Format references

- https://learn.microsoft.com/en-us/windows/win32/direct3d11/bc6h-format
- https://learn.microsoft.com/en-us/windows/win32/direct3d11/bc7-format
- https://github.khronos.org/KTX-Specification/ktxspec.v2.html
- https://registry.khronos.org/DataFormat/specs/1.4/dataformat.1.4.inline.html
- https://github.com/ARM-software/astc-encoder

## Archive verification

All 466 original files retained. 17 content files modified, five files added, none removed. Two executable permissions restored. Python/XML/UI/shell syntax passed. Standards v1.8 and both ABI baselines match the input byte for byte. Historical verification artifacts remain unchanged.
