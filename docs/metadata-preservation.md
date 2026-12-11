# Format-aware metadata and ICC preservation

ImageKit retains compatible descriptive and color metadata without introducing
metadata authoring. Export keeps source pinning, cancellation, private staging
and atomic publication. See [release readiness](RELEASE.md) for qualification.

## Native ICC and fallback color

For native SDR RGB output, `profile="source"` re-encodes working-linear pixels
through the original usable RGB output ICC profile when one exists. The
original bytes are written into the destination rather than a reserialized
profile. The worker reopens the file and compares the exact profile bytes.
Unsupported or malformed RGB profiles, non-RGB output profiles and lost profile
bytes fail; fixed-sRGB encoders retain their documented fixed-profile contract.
ICC blobs are bounded to 4 MiB. A source with authoritative CICP signaling is
not relabeled with a conflicting ICC blob. HDR-to-SDR maps in the selected
standard or compatible matrix-shaper gamut before encoding. Ordinary SDR TIFF
complete conversion with source color policy selects each page independently
and verifies its compatible ICC bytes through staging and final assembly. Untagged input does not
acquire a claim of an original ICC profile: it uses the documented sRGB default.

Glycin 1 does not attest its ICC-converted output color state. Tagged or
unverified-transfer fallback exports are still rejected, including at the
worker's staged-export boundary; attaching an original ICC to unknown converted
pixels would be incorrect. Untagged and explicitly supported sRGB/QOI fallback
contracts remain. Native RGB ICC preservation is covered by regression tests; current-source qualification is required.

## Descriptive and privacy metadata

Native `remove-gps`, `remove-identifying` and fidelity `compatible` still
exports use the same bounded source tag adapter as fallback export. Supported
SDR destinations include JPEG, PNG, TIFF, WebP, JPEG XL, HEIF and AVIF.
Supported HDR destinations include PNG, TIFF, JPEG XL, direct HDR HEIF/AVIF,
and Ultra HDR JPEG. The adapter separates descriptive source tags from the
pixel encoder. Output orientation, dimensions, thumbnails, offsets and color
signaling are never copied from the source tag list. Native PNG and JPEG XL
writers attach filtered descriptive payloads without rewriting original
encoded chunks or codestreams. HEIF/AVIF uses verified EXIF/XMP item metadata;
Ultra HDR JPEG uses the native EXIF API so its gain map is not rewritten.
Ordinary JPEG, TIFF and WebP metadata edits verify both retained tags and
unchanged decoded sample hashes, geometry, layout, orientation and ICC bytes.

`remove-identifying` retains only allowlisted capture settings; `remove-gps`
drops structured GPS but does not scrub arbitrary free text. Both explicit
privacy modes remain strict about unsupported retention. The compatible policy
permits dropping unsupported or unreadable descriptive fields; it does not
permit silently relabeling colors. Legacy `preserve` retains its existing
codec-specific behavior outside explicit page/HDR policies. This is not a
comprehensive sanitization of every private ancillary field or embedded ICC
profile description.

## Compatible conversion metadata

`ExportOptions.for_conversion()` selects `compatible` for the supported still
paths above, including HDR. Recognized EXIF capture and descriptive fields,
XMP and IPTC values are transferred when the destination supports those
families. JPEG XL and HEIF/AVIF adapters retain EXIF and XMP, not arbitrary
IPTC blocks. Ultra HDR JPEG retains EXIF; its gain-map XMP remains owned by
the codec. Unknown private tags, stale geometry and opaque maker notes are
omitted rather than blindly transferred. Explicit privacy requests reject
unsupported retained families. Standard uncompressed JPEG XL EXIF/XML boxes
and native HEIF/AVIF item metadata are read through bounded metadata-only PNG
surrogates, independent of the source pixel decoder. Compressed JPEG XL
metadata boxes fall back to the installed metadata reader.

For selected TIFF pages, compatible exports read the selected directory's
bounded descriptive fields; TIFF-to-TIFF collections retain these on the
corresponding pages. HEIF/AVIF still selection reads the native primary-first
item index rather than borrowing the primary item's tags. Other independent
page carriers must not inherit another item's descriptions. Verified source
mastering payloads are retained automatically on supported direct HDR outputs;
old MaxCLL/MaxFALL values are not copied after pixel conversion or cropping.
Existing explicit measurement policies remain available.

## Selected TIFF pages

Use `retain_page_metadata=true` with TIFF source and TIFF output, a selected
page or `encode_multipage()`, and one of the following policies:

| Policy | Page-local behavior |
| --- | --- |
| compatible | Transfer supported page-local descriptive fields; omit opaque metadata |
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
TIFF, HEIF, HEIC, or AVIF source (or a supported selected native frame or page)
with validated mastering-display metadata and PQ/HLG signaling. Direct HDR
still output in any of those containers uses
`metadata="remove-all"` or the supported compatible/explicit privacy adapter. The independent mastering preset must be `none`.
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
This still-export policy does not cover auxiliary images, arbitrary ICC HDR
profiles, or gain-map exports. The separate sequence and page policies below
describe supported native frame and page retention.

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
The `tiff-icc-static-hdr` worker fact enables registered TIFF ICC HDR metadata
authoring and retention.
The `heif-static-hdr` worker fact enables the new HEIF/AVIF authoring and
retention paths; older workers do not advertise them.

## Sequence and collection descriptive metadata

