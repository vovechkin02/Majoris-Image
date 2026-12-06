# Format-aware metadata and ICC preservation

Cycle 3, Priority 7 extends the existing encoder Facade and its isolated
worker. All exports retain the existing source pin, cancellation, private
staging and atomic publication. The new source metadata policies are explicit;
no image-sidecar or video metadata authoring is introduced.

## Native ICC and fallback color

For native SDR RGB output, `profile="source"` re-encodes working-linear pixels
through the original usable RGB output ICC profile when one exists. The
original bytes are written into the destination rather than a reserialized
profile. The worker reopens the file and compares the exact profile bytes.
Unsupported or malformed RGB profiles, non-RGB output profiles and lost profile
bytes fail; fixed-sRGB encoders retain their documented fixed-profile contract.
ICC blobs are bounded to 4 MiB. A source with authoritative CICP signaling is
not relabeled with a conflicting ICC blob. HDR-to-SDR and explicit named-profile
conversion retain the existing output-color policies. Untagged input does not
acquire a claim of an original ICC profile: it uses the documented sRGB default.

Glycin 1 does not attest its ICC-converted output color state. Tagged or
unverified-transfer fallback exports are still rejected, including at the
worker's staged-export boundary; attaching an original ICC to unknown converted
pixels would be incorrect. Untagged and explicitly supported sRGB/QOI fallback
contracts remain. Native RGB ICC preservation has source implementation and
expanded tests, but the full LittleCMS/libvips/worker build was not available
for runtime verification in this implementation environment.

## Descriptive and privacy metadata

Native explicit `remove-gps` and `remove-identifying` still exports use the
same bounded source tag adapter as fallback export, with supported SDR JPEG,
PNG, TIFF and WebP destinations. The original metadata is read before writing
and the fresh encoded image receives only approved tags. Structural fields,
old orientation/dimensions, thumbnails and offsets are not copied. Read-back
compares retained values, rejects unexpected nonstructural EXIF/IPTC/XMP tags
for privacy policies, and checks geometry, sample layout, orientation and ICC
identity. `remove-identifying` retains only allowlisted capture settings;
`remove-gps` drops structured GPS but does not scrub arbitrary free text.
Unsupported privacy modes and unknown retention requests fail explicitly.
Legacy native `preserve` outside the new explicit page/HDR policies retains
its existing codec-specific behavior. This is not a comprehensive sanitization
of every private ancillary field or embedded ICC description.

## Selected TIFF pages

Use `retain_page_metadata=true` with TIFF source and TIFF output, a selected
page or `encode_multipage()`, and one of the following policies:

| Policy | Page-local behavior |
| --- | --- |
| preserve | Transfer supported descriptive fields; reject opaque metadata |
| remove-gps | Transfer the same fields, omitting direct GPS IFD; reject opaque EXIF/XMP/IPTC/private fields |
| remove-identifying | Drop all supported descriptive fields and opaque source metadata |
| remove-all | Incompatible with the flag; use the existing metadata-free path |

Supported fields: document name, image description, make, model, software,
date/time, artist, host computer, copyright and page name. Each field must be
bounded printable ASCII (less than 64 KiB, plus permitted line breaks/tab).
EXIF sub-IFDs, XMP, IPTC, maker notes and unknown custom tags are not copied.
Preserve and remove-gps reject these opaque fields rather than claiming full
retention. The output TIFF structure and generated ICC profile are preserved.
Page-local descriptive values are independently read and verified. The final
assembler verifies a CRC32 fingerprint covering each staged page's approved
text fields and exact ICC bytes after reopening; this detects accidental
metadata changes, not malicious cryptographic tampering. SDR `profile="source"`
can retain differing source RGB profiles per page; HDR page output remains
linear TIFF. `page-descriptive` and `page-index` report the selected TIFF IFD
rather than first-page GExiv2 tags for every page.

```vala
var settings = new ImageKit.ExportOptions ();
settings.format = "tiff";
settings.dynamic_range = "sdr";
settings.profile = "source";
settings.metadata = "preserve";
settings.retain_page_metadata = true;
yield encoder.encode_multipage (document, destination, 0, 2, settings);
```

## Source HDR mastering-display metadata

For still export, `retain_hdr_mastering=true` requires an original native HDR still PNG,
HEIF, HEIC, or AVIF source with validated mastering-display metadata and
PQ/HLG signaling. Direct HDR still output in any of those containers uses
`metadata="remove-all"`. The independent mastering preset must be `none`.
The worker retains the mastering-display chromaticities and luminance in
integer units (1/50000 for coordinates and 1/10000 nit for luminance).
PNG uses RGB ordering; the HEIF adapter uses the conventional HEVC GBR
ordering. Nonconventional source ordering cannot be inferred.
PNG insertion validates chunk ordering and CRCs; HEIF/AVIF staging reopens
the output and verifies the resulting item metadata. Failure to retain
requested metadata fails the transaction rather than silently omitting it.
The original content-light measurements are not copied: edits can invalidate
them. Explicit new integer-nit MaxCLL/MaxFALL values may be supplied.
Missing or invalid mastering metadata fails rather than fabricating it.
This policy does not cover auxiliary images, sequences, arbitrary ICC HDR
profiles, or gain-map exports.

```vala
var settings = new ImageKit.ExportOptions ();
settings.format = "png";
settings.dynamic_range = "hdr";
settings.hdr_representation = "pq";
settings.metadata = "remove-all";
settings.retain_hdr_mastering = true;
yield encoder.encode (source, destination, settings);
```

