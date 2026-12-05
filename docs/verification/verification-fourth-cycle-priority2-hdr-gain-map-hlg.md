# Fourth-cycle priority 2: HDR gain-map and HLG continuation

Baseline: `Majoris-Image-2.0.1-Cycle4-Priority2-HDR-Continuation(1).zip`.
Engineering standard: Majoris v1.8. Version and public compatibility names remain unchanged.

## Implemented source paths

- A bounded ISO 21496-1 version-zero forward SDR-base rational metadata parser,
  serializer, and log-domain gain-map reconstruction routine. Supports one or
  three components, shared or separate denominators, validated gamma and offsets,
  and intermediate display headroom. Rejects unsupported directions/math spaces.
- A JPEG XL `jhgm` reader and writer using the libjxl gain-map bundle API. The
  writer creates a 16-bit sRGB SDR base and a 16-bit monochrome gain codestream;
  the reader reconstructs linear HDR with straight alpha and supported original
  RGB primaries. Bounds: 16 Mi pixels per raster, 32,768-pixel edge, 256 MiB
  compressed file/bundle; malformed, duplicate, unsupported compressed boxes and
  unsupported profiles fail explicitly. Encoded output is reopened in the worker
  before publication. The actual codec round trip is not qualified here.
- The worker and catalog distinguish JXL linear, direct PQ/HLG and gain-map
  representations. A real compile/link probe controls bundle API availability;
  no alternate format or proprietary PNG encoding is substituted.
- Additive HLG still source controls in render recipe version 4 and worker
  request version 12, with explicit peak luminance (100–10000 nits) and system
  gamma (1–2). Legacy behavior remains 1000 nits and gamma 1.2. The source
  override is separate from the output HLG cap and requires original samples.
- Shared ICC CICP recognition for supported RGB PQ/HLG profiles in TIFF, PNG
  without an authoritative cICP chunk, and original-profile integer JXL. This
  is not a general HDR ICC LUT interpreter.

## Architecture and compatibility

The ISO math module is a pure bounded numerical component; the native JXL
adapter owns container parsing, sample conversion and libjxl resource lifetimes.
The existing format contract selects representations outside the pixel loop;
no new speculative GoF hierarchy is required. Core preserves the existing
worker capability envelope and uses additive availability facts. New render
properties are additive, with new request/recipe versions preventing old workers
from silently dropping nondefault HLG settings. All existing sandbox controls
and publication policies are retained. The HLG setting is intentionally
restricted to original single-image native decoding/export; sequence and staged
pixel paths are rejected. Gain-map metadata is not copied into edited outputs.

## Verification performed in this environment

| Check | Result |
| --- | --- |
| Python release policy tests | 68/68 passed |
| Standalone HLG and ISO gain-map reference groups | 3/3 passed |
| Standalone native reference compilation | C11, `-Wall -Wextra -Werror -pedantic`, UBSan passed |
| Production declaration documentation scanner | 829 Vala, 281 Python, 166 native header, 460 native definition declarations passed |
| Python syntax | 29 files passed |
| XML and UI syntax | 4 files passed |
| Shell syntax | passed |
| Engineering standards | byte-identical to supplied v1.8 |
| Native JXL gain-map, ICC, worker and recipe integration tests | not run |
| Full Meson/Vala/GTK/native build | not run |
| Installed ABI/GIR and independent codec interoperability | not run |

The available libjxl 0.11.1 runtime and companion libraries do not expose
`JxlGainMapGetBundleSize`, `JxlGainMapReadBundle`, or `JxlGainMapWriteBundle`.
The container also lacks the full native development toolchain. The native
positive round-trip test, malformed-box test, recipe/worker protocol tests and
catalog checks are included in Meson for a matched build. Their presence is
not a claim that they passed. A suitable libjxl development/runtime backport
and positive interoperability tests remain release gates.

## Remaining priority 2 work

- Qualify JXL gain maps with an actual bundle-capable libjxl and independent
  files; extend the bounded profile to alternate ICC, backward maps, compressed
  boxes and other valid profiles as needed. Do not claim universal gain maps.
- Interoperable PNG gain maps once the applicable standardized representation
  can be implemented and qualified. No proprietary private representation added.
- Arbitrary HDR ICC color transforms and verified source-color attestation.
- Mastering metadata preservation across additional containers and sequences;
  do not synthesize mastering metadata or copy stale content-light measurements.
- Full Debian release and ISO qualification of all existing HDR paths.

References: ISO 21496-1 (https://www.iso.org/standard/86775.html) and libjxl
metadata API (https://libjxl.readthedocs.io/en/stable/api_metadata.html).
