# Image and media interoperability

ImageKit owns the still image and image-native animations (including APNG and
AVIF image sequences); Media owns audiovisual tracks, decoding, timing, hardware
acceleration, playback, seeking and video output. Applications coordinate the
relationship. No media backend is linked into ImageKit. This API is additive to
Core ABI 2 and requires a matching worker.

## Embedded and paired companions

| Layout | Discovery | Limitations |
| --- | --- | --- |
| Android JPEG Motion Photo 1.0 | Standard and linked Extended XMP, namespace-aware ordered directory, primary padding and final video length | Simple attribute/child scalar forms; arbitrary RDF graphs not implemented |
| Legacy Google MicroVideo | XMP flag and end-relative offset | Video must follow the primary JPEG directly |
| Samsung Motion Photo | Indexed SEFH/SEFT direct payload or `mpv2` pointer; terminal nested `sefd` in BMFF | Known indexed type 0x0a30; unindexed and mpv3 variants not implemented |
| HEIF/AVIF Motion Photo | Primary-item XMP, matching image brand, explicit terminal `mpvd`, verified length/header padding and timestamp | Single top-level primary image; secondary resources inside BMFF must share the primary container |
| Apple Live Photo | JPEG or primary HEIF/AVIF EXIF Apple ContentIdentifier, compared with Media-provided video identifier | Supported classic TIFF and Apple iOS MakerNote layout only; Media reads the movie identifier |
| Other paired assets | Caller supplies matching verified still/video identifiers | No automatic sibling lookup or pairing by filename |

The JPEG inspector checks the primary JPEG marker boundary and the declared
lengths; it preserves a preceding gain-map resource as part of the original
still source. Embedded and paired video candidates must contain explicit
bounded ISO BMFF ftyp, moov and mdat boxes. No scanning for arbitrary MP4 magic
or decoding of audiovisual tracks is performed. Box framing alone does not
prove that a video is playable. The media provider must inspect and validate the
actual tracks and timing. Files with implicit-length boxes, nonstandard movie
framing, unknown motion layouts or unsupported vendor metadata may not be
recognized. The full original photograph remains the still source; no JPEG or
HEIF rewrite is performed just to open its primary image.

### Metadata discovery and validation

JPEG Extended XMP is reconstructed by explicit chunk offset with a 4 MiB packet
limit, a separate 4 MiB standard-XMP aggregate limit, coverage validation, and
comparison of the full packet's MD5 digest to the linked Adobe identifier. MD5
here verifies a legacy serialization checksum, not authenticity or security of
an asset. Only one extension group is supported. Conflicting or incomplete linked
metadata fails closed. Simple RDF child scalar forms and resource-list items are
supported alongside namespaced attributes; arbitrary RDF graphs are not evaluated.

For a standard HEIF/AVIF Motion Photo, the isolated reader presents only the
primary-image prefix to libheif, resolves metadata attached to its primary image,
and requires the XMP motion flag, declared MIME, directory length and header
padding to agree with the terminal `mpvd` payload. It rejects a primary movie
track, multiple top-level image items, and nonzero separate secondary-item
lengths. Metadata is bounded to 64 items and 4 MiB of relevant payloads. It
returns the declared presentation timestamp rather than estimating video timing.

Samsung's indexed `mpv2` uses a big-endian absolute offset and length. JPEG
pointers must remain after the primary JPEG and must not overlap indexed SEF
fields. A BMFF vendor variant requires a terminal `sefd` box inside `mpvd`, a
validated indexed pointer exactly spanning the preceding movie-box range, and a
valid single primary image. If modern XMP is present, its directory must agree
with the selected range or entire `mpvd` payload including that terminal trailer.
Unindexed offsets and unknown vendor versions are not guessed. Vendor profiles
are reverse-engineered and require real-device qualification.

References for format structure:

