# Cycle 3, Priority 10 — Image/media boundary completion

Input: `Majoris-Image-2.0.1-Cycle3-Priority9-Editing-Navigation-Completion(1).zip`.
Majoris Engineering Standards v1.8 is unchanged. The still and sequence codec
catalogs, worker request versions, existing ABI baselines and benchmarks remain
unchanged. New static MotionPhoto methods and the motion-identifier worker
operation are additive. OpenSSL libcrypto (Debian libssl-dev) is a required native
build dependency for the Adobe Extended XMP serialization digest, not a media
backend or a security authentication mechanism.

## Implemented scope

- JPEG standard and linked Extended XMP, including simple scalar child property
  forms, independent packet properties, and out-of-order fragment reconstruction.
  Metadata is bounded and linked extensions require complete coverage and matching
  MD5; conflicting flags, unsupported motion versions and malformed ranges fail.
- Standard HEIF/AVIF motion discovery checks the single primary image's attached
  XMP through libheif against the terminal mpvd header and payload size. A bounded
  reader excludes the appended video from libheif's input. The declared still
  timestamp is retained. Primary movie tracks are rejected.
- Indexed Samsung mpv2 absolute offset/length pointers and terminal nested sefd
  layout, validating indexed field ownership, exact clip range and any present
  modern XMP. Existing direct-payload SEF layout is retained.
- Apple iOS EXIF MakerNote ContentIdentifier, with independent outer TIFF and
  inner MakerNote byte orders, bounded offsets, and duplicate/conflict checks.
  New read_still_identifier and pair_live_photo APIs keep Media responsible for
  verifying the actual QuickTime identifier and preserve the source-stamp checks.
- Existing file-backed media frames, HDR rendering, crop snapshots, and private
  MediaClip extraction remain the shared image/media transport. No video or audio
  decoding, playback, or automatic directory pairing is introduced.

## Verification performed

| Check | Result |
| --- | --- |
| Production motion-photo.c and live-photo.c standalone compilation | Passed, C11, -Wall -Wextra -Werror |
| Native fixture assertions | 65 passed, also with undefined-behavior sanitizer |
| Existing Python release tests | 68/68 passed |
| Python/XML/UI/shell syntax | 29 / 4 / 2 files passed |
| Declaration documentation | Vala 823/823; Python 281/281; native headers 149/149; native definitions 417/417 |
| Engineering standards, ABI baseline and benchmark sources | Unchanged |
| Complete native Meson/Vala/GTK, integration and installed ABI/GIR | Not run |

The independent tests loaded the real production C modules against installed
libxml2 2.9.14, libheif 1.19.8 and OpenSSL libcrypto 3.5.7. They used a real
JPEG and AVIF still encoded by Pillow, a real four-frame H.264 MP4 encoded by
FFmpeg, and deterministic synthetic XMP, EXIF and Samsung trailer metadata.
They checked exact extracted bytes, offsets, timestamps, supported RDF property
forms, reordered fragments, wrong digest, missing and overlapping fragments,
DTD rejection, numeric overflow, disabled flags, invalid/missing AVIF XMP,
length, brand and padding agreement, extended box sizes, nested Samsung pointer
bounds, TIFF and MakerNote byte orders, missing and conflicting identifiers,
and malformed offsets. The native AVIF cases exercise the actual libheif
metadata reader. HEIC-specific encoding fixtures and physical device captures
were not available; the local libheif has no HEVC encoder. The vendor BMFF
fixtures use AVIF primary data and synthetic indexed Samsung metadata, not
Samsung phone captures. These checks validate structural discovery, not actual
video playback or QuickTime identifier verification.

Existing native imaging, Core integration and installed GI tests were extended.
No additional Meson test registration or benchmark was added. Meson, valac and
full GTK/libvips development dependencies are not available locally; full build,
worker integration, installed ABI/GIR and target-device qualification remain
required. The earlier codec backport and HDR presentation qualification gates
remain outstanding.

## Remaining scope

Additional vendor variants (including mpv3), multiple Extended XMP groups,
arbitrary RDF graphs and nonclassic TIFF/Apple MakerNote variants are not
implemented. Standard BMFF motion discovery is stricter than the prior
structural-only path: untagged mpvd data without a supported Samsung index is
rejected. The media provider must independently verify video tracks, duration,
QuickTime-side content identifiers and playability; matching caller strings do
not authenticate a pair. No Media project was supplied or changed. Real-phone
compatibility, full codec release qualification and motion-photo authoring or
remuxing remain outstanding. See docs/media-interoperability.md.

References: Android Motion Photo format 1.0
(https://developer.android.com/media/platform/motion-photo-format), Adobe XMP
storage specification (https://skia.googlesource.com/skia/+/refs/heads/main/src/codec/SkJpegXmp.cpp),
ExifTool Apple tags (https://exiftool.org/TagNames/Apple.html), and reverse-engineered
Samsung formats (https://github.com/PetrVys/MotionPhoto2 and
https://github.com/reviventura/LivePhotoTools/blob/main/docs/FORMATS.md).