Both flags are copied in snapshots and use worker protocol 11 for stills and
protocol 13 for extended HEIF/AVIF collections. Older workers
fail closed. Catalog flag `source-metadata` identifies the compatible worker;
TIFF multipage and direct PNG modes expose their retention-specific facts.
The `heif-static-hdr` worker fact enables the new HEIF/AVIF authoring and
retention paths; older workers do not advertise them.

## Outstanding work

Full native build and installed ABI/GIR verification, verified ICC fallback
for arbitrary Glycin-only input, arbitrary ICC/HDR profile handling, general
per-frame metadata, arbitrary descriptive per-item HEIF/AVIF and EXR metadata,
other HDR container static/dynamic metadata, maker notes and arbitrary private metadata remain
outstanding. Except for the documented HDR and TIFF retention policies,
animation and collection writers continue to require metadata removal. Native ICC and full privacy-path integration are not
claimed as executed in this environment. See the verification report.

### APNG sequence-wide HDR metadata

Direct PQ/HLG APNG export accepts explicit mastering-display and content-light
values on the final animation, not individual staging images. The writer emits
standard mDCV/cLLI chunks before acTL and verifies the published payloads. No
source content-light values are copied automatically. With
`retain_hdr_mastering=true`, a native HDR APNG source can supply global mastering
metadata to a direct HDR APNG export. The worker retains only validated mDCV,
requires identical payloads across staged frames, and verifies the final
metadata before publication. Missing or conflicting metadata fails the
transaction. The caller may supply new content-light measurements but must
not supply a mastering preset. APNG uses global color and HDR metadata;
independent HEIF/AVIF sample metadata uses the native visual sample descriptions.

### HEIF/AVIF independent item HDR metadata

Direct PQ/HLG HEIF/AVIF collection export accepts explicit static HDR
metadata, applied to each item. The caller is responsible for supplying valid
new content-light measurements for all items when using these shared options.
Alternatively, retain exact mastering data from native HDR APNG frames or
native HDR HEIF/AVIF collection items. Item lookup uses the same primary-first
order as the pixel decoder, not the primary item for all selected pages.
Source MaxCLL/MaxFALL is not copied. Each staged record is checked against the
requested metadata policy, and each encoded item is reopened and checked
before protected publication. Missing mastering data or altered encoded
metadata aborts the complete export. The worker fact
`heif-collection-static-hdr` and request version 13 guard compatibility.
Selected native HDR HEIF/AVIF items can also retain mastering when exported
individually to direct HDR PNG, HEIF or AVIF using the existing options.


AVIF timed-sequence content-light values are explicit or newly measured output
values, not retained source values. The original global CLLI path is preserved.
The independent AVIF profile writes one intra-coded picture per visual sample
description and verifies the selected standardized mdcv/clli boxes separately
from actual decoded geometry, color and timing. The bounded canonical reader
exposes those properties for selected frames. The original libavif sequence
CLLI dependency qualification remains mandatory. Independent JPEG XL rendition-pair export does not transfer
source metadata.

### Priority 3 decoded HDR metadata consistency

Native APNG forward-range decoding carries the same validated global mastering
and content-light fields as single-frame decoding. AVIF timed-frame decoding
exposes independently known MaxCLL/MaxFALL values. HEIF timed-frame decoding
imports valid mastering and content-light information when supplied by the
native decoded image. These are source metadata for inspection; edits must not
automatically reuse content-light measurements as output measurements. Existing
exact mastering retention between supported PNG, HEIF and AVIF representations
remains intact. No private metadata is fabricated for containers lacking an
interoperable standardized carrier.

### Selected native HDR frame mastering retention

The native APNG, HEIF and canonical AVIF frame decoders attach the original validated 24-byte
mastering-display payload to the decoded frame. For an explicitly selected
frame, retention reads these exact bytes from the trusted decoded raster before
rendering; it does not substitute metadata from a different item, frame, or
container-level default. Direct PQ/HLG PNG, HEIF, and AVIF still exports may
retain this payload, and the APNG assembler continues to require identical
mastering metadata across retained frames. Content-light measurements are not
copied automatically; explicit output values retain their existing policy.
Frames lacking valid mastering metadata fail the retention request. Actual
HEIF/AVIF timed metadata availability is determined by the decoder and must
be qualified using the patched dependencies.

### Automatic output light measurement

Use `-1` for both light-level options to opt in. Measurements use absolute
maxRGB and its spatial mean over the quantized full-range Rec.2020 RGB samples
(PQ absolute luminance or HLG 1000-nit reference-display light), rounded up
to integer nits. The all-black case omits unknown/zero content-light metadata.
Alpha is not silently composited; measurement uses the stored RGB channels
after the requested edit, gamut, peak and transparency policies. For lossy
HEIF/AVIF these are measurements of the encoder input, not an assertion about
every reconstructed sample. APNG uses sequence-wide maxima across frame
measurements, with a bounded additional staging pass (one frame at a time).
HEIF and AVIF can measure and author each frame or independent collection
item separately. Independent items use the final staged PQ/HLG RGB codes,
retain their own mastering metadata when requested, and verify the resulting
content-light properties on reopening. The `measured-hdr-items` capability
is required for collection measurement. TIFF and JPEG XL automatic
measurement are not enabled by this contract. No source content-light values
are copied automatically.
