# ImageKit product scope

ImageKit is a reusable image display, conversion, and crop control. It is
not a general photographic editor or an image-authoring application.

## Required functionality

- Decode supported images, interpret orientation, color profiles, transfer
  functions, transparency, and source precision correctly.
- Present SDR, wide-gamut, and HDR images with appropriate monitor-dependent
  rendering and SDR fallback. Preview processing must not affect source pixels.
- Export to compatible supported formats from original-resolution pixels,
  preserving color, HDR, precision, alpha, and relevant metadata to the extent
  permitted by the destination. Any necessary reduction must follow an explicit
  export policy rather than an undocumented creative adjustment.
- Provide rectangular crop, rotation, mirroring, geometric straightening,
  zoom, pan, thumbnails, and frame/page selection. Preserve native image
  animation playback and compatible conversion; leave video/audio to Media.

## Removed photographic operations

The worker no longer implements exposure, brightness, contrast, highlight,
shadow, white/black point, saturation, vibrance, temperature, tint, clarity,
sharpening, vignette, monochrome effects, or named filters and filter blending.
The `ToneAdjustments` and `ColorAdjustments` modules are removed, including
an image-math helper used only by them. HDR tone mapping, source color
conversion, and alpha-aware sampling remain separate, supported operations.

### ABI 2 migration

The engineering standard gives existing GObject property and ABI contracts
precedence. The old `RenderOptions` adjustment properties retain their names,
types, neutral defaults, ordering, and accessors; they are compatibility fields
and must not be offered as active controls. Non-neutral requests fail validation
with `ImageError.UNSUPPORTED` (invalid legacy values may fail with
`ImageError.INVALID_RECIPE`). Old recipes containing only neutral adjustment
values remain usable. Valid non-neutral recipes can be copied for inspection,
but cannot render or export. No removed effect is silently applied or ignored.
Applications that intentionally want to discard old effects should explicitly
construct a new geometry-only recipe. Permanent removal of the compatibility
properties requires a separately planned ABI change.

## Deliberate boundaries

No future roadmap item should require layers, masks, brushes, retouching,
creative color grading, professional RAW development tools, arbitrary ICC
profile authoring, printing separation authoring, deep-image authoring,
vector authoring, or advanced animation editing. Existing decoder support for
complex images remains necessary whenever it affects the visible result.
The full existing decoder and conversion format inventory remains required;
this includes uncommon formats, HDR gain maps, and valid complex source layouts.
A format must not disappear from viewing, still conversion, or compatible image
sequence conversion just because it also supports professional authoring.

## Compatibility-only authoring

Existing explicit output selectors and public rendition-pair APIs are maintained
for ABI 2 and existing callers, not promoted as normal image-control features.
Normal consumers use destination-based fidelity settings with document, page,
frame, crop, or whole-animation export. `ExportOptions.for_destination()` and
`for_conversion()` expose the same policy for customized requests. This path is distinct from authoring
an independent SDR/HDR pair, constructing a GPU texture hierarchy, creating
named EXR channel planes, and selecting historical storage or compression layouts.
There is no new authoring mode, optional codec dependency, or reduced format
profile in this release. Existing layout-specific tests remain active.

- Maintain the decode and source interpretation paths even if the equivalent
  authoring operation is outside the normal scope. In particular, ICC LUT and
  spectral transforms, HDR gain-map reconstruction and texture decoding may
  directly affect the visible image and cannot simply be removed.
- Ordinary conversion need not reproduce the source's storage organization,
  tile layout, compression algorithm, texture hierarchy, or private editing
  state; it must preserve the visible content and supported fidelity properties.
- Explicit mipmap generation, cube arrays, named channels, custom independently
  authored HDR rendition pairs, specialized sample grids and sequence assembly
  are compatibility-only operations. Do not expand or advertise them as host
  controls. Any removal of their existing public contracts requires an explicit
  ABI and protocol migration; do not disable tests or silently ignore options.

`EncoderLayouts` owns shared explicit layout selection and validation;
`EncoderCatalog` owns the legacy capability description, and
`GainMapPairExporter` and `GainMapPairWriter` own independent rendition
assembly. These are private implementation boundaries, not new plugins,
consumer APIs, or alternative image processing pipelines.

## Completion criteria

