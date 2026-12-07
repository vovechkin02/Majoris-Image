# Native animation codec scope

Cycle 3, Priority 4 expands the existing timed-image transaction. These are
image codecs, not video playback or audio codecs. The existing sequence export
API, millisecond policies and loop controls remain unchanged. Cycle 4 Priority 2
allows extended direct-HDR gamut and peak policies, including JPEG XL; the
worker advertises `extended-sequence-hdr`. Extended requests stage individual
frames rather than using the legacy APNG range protocol. Static HDR metadata
and gain-map animations remain unsupported.

| Container | Read path | Write path |
| --- | --- | --- |
| GIF/WebP | Existing native libvips | Existing SDR strip |
| APNG | Native independent and composited PNG; managed SDR fallback | 8/16-bit SDR and 16-bit PQ/HLG |
| AVIF | Existing libavif | Existing 8/10/12-bit SDR and 10/12-bit PQ/HLG |
| JPEG XL | Coalesced integer sRGB or Rec.2020 PQ/HLG | 8/16-bit SDR, 16-bit PQ/HLG |
| HEIF | Image-sequence track only | 8/10/12-bit SDR, 10/12-bit PQ/HLG, image-only HEVC track |

## JPEG XL

The animation reader uses libjxl coalescing, retaining the selected displayed
frame and scanning subsequent frames to establish the verified count. It accepts
RGB 8/16-bit integer data with straight or absent alpha and a verified structured
sRGB or 16-bit Rec.2020 PQ/HLG data profile. Unsupported ICC-only profiles,
floating-point animations, extra channels, premultiplied alpha and unsupported
zero-duration displayed frames fail explicitly rather than being presented as a
still image. The existing still decoder is unchanged for nonanimated codestreams.
The writer uses the normalized integer staging samples, quality or lossless
coding, one millisecond clock and original or overridden play count. Reopening
checks geometry, precision, color representation and every frame delay.

## HEIF

The writer uses the libheif 1.23 image-sequence API, with intra-only HEVC image
tracks (`pict`), explicit NCLX signaling, 8/10/12-bit precision, straight alpha
where the codec retains it, and the existing quality-controlled policy. Lossless
sequence output is rejected. Reopening verifies all decoded frame dimensions,
precision, transfer, primaries, play count, duration and required alpha presence.
Video tracks are not eligible for the ImageKit presentation decoder; a still
item can remain separately available. Media owns video playback and extraction.
The existing HEIF decoder's 16 Mi-pixel per-frame limit remains in force.

The standard Meson build defaults to `-Dsequence=enabled` and fails if libavif
or the necessary libheif sequence APIs are missing. The Debian build requires
libheif >= 1.23.7 and libjxl >= 0.11. Install a current qualified libheif
package and matching codec plugins; the previous 1.23.6 build failed the
per-sample HDR metadata tests. Meson runs a real HEIF metadata round trip.
A reduced diagnostic build may explicitly disable AVIF/HEIF sequences but
cannot qualify as a complete Majoris build. The separate libuhdr dependency
remains as described in `hdr-build.md`.

## APNG composition

The native reader retains the independent full-canvas fast path and adds a
bounded rectangle compositor with libpng. It understands excluded default
posters, partial rectangles, split IDAT/fdAT, nonzero offsets, palette and
`tRNS` expansion, grayscale, RGBA, 16-bit samples, PNG filters and Adam7.
SOURCE replaces the rectangle; OVER uses straight-alpha linear-light color;
BACKGROUND clears and PREVIOUS restores prior state. PQ composition uses
absolute-light proportions, while HLG follows the existing 1,000-nit display
OOTF before re-encoding. The source's transfer-coded samples are kept at the
original 8/16-bit output precision; sub-8-bit palette/grayscale expands to 8.

The native compositor supports untagged/sRGB SDR and full-range Rec.2020 PQ/HLG
cICP. Supported additional CICP, embedded ICC, and gamma/chromaticity
sources use canonical floating-point straight-alpha RGBA, converting each
rectangle before composition and keeping source color identity separate from
working samples. Descriptive-metadata-dependent unprofiled SDR routing retains
the existing Glycin fallback. Unsupported color profiles are not treated as
verified sRGB. Opt-in mastering retention for native HDR APNG-to-APNG export stages each
selected frame separately, checks identical valid global mastering metadata,
and does not copy source content-light measurements. The final writer verifies
the emitted global metadata. Other per-frame metadata remains unsupported. The header probe reads
controls beyond the initial MIME sniff without reading pixel payloads. Native
composition validates chunk CRCs and frame ordering throughout; only the poster
and frames required to produce the selected canvas are inflated. This is not a
complete validation of the compressed pixel streams of later unselected frames.

