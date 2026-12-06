# Post-Codex Priority 2 — parity closure

## Implementation

Input: the Advanced Profiles archive, Majoris-Image 2.0.1.

- Named FLOAT OpenEXR channel authoring: independent neutral grayscale pages
  are normalized and staged through the existing worker, then assembled into
  one scanline part. The native writer validates distinct names, channel tuple,
  exact common geometry, sample precision, finite samples, alpha range, input
  completeness and aggregate limits. It retains only one scanline per plane
  and verifies the resulting channel directory. Existing source-channel
  preservation still retains the original native channel types and windows.
- Linear BC7 storage: explicit DDS DXGI, KTX1 GL and KTX2 Vulkan/DFD formats,
  linear color conversion and unchanged alpha. The selector composes with the
  existing advanced collection and mipmap paths, including KTX2 Zstandard.
- BC7 balanced search: add mode 4 rotations and index-selection variants to
  the existing modes 5 and 6. Select the candidate with the lowest decoded
  sample squared error. Earlier fixed-mode selectors remain unchanged.
- External advanced texture input: horizontal orientation, swizzles, explicit
  opaque/premultiplied alpha declarations, and supported zero mip-count KTX2
  input. Normalize alpha association in linear light. Retain strict geometry,
  bounds, descriptor and sample validation; reject unsupported combinations.
- Additive worker capability and catalog reporting for new selectors.
  Existing tests are extended without changing public API signatures, ABI
  baselines, protocol numbers, required dependencies or sandbox policy.

## Verification on the current source

| Check | Result |
| --- | --- |
| Advanced texture native suite, warnings as errors and UBSan | Passed |
| Existing 4,608-block BPTC reference corpus | Passed |
| Existing 63,488 finite half-float round trips | Passed |
| Existing explicit advanced collections and supercompression | Passed |
| Linear BC7 across DDS/KTX/KTX2, generated mipmaps and mipmapped cube arrays | Passed |
| Mode-4 encoder selection | Passed |
| KTX1 horizontal orientation and swizzle, invalid mapping | Passed |
| DDS/KTX2 premultiplied alpha and KTX2 zero mip-count fixtures | Passed |
| Python release tests | 68/68 passed |
| Declaration documentation | 2,210/2,210 documented |
| Complete Meson/Vala/GTK build and worker tests | Not run |
| New OpenEXR library-backed named-plane tests | Not run |
| Installed ABI/GIR, Debian packaging and consumers | Not run |

The advanced native suite uses the production texture and collection code.
Temporary abort-only link stubs for unrelated uninvoked routines were needed
for standalone linking; no stubs are shipped. The prior qualification logs
and binary packages are historical evidence, not evidence for this revision.
The new EXR and public integration cases are registered in existing targets.
Codex must run the complete configured suite using the actual required
libraries, including astcenc, OpenEXR, TurboJPEG and libktx, and repair any
confirmed integration defects. Local dependency availability did not determine
the scope of the implementation.

## Completion boundary

The defined practical still-image parity groups have implementation paths.
This is not a claim that every optional representation of every container is
supported or that this revision is release-qualified. Named new EXR channels
use normalized FLOAT planes; original native channel types, overscan and
windows can be preserved through source-part copying, but arbitrary new typed
UINT/HALF planes and deep-image authoring are outside this path. Raw ASTC
cannot identify an unsignaled linear LDR transfer interpretation; explicit
KTX/KTX2 profiles provide that representation. Valid BC6H/BC7 encoding does
not require exhaustive encoder mode search. Further quality optimization and
noncanonical container interoperability remain possible, with external fixtures
needed to verify any new claims. No unsupported profiles are relabeled as
supported. Full Priority 2 completion requires current-source integration and
release qualification.

## Packaging and standards checks

485 original files retained; 20 modified and 2 added.
Syntax checks: 4 XML/UI files, 29 Python files, 2 shell files passed.
The standards document, ABI baselines, historical reports and dependency
packages are unchanged. All original ZIP mode attributes are retained.