- Android Developers, [Motion Photo format 1.0](https://developer.android.com/media/platform/motion-photo-format).
- Samsung trailer layout as documented by the [motionphoto project](https://github.com/doodspav/motionphoto#samsung).
  Samsung's layout is reverse-engineered and device qualification is required.

```vala
var photo = yield ImageKit.MotionPhoto.discover (new ImageKit.ImageSource (file));
if (photo != null) {
    var clip = yield photo.stage_video (cancel);
    // Pass clip.file to the separate media library. Retain clip until media closes it.
    // Use photo.primary_source for the still and photo.timestamp_us as a seek hint.
}
```

For an Apple Live Photo, the application asks Media to inspect the exact movie
file and obtain its `com.apple.quicktime.content.identifier` value. ImageKit
reads the still's Apple MakerNote tag `0x0011` through the classic TIFF IFD0 and
ExifIFD pointers. Independent TIFF and Apple MakerNote byte orders are supported.
Only bounded printable identifiers are accepted; malformed or conflicting
identifiers raise `CORRUPT`. No arbitrary substring search is used.

```vala
var identifier = yield ImageKit.MotionPhoto.read_still_identifier (still_source, cancel);
var photo = yield ImageKit.MotionPhoto.pair_live_photo (still_source, video_file,
    verified_video_identifier, -1, cancel);
```

`read_still_identifier()` returns null when the recognized metadata is absent.
`pair_live_photo()` reads the still again and checks both source stamps around the
pairing operation. Media must independently validate the exact companion's
identifier and tracks; the API does not authenticate arbitrary supplied strings.

For other paired assets, the application obtains and verifies the real identifiers
from its asset catalog or media integration, then calls `MotionPhoto.pair()`.
Matching arbitrary caller strings do not authenticate a pair; the verification
is the caller's responsibility. ImageKit checks the still type and companion
framing, rejects mismatched identifiers and stamps both sources. No directory
scan or network discovery is performed.

```vala
var photo = yield ImageKit.MotionPhoto.pair (still_source, video_file,
    verified_still_identifier, verified_video_identifier, -1, cancel);
```

The descriptor's `video_file`, `video_offset` and `video_length` are range facts,
not a bounded stream or a permanent file handle. Prefer `stage_video()` for
playback. It checks the source stamps before and after extraction, copies only
that range in 256 KiB chunks, and revalidates the staged file inside the worker.
The encoded companion is bounded to 1 GiB, the inspected embedded source to
2 GiB, and the normal remote worker staging limit remains 1 GiB. Local or remote
providers without an identity stamp are rejected. Non-seekable streams skip
in bounded chunks; actual copying is cancellable. The returned `MediaClip`
keeps a private mode-0600 file alive until the last clip reference is released.
A bare `GFile` reference does not keep the temporary bytes alive. Keep the clip
until playback, seeking or frame extraction has finished. Do not mutate its file.

A stale or missing source raises `SOURCE_CHANGED`; invalid recognized container
framing raises `CORRUPT`. A plain still or unrecognized layout can return null.
Use a separate destination and `metadata = "remove-all"` when saving only the
primary still, to avoid retaining stale motion offsets or pairing metadata.
The host must avoid overwriting either original asset, including destination
aliases. Reassembling motion-photo containers and updating associated video
metadata are application/media work, not ordinary still-image encoding.

## Decoded frame exchange

The producer converts the selected video frame to ImageKit's `PixelBuffer`
contract: tightly packed native-endian float32 RGBA, linear sRGB primaries,
D65, straight alpha in [0, 1], oriented square-pixel image dimensions. It performs
YUV-to-RGB conversion, range normalization, chroma reconstruction, transfer and
gamut conversion, orientation and unpremultiplication. For HDR, one working
reference-white unit means 203 nits. RGB may be negative or above one, but all
samples must be finite. `hdr` is the producer's explicit dynamic-range flag;
there is no extrema-based guessing. Media passes timestamp and duration in
microseconds, or -1 for unknown. ImageKit keeps no video-session state.

`MediaFrame` retains pixels without copying; `PixelBuffer` remains bounded to
16,777,216 pixels and 16,384 per edge. This covers ordinary 4K frames but not
full 8K UHD. For larger frames use `MediaFrameSource.from_stream()` below.
Frame import is a still operation, not a real-time playback path.
The media subsystem remains responsible for asynchronous frame production.
The isolated worker checks finite samples and alpha before processing. Rendering
and export use existing image operations; decoded video timing is not written
into still-file metadata. Media frames have no original still metadata or ICC
blob; select `metadata = "remove-all"`. The canonical 203-nit reference-white
assignment must be retained for HDR exports. Coefficient-domain JPEG export
cannot operate on decoded samples.

```vala
var frame = new ImageKit.MediaFrame (canonical_pixels, source_is_hdr,
    presentation_timestamp_us, duration_us);
var recipe = new ImageKit.RenderOptions ();
recipe.turns = 1;
var processed = yield new ImageKit.DecoderRegistry ().render_media_frame (
    frame, recipe, 0, false, cancel);
var settings = new ImageKit.ExportOptions ();
settings.format = "png";
settings.dynamic_range = "preserve";
settings.bit_depth = 0;
settings.metadata = "remove-all";
yield new ImageKit.EncoderRegistry ().encode_media_frame (
    processed, destination, settings, null, cancel);
```

For explicit SDR preview, request `sdr = true` in `render_media_frame()`.
The resulting frame retains timing but has an SDR classification. Applications
can construct a color-state-aware GDK texture from the returned pixels and use
`ImageView.set_texture()`; ImageView does not run video playback or claim
verified output HDR for externally supplied textures. For crop editing of a
texture-only frame, use the crop recipe with the retained `MediaFrame`, not
`capture_edit()` (which requires a source document).

## File-backed frame exchange (Cycle 3, Priority 6)

`MediaFrameSource.from_stream(rows, width, height, hdr, timestamp_us,
duration_us, cancel)` accepts a finite stream of tightly packed native-endian
float32 linear RGBA samples with no header, stride padding or trailing bytes.
The producer owns the stream and must signal EOF after the exact frame. ImageKit
copies at most 256 KiB at a time into a private mode-0600 MIF2 snapshot. The
geometry is limited to 16,384 pixels per edge and 67,108,863 pixels in total
(1 GiB including the header), enough for 7680 × 4320 and 8192 × 4320 input.
The frame owns the snapshot; the last reference removes it. The source file is
not exposed in the public API. Cancellation or a short/overlong stream discards
staging. The worker validates the entire snapshot's geometry, finite RGB and
straight alpha, then maps the samples rather than copying a full raster.

```vala
var frame = yield ImageKit.MediaFrameSource.from_stream (rows, width, height,
    source_is_hdr, presentation_timestamp_us, duration_us, cancel);
var recipe = new ImageKit.RenderOptions ();
var preview = yield new ImageKit.DecoderRegistry ().render_media_source (
    frame, recipe, 2048, false, cancel);
var settings = new ImageKit.ExportOptions ();
settings.format = "png";
settings.dynamic_range = "preserve";
settings.metadata = "remove-all";
yield new ImageKit.EncoderRegistry ().encode_media_source (
    frame, destination, settings, recipe, cancel);
```

The preview returns the existing `MediaFrame` and preserves timing. Its edge is
1–4096 pixels; the original `PixelBuffer` 16 Mi-pixel limit and MIF1 framing are
unchanged. The render recipe can select a source rectangle before resizing; this
is not a video session or a zero-copy GPU interface. Full-resolution export does
not require a full-resolution `PixelBuffer`, but retains codec-specific geometry,
worker memory/CPU/time, and 256 MiB final-output bounds. A valid 8K transport
therefore does not guarantee that every format/recipe can encode it. The legacy
in-memory media methods and the export publication contract remain unchanged.

## Deployment and qualification

libxml2 and OpenSSL libcrypto are required worker build dependencies. libcrypto
provides the Extended XMP serialization digest; no video backend is linked. The native parser operates under
Bubblewrap and existing CPU/memory/size limits; it does not load external XML
entities or fetch resources. Existing Core and GTK dependency boundaries and
worker request versions remain intact. The new operations are explicit,
so an older worker fails rather than silently ignoring the contract.

This archive implements only the ImageKit side. A consuming Media project and
real device captures were not supplied. QuickTime-side identifier extraction,
additional vendor layout discovery, actual media playback, frame extraction from video,
video encoding and remuxing need integration and device qualification in the
Media project. These are not claimed as tested features of ImageKit.