## Bounds and qualification

APNG composition is bounded to 1,024 frames, 32 Mi-pixel canvas, 512 Mi-pixel
rectangle work, 16,383 pixels per edge, 32 MiB per input chunk and 256 MiB of
source bytes. The managed float canvas has a separate 8 Mi-pixel limit to
bound its larger working allocation. JPEG XL decoding permits up to 1,024 displayed frames and
512 Mi-pixel aggregate work. JPEG XL and HEIF assembly retain the existing
128-frame, 32 Mi-pixel aggregate, 128 MiB staging and 256 MiB publication
limits. Existing worker CPU/address-space and cancellation bounds still apply.
The two new encoders may retain codec state until final assembly.

Full native compilation and actual JPEG XL/HEIF sequence output remain
unqualified in the implementation environment; see the verification report.
Gain-map animations, arbitrary HDR ICC composition, independent frame metadata
and persistent native sequence sessions remain outstanding. No video decoder
or new public API is added.


## Forward range staging

Cycle 3, Priority 6 adds a single-traversal native APNG visitor for ascending
export ranges. The compositor keeps its canvas between selected frames; a
PREVIOUS rectangle backup is needed only while displaying that rectangle.
The worker adapter gives the rendering graph an owned copy of the selected
canvas and disables the libvips operation cache for the range. It transforms,
normalizes and splices one still into the bounded IAS1 stage before advancing.
Final APNG assembly consumes encoded PNG records directly through a bounded
file reader rather than retaining a complete encoded PNG in memory. The
source is still scanned through IEND for framing/CRC validation, including
chunks beyond the selected range. Later unselected pixel streams are not
inflated. The full range shares the existing single-worker resource/time
limits. No live playback session or persistent JPEG XL/HEIF/AVIF source
decoder is introduced by this pass.

### Explicit APNG HDR metadata

Direct PQ/HLG APNG export can author a single sequence-wide mDCV and cLLI pair
(or either independently), gated by the `apng-static-hdr` worker fact. The
final assembly verifies the exact payload and CRC, and native HDR frame reads
expose the metadata. These are caller-supplied values; no automatic sequence
content-light measurement or copying is performed.

### Explicit AVIF sequence content-light information

The native AVIF adapter can attach explicit output MaxCLL and MaxFALL to
sequence images and verify the decoded track metadata. It does not copy stale
source measurements or claim mastering-display support. The full profile requires a dependency that passes the configuration and
registered round-trip tests. The libavif 1.2.1 sequence writer fix is supplied
under `debian/dependencies/libavif`. Existing AVIF output without content-light
values is unaffected.

### Timed frame budget

The installed encoder catalog reports `animation.max-frame-pixels` separately
from `max-total-pixels`. HEIF timed frames are limited to 16,777,216 pixels by
the native sequence writer; the host checks source geometry and explicitly
specified output dimensions against that limit before staging. Other timed
formats retain their existing 33,554,432-pixel per-frame ceiling. Independent
HEIF collections retain their existing limits.


## Bounded navigation (Priority 7)

Supported native APNG, GIF, WebP, JPEG XL, AVIF and HEIF sequences can provide
container-only timing for the time scale. The fast path is source-stamped,
bounded, and checked against the open document; it falls back to indexed
preview reads when exact timing is unavailable. Zero or discontinuous durations
are not silently synthesized. APNG CRC validation does not imply that every
compressed raster was inflated. AVIF and HEIF use their selected presentation
track semantics, including supported HEIF edits. JPEG XL header timing and
verified selected-frame early termination do not change its supported color,
precision, animation or work-limit contracts. The initial JPEG XL decode and
writer verification still require full traversal. Bounded decoded-preview and
prepared-texture caches improve repeated navigation without changing frame
pixels, timing, or source-resolution export.