APNG, JPEG XL and WebP animation conversion can retain compatible global descriptive
metadata and supported explicit privacy policies. HEIF/AVIF independent
collections attach and verify each item's own compatible EXIF/XMP payload;
TIFF retains page-local metadata. Structural dimensions, orientation and
stale thumbnails are not copied as descriptive tags. Metadata is not inherited
from an unrelated item. The final carrier is verified before publication. WebP animation attaches global
EXIF/XMP to a clean RIFF container, retaining its encoded frame and ICC chunks;
IPTC is not supported by this carrier. A bounded independent read-back checks
filtered tag values. The worker advertises `webp-animation-metadata` separately
from legacy sequence capability; older workers cannot promise this retention.

## Outstanding limitations

Generic Glycin ICC color-state verification, timed HEIF/AVIF descriptive track metadata, additional collection
carriers, arbitrary frame-local tags, proprietary maker notes and dynamic HDR
metadata remain limited. Unsupported metadata is not silently promised by the
strict retention policies. See [current release readiness](RELEASE.md) for
fresh native, installed and target qualification requirements.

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
CLLI dependency qualification remains mandatory. Independent rendition-pair export across the five carriers does not transfer source metadata.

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
is required for collection measurement. TIFF stills and pages also measure their final quantized samples and store
registered ICC dictionary CLL values. JPEG XL automatic CTA content-light
measurement is not enabled by this contract. No source content-light values
are copied automatically.


### HDR luminance fields and container boundaries

Content-light measurements are authored only in containers with the supported
standardized fields (PNG/APNG, TIFF ICC dictionaries, and HEIF/AVIF stills,
frames and items). JPEG XL
uses the codec intensity target as a display-luminance contract; it must not
be relabeled as MaxCLL or MaxFALL. OpenEXR preserves its linear whiteLuminance
contract, which is likewise not content-light metadata. TIFF uses the ICC.1
v4.4 metadata tag with the registered MDCV and CLL names, not private TIFF tags.
Each final directory carries its own profile; the assembler preserves its
metadata and verifies the profile fingerprint. The ICC registry expresses MDCV
by recognized H.273 primaries and luminance. Arbitrary chromaticities cannot
be retained in that representation without approximation and are rejected.
Decoded optional ICC dictionaries with malformed entries or unknown bases
are not reported as validated mastering/content-light data. Explicit static
metadata does not restore opaque source metadata removed by privacy policy.

JPEG XL stills and native JPEG XL sequences expose their intensity target,
minimum nits, linear-below and relative-to-maximum-display flag in
`image-details` under `hdr-jxl-*`. The still header inspection also covers
floating-point images decoded by libvips; it reports source metadata only
and never attests the decoded ICC state. OpenEXR explicit white luminance is exposed
as `hdr-exr-white-luminance-nits`. These fields retain their native meaning;
reading them is not a claim of cross-container metadata authoring.
HDR JPEG XL still and animation export supports explicit native minimum
nits and linear-below/relative-display controls through worker protocol 22.
The existing intensity target remains transfer-defined for PQ/HLG and
source-derived for floating-point output. Positive minimums require lossless
output (32-bit FLOAT for linear stills) and are checked against the normalized
input luminance; the authored fields are checked on reopening. A source
minimum is not automatically retained across edits.
Normalized OpenEXR export additionally accepts an explicit 1–10000 nit
reference white and verifies preservation during multipart assembly.
Source-channel copying retains original metadata rather than recalibrating.

Color metadata includes a bounded embedded/source ICC SHA-256 digest and
byte count. ICC.2 profiles accepted by the bounded HDR contract are identified
separately from profiles opened by LittleCMS; neither fact alone attests the
actual output pixels. Glycin 1 fallback reports `decoder-output-colour-verified`
and `decoder-output-colour-evidence` independently of source ICC identity.
ICC-tagged unverified output remains ineligible for strict color-managed
fallback or source-profile-preserving export. The Glycin 1 frame API does not
provide general ICC conversion attestation, so that restriction is deliberate.

### Gain-map ICC identity

Gain-map decoding reports bounded embedded profile identities separately from
working-image color state. `gainmap-base-icc-sha256` and
`gainmap-base-icc-bytes` identify the embedded base profile when available.
The corresponding `gainmap-alternate-icc-*` fields identify an explicitly
embedded alternate math-space profile in PNG or an alternate rendition ICC
in JPEG XL. The Ultra HDR path records the base ICC exposed by libuhdr.
These identities are provenance, not assertions that reconstructed working
pixels use those encoded profiles. They are not attached as export source
ICC bytes. An absent profile identity does not imply sRGB attestation.


### Material device provenance and HDR LUT selection

Validated Gray, CMYK and multi-ink ICC.2 material identification inputs report
`source-icc-validation: bounded-material-contract`, `material-device-channels`,
`material-device-signature` (eight hexadecimal digits), and
`material-reference-nits` separately from the working RGB state. The
reference is the explicitly supplied visualization luminance, not a CICP
transfer function or a content-light measurement. The original source profile
identity remains distinct from the composed private transformation. RGB HDR
ICC profiles that declare conventional CICP primaries and contain an input LUT
must use the supported relative-colorimetric transform when the embedded ICC
is authoritative. Unsupported input LUTs are rejected instead of silently
substituting a conventional-primary transfer calculation.

## Editable image retention

Since 0.1.28, compatible original descriptive tags and output-capable SDR RGB
ICC bytes may be retained by imported mutable rasters. They are bounded,
private and independent of source lifetime. No public editing or authoring
API is introduced. See [editable metadata](editable-metadata.md).
