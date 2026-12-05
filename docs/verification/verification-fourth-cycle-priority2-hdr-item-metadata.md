# Fourth-cycle Priority 2: HDR independent item metadata

## Implementation

Baseline: `Majoris-Image-2.0.1-Cycle4-Priority2-Alternate-ICC`.
Direct PQ/HLG HEIF/AVIF collection exports now accept explicit HDR mastering
and content-light fields and extended gamut/peak policies. Each normalized
PNG staging record carries the requested metadata. The assembler verifies
presence, exact payloads, transfer signaling, and valid mastering/light
ranges, attaches static metadata to the corresponding image item, and checks
it on the reopened output. The existing protected publication contract
prevents partial destination updates on failure. Legacy collections continue
to omit static HDR metadata.

Native HDR APNG and native HDR HEIF/AVIF items can supply source mastering
metadata to independent HDR collections. Native HDR HEIF/AVIF page exports
can also retain selected-item mastering when writing a direct HDR still.
The common primary-first item selection helper is shared by pixel decoding
and metadata reading, with a 128-item limit and no primary fallback for a
missing index. Source content-light fields are not retained automatically.
The caller can instead supply new content-light values applying to every
output item. Explicit metadata is checked byte-for-byte after staging and
again after encoding; missing or invalid metadata fails the transaction.

Protocol 13 is required for newly accepted extended HDR collection policies.
The capability `heif-collection-static-hdr` and per-format multipage flags
prevent silent downgrade to older workers. The existing public Vala API and
legacy wire versions are preserved; native private adapter entry points are
additive. No sandbox or image/resource bound was relaxed. Existing codec
adapters retain their separation of policy, staging, encoding and publication.
No new pattern hierarchy was introduced. The caller's explicit light levels
are assumed valid for each output item; the worker does not measure them.

## Verification performed

| Check | Result |
| --- | --- |
| Python release tests | 68/68 passed |
| Vala declaration documentation | 830/830 |
| Python declaration documentation | 281/281 |
| Native header documentation | 186/186 |
| Native implementation documentation | 492/492 |
| HEIF metadata unit suite | Passed; UBSan and warnings as errors |
| HDR transfer and gain-map reference suite | Passed; UBSan and warnings as errors |
| HDR ICC matrix suite | Passed; UBSan and warnings as errors |
| ICC allocation-budget suite | Passed; UBSan and warnings as errors |
| JPEG XL box framing suite | Passed; UBSan and warnings as errors |
| APNG metadata/timing suite | Passed; UBSan and warnings as errors, unused sections discarded |
| HEIF collection and common collection writer translation units | Compiled with warnings as errors |
| Python, XML/UI, shell syntax | Passed (29 Python, 4 XML/UI, 2 shell files) |
| Engineering standards v1.8 | Byte-identical to supplied document |
| Full worker/Vala/GTK build and ABI/GIR checks | Not run |
| Codec-level HEIF/AVIF item round trips and security protocol integration | Added/extended, not run |
| Full JPEG XL codec qualification and formatter qualification | Not run |

The local libheif 1.19.8 has neither an HEVC nor an AV1 encoder. The native
unit suite exercises attachment, exact metadata conversion, explicit/retained
item policy matching (including stale and missing data), and invalid item
indexes. It cannot establish encoded item round-trip correctness. The full
integration tests now cover APNG-to-HEIF/AVIF retention, explicit AVIF item
metadata and collection re-export; worker protocol tests cover downgrade
rejection and missing retention flags. Full toolchain qualification remains
necessary. Native `hdr-codecs.c` and `profiles.c` require absent development
headers and were not compiled in this environment.

## Remaining Priority 2 requirements

- JPEG XL gain-map bundle and compressed ICC API qualification against
  compatible development/runtime packages, independently authored fixtures,
  and additional gain-map authoring profiles. The local libjxl 0.11.1 does not
  export the required bundle or compressed ICC functions. No backport is
  supplied by this archive.
- Arbitrary HDR LUT and iccMAX color transforms, including absolute luminance
  and profile-connection-space semantics. Existing matrix-profile behavior
  is preserved; no fallback LUT is silently treated as an HDR transform.
- Standardized PNG gain maps: the current fourth-edition editor's draft has
  no gain-map definition and issue 380 is open and labels its proposal
  outdated. No nonstandard chunks are introduced.
- Static metadata for additional timed sequence containers and generalized
  per-frame metadata remain unimplemented. This pass is specific to independent
  HEIF/AVIF items and their supported source mastering paths.

Priority 2 is not fully complete. This is development source, not a qualified
production release.

References: https://w3c.github.io/png/ ; https://github.com/w3c/png/issues/380 ;
https://www.color.org/specifications/ .
