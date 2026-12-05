# Independent image collection encoding

Cycle 3, Priority 5 extends `EncoderRegistry.encode_multipage()` without changing
its signature. It accepts a consecutive selection of two or more pages or
composited frames. Collections preserve selection order but do not carry
animation timing or repetition. They are still-image containers, not videos.
Cycle 4, Priority 2 extends the TIFF mode with transfer-coded HDR pages.

| Container | Normalized output | Geometry | Maximum images |
| --- | --- | --- | --- |
| TIFF | 8/16-bit SDR, 32-bit linear HDR, or 16-bit PQ/HLG | Independent page sizes | 1024 |
| ICO | 8-bit SDR, PNG-backed entries | Distinct sizes up to 256 × 256 | 128 |
| ICNS | 8-bit SDR, PNG-backed entries | Distinct square sizes 16/32/64/128/256/512/1024 | 7 |
| HEIF | 8/10/12-bit SDR; 10/12-bit PQ/HLG | Independent item sizes | 128 |
| AVIF | 8/10/12-bit SDR; 10/12-bit PQ/HLG | Independent item sizes | 128 |
| OpenEXR | 16-bit half or 32-bit float linear HDR | Equal display windows | 128 |
| DDS | DX10 RGBA8 sRGB 2D array, straight alpha | Equal layer sizes | 128 |
| KTX/KTX2 | RGBA8 sRGB 2D array, straight alpha | Equal layer sizes | 128 |

Set `metadata="remove-all"`. The same settings and rendering recipe apply to
every selected image, including resize, alpha policy, range conversion and
color output. There is no new per-page metadata or options API. Duplicate
icon sizes are rejected instead of silently selecting one. HEIF/AVIF items
use quality-controlled encoding; gain maps and explicit lossless item encoding
are not part of the new collection profile. Direct HDR requires explicit
`hdr_representation="pq"` or `"hlg"`, with the existing normalized transfer
policy. TIFF accepts explicit direct-HDR reference white, peak cap and gamut policies.
Direct HEIF/AVIF collections also accept extended HDR gamut policies and
explicit static mastering/content-light metadata for every item. With
`retain_hdr_mastering=true`, the source must be a native HDR APNG or native
HDR HEIF/AVIF collection; the selected source mastering payload is retained
per item. Content-light data is omitted unless explicitly supplied by the
caller for the new output. The native writer checks every staged PNG's exact
metadata, attaches it to the encoded item, and verifies the actual reopened
item. Missing or invalid metadata fails the whole transaction. Other
collection formats do not accept extended gamut policies or static HDR metadata.
OpenEXR uses `dynamic_range="hdr"`, linear-sRGB and
half/float output. The source's independent views are converted to named
RGB(A) scanline parts (`Page 1`, `Page 2`, etc.), not preserved as arbitrary
layer/channel/deep data. OpenEXR requires a common display window by format
specification; this adapter requires equal data windows as well rather than
silently padding or changing dimensions. Use explicit equal resizing if needed.
DDS/KTX/KTX2 arrays have one mip level, one face and no compression. Cubemaps,
mipmap generation, compressed GPU texture variants and texture authoring are
not implemented in this pass.

Example (equal-sized pages into a texture array):

```vala
var options = new ImageKit.ExportOptions ();
options.format = "ktx2";
options.dynamic_range = "sdr";
options.bit_depth = 8;
options.metadata = "remove-all";
options.profile = "srgb";
options.width = 256;
options.height = 256;
options.maintain_aspect = false;
yield encoder.encode_multipage (document, destination, 0, 2, options);
```

`installed_encoders()` reports `multipage.available`, `sdr-available`,
`hdr-available`, `max-pages`, `variable-page-size` and `incremental-output`.
Legacy TIFF modes remain compatible with previous workers. Direct HDR TIFF
requires the `extended-sequence-hdr` worker fact and `multipage.direct-hdr-available`.
Each staged HDR directory must carry matching full-range Rec.2020 CICP, and
reopening verifies the per-directory ICC checksum as well as geometry and depth. The new modes are
required baseline collection modes and use protocol 9 for legacy policies.
Extended HEIF/AVIF collection policies use version 13 and require
`heif-collection-static-hdr`; the per-format `multipage` facts expose
`static-hdr-metadata`, `source-mastering-retention` and `extended-hdr-policies`.
The IAS1 input is
bounded and has zero delay for every record and zero loop count. Each image
is staged by the existing source-pinned worker; collection assembly runs
inside the same sandbox and publishes only a verified complete output.
The native writer validates stage framing, sample precision, aggregate geometry
and container-specific constraints. It streams icons and textures, reopens
texture layers, and checks icon directory framing. HEIF/AVIF verifies
independent item count, dimensions, color, depth, alpha presence and
successful decoding; the selected supported NCLX SDR/PQ/HLG item is decoded
natively with primary-first ordering. Other external item profiles retain
existing managed paths, and mixed HDR/SDR source classification remains
subject to the common export policy. EXR copies compressed scanlines and
reopens the multipart directory for structural verification. New texture
arrays expose each layer as a page, preserving the existing KTX still paths
and other DDS decode routes. Staged frames and temporary files are cleaned up
on failure; Core retains original source validation and destination protection.

## Bounds and qualification

New collection modes use at most 128 images (ICNS: 7), 32 Mi pixels per image
and aggregate, 16,383 pixels per edge, 32 MiB per staged record, 128 MiB total
encoded stage and 256 MiB output (icons: 64 MiB). The texture array pixel
payload is bounded to 128 MiB. TIFF retains its existing incremental bounds.
These are safety/qualification limits rather than intrinsic format limits.
The adapters do not add codec dependencies; the required HEIF/AVIF encoder and
decoder plugins and OpenEXR development library are already in the full build
contract. HEIF/AVIF writer code compiles against the local libheif 1.19.8 item
API; actual encoding requires missing local plugins. The OpenEXR multipart
source is not compiled in this environment because development headers are
absent. No full native Vala/Meson/GTK build or integrated collection tests have
been run locally. See the verification report for completed checks.

Format references: [KTX 1](https://registry.khronos.org/KTX/specs/1.0/ktxspec.v1.html),
[KTX 2](https://registry.khronos.org/KTX/specs/2.0/ktxspec.v2.html),
[OpenEXR file layout](https://openexr.com/en/latest/OpenEXRFileLayout.html).