An application can open an image, display it correctly, optionally crop it, and
save it into a compatible supported format with the best achievable fidelity.
Remaining development must prioritize correctness and reliability of that
workflow, including HDR preservation, metadata, monitor presentation, and
performance. The legacy export defaults remain ABI-compatible. New consumers should use
`ExportOptions.for_conversion()` for source-aware cross-format conversion.
Remaining display, metadata, and interoperability gaps require qualification.

## Color correctness

Supported PNG CICP declarations are authoritative, including SDR transfers and
wide-gamut primaries. PNG gamma and chromaticity information is interpreted
when neither CICP, an embedded ICC, nor an sRGB declaration takes precedence.
The synthesized color profile is deterministic and is identified as synthesized
rather than original embedded metadata. Supported unprofiled HEIF/AVIF NCLX
sources retain their native RGB gamut. Managed APNG rectangles are transformed
before alpha composition. The fidelity conversion policy chooses a compatible
RGB output profile if the original device profile cannot be used as an output
transform. Generic Glycin 1 ICC fallback remains unverified; it must not be
reported as color managed or used for strict fidelity export without evidence.
Compatible SDR sequences use common Rec.2020 staging in supported carriers;
colors outside that gamut and independent per-frame profiles remain limited.

### Monitor presentation

The GTK viewer negotiates compatible PQ, extended-linear and HLG HDR texture
encodings and wide-gamut SDR encodings, including media crop previews. It
retains the original source for export, and does not infer physical display
luminance from compositor feedback. See [HDR presentation](hdr-presentation.md)
and the [Priority 4 verification report](verification/verification-priority4-monitor-presentation.md)
for supported output profiles and qualification limits.

### Metadata preservation

Fidelity still export keeps compatible descriptive metadata independently of
HDR encoding. Structural tags are regenerated or omitted, and selected TIFF
and HEIF/AVIF images use page-local metadata rather than borrowing tags from
another image. Native PNG/JPEG XL metadata insertion preserves the encoded
raster. Direct HDR HEIF/AVIF and Ultra HDR JPEG use their codec metadata APIs.
APNG and JPEG XL can retain compatible global descriptive metadata; HEIF/AVIF
collections retain compatible item-local EXIF/XMP. Crops stage selected
original-resolution rows without raising full-frame fallback limits.
Unsupported private fields and container-specific metadata are not a general
metadata-editing requirement. See [metadata preservation](metadata-preservation.md)
for specific carrier and privacy restrictions.

### Geometry fidelity

Crop, orthogonal rotation, mirroring and basic straightening operate on original
source samples rather than the presentation texture. The same ordered geometry
recipe drives processed previews and exports. Arbitrary-angle interpolation uses
linear light and alpha-aware sampling. Existing source decoder limits and
destination format constraints still apply; no additional creative editing tools
are in scope.


### Responsiveness and bounded navigation

The control uses source-stamped container timing, bounded indexed previews,
prepared playback textures and overlapping adjacent-image preloads where
supported. These optimizations do not reduce original-resolution export quality
or change HDR, color, alpha, frame timing, or crop semantics. Unsupported timing
routes fall back to existing indexed decoding. Native persistent sessions and
matched memory/latency qualification remain separate work, not evidence of
unrestricted sequence performance.


### Consumer integration and release qualification

New consumers use `ExportOptions.for_conversion()` for Save As, with explicit
SDR or alpha-loss policies when needed. The installed workflow exercises
source-independent crop captures, HDR/alpha-preserving still conversion,
selected-frame extraction, and cancellation. Release qualification requires
new current-source test results, installed packages and a licensed,
independently described real-world corpus. Synthetic tests and corpus
preflight do not establish actual application or physical HDR monitor behavior.

### Practical specialist reduction

Maintain one validated optional capability reader and shared texture selector
inventories; do not duplicate compatibility-only policy across ordinary save
operations. The native legacy BC identifier table serves DDS, KTX and KTX2
header readers and writers. No existing codec or supported conversion is removed.
See the [scope reduction verification report](verification/verification-priority2-practical-scope-reduction.md)
for measured source reduction and qualification limits.

Final publication uses source-bound software, target and exact artifact evidence.
See [release readiness](RELEASE.md); previous qualification reports do not
qualify a changed source tree.
