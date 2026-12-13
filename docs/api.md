# Public API

Core uses Vala namespace `ImageKit` and GI `ImageKit-6.0`; GTK uses the same Vala
namespace and GI `ImageKitGtk-6.0`. pkg-config and VAPI names are
`majoris-image-1` and `majoris-image-gtk4-1`. Libraries use SONAME 6. Rebuild
consumers against the current development headers and bindings.

## Sources and views

`ImageSource` wraps a GLib.File or can be constructed asynchronously from bytes or a
stream. `DecoderRegistry.open()` opens a document with optional `DecodeOptions`;
`inspect()` obtains source information. `ImageDocument` exposes dimensions, selected
page or frame, timing, color information and preview pixels. Use `open_page()` or
`open_frame()` for another image in an indexed source. Asynchronous operations
accept cancellables and report errors. DecodeOptions is copied on open, so reusing
or modifying caller preferences does not change an existing document or in-flight
worker request. RAW viewing and conversion develop the original image; thumbnails
may automatically use embedded previews. Keep source data unchanged during processing.

`ImageView.load_source()` and `load_document()` load the original source or document.
File, byte and stream convenience methods are also available. The viewer supports
fit, actual physical-pixel size, custom zoom, pan, basic play/pause and frame/page
navigation. Playback follows original timing and loop metadata. Ctrl+wheel zooms;
ordinary scrolling propagates. `PresentationPolicy.AUTOMATIC` uses HDR when the
presentation stack supports it; `SDR` forces SDR presentation.

`rotate(CropRotation)` applies a quarter turn; horizontal and vertical flips are
separate operations. `capture_image()` captures the original image and orientation,
not the scaled screen texture. `ImageCropView` adds rectangular selection using
`get_region()`, `set_region()` and `constrain_ratio()`; zero ratio means free cropping.
`capture_crop()` returns an immutable ImageCrop with original-resolution geometry.
Use its `render_pixels()` for bounded extraction or pass the crop to
`ImageConverter.convert_crop()` for original-source conversion.
Crop bounds remain integer source-pixel edges through decoding and export; invalid
source bounds are rejected rather than rounded or clamped.

## Conversion

`ConversionOptions(ImageFormat)` is the public output settings contract:

| Setting | Meaning |
| --- | --- |
| dynamic_range | AUTOMATIC, SDR or HDR |
| color_space | SOURCE or SRGB |
| alpha_policy | PRESERVE, COMPOSITE or DISCARD |
| metadata_policy | PRESERVE or REMOVE |
| compression | AUTOMATIC, LOSSLESS or LOSSY |
| sample_depth | AUTOMATIC or compatible explicit precision |
| quality | -1 for default or 1–100 where applicable |
| compression_method | Compatible ordinary method or AUTOMATIC |
| compression_level | PNG -1 for default or 0–9 |
| background | CompositeColor, used for COMPOSITE |

`FormatRegistry.installed_inputs()` and `installed_outputs()` discover installed
capabilities, including independently available TIFF compression methods and
sequence modes. Output identities describe their own installed encoder (Ultra HDR
JPEG is separate from ordinary JPEG); source-aware planning may redirect JPEG
HDR output to the Ultra HDR identity. `plan()` and its source-aware precision, compression, color and
quality queries do not perform additional I/O or guarantee pixel-dependent success.
A plan is not an encoder invocation. Explicit incompatible requests fail.
For JPEG, LOSSLESS requests an original eight-bit SDR JPEG coefficient transform,
with source color, metadata and alpha policy retained. Use a full-image ImageCrop
for quarter turns; cropped, mirrored or imperfect coefficient transforms fail
instead of silently re-encoding. Raster inputs cannot use this mode.

`ImageConverter` is the sole public encoding facade. Its asynchronous methods are:

| Method | Input and selection |
| --- | --- |
| `convert(source, destination, options, scope, cancel)` | Original source; default still or complete document |
| `convert_document(document, destination, options, scope, cancel)` | Selected original page/frame or complete document |
| `convert_crop(crop, destination, options, cancel)` | Captured `ImageCrop`, including rotation and mirrors |
| `convert_pixels(pixels, dynamic_range, destination, options, cancel)` | Immutable canonical pixels |
| `convert_mutable(buffer, destination, options, region, cancel)` | Whole mutable raster or an optional `PixelRegion` |

`scope` defaults to `ConversionScope.SELECTED`; pass `ConversionScope.COMPLETE`
for an existing sequence or collection. Complete conversion must not silently
flatten a sequence. `region` defaults to null (whole raster); `cancel` defaults to
null in each method. Use a separate destination file. All file output uses the
protected conversion path. Crop extraction remains independent of encoding.
Use matching ABI 6 headers, bindings and typelibs.

```vala
var source = new ImageSource (File.new_for_path ("input.png"));
var options = new ConversionOptions (ImageFormat.PNG);
options.dynamic_range = DynamicRangePolicy.SDR;
yield new ImageConverter ().convert (source, File.new_for_path ("output.png"), options);
```

## Drawing and thumbnails

`MutablePixelBuffer(width, height, format, dynamic_range)` creates an editable
raster. Import with `from_document()`, `from_crop()` or `from_pixels()`. Read/write
pixels or packed rectangular regions, fill and clear regions, and capture immutable
snapshots. The four storage layouts are RGBA8, RGBA16, RGBA16F and RGBA32F. Integer
RGB samples use sRGB encoding; floating-point RGB uses linear working RGB. Alpha is
linear. HDR editing needs floating-point storage. PixelColor is canonical straight
alpha linear sRGB regardless of storage. The caller serializes access; writes update
revision and emit changed-region notification. No writable alias to the backing
storage is exposed. Use conditional writes when staging edits against an old revision.

ImageCanvas presents the mutable buffer and emits original-coordinate pointer input,
including pressure when supplied by GDK. The application implements brushes, shapes,
undo and editing commands. GTK widgets are main-context affine.

`ThumbnailGenerator.generate(source, edge, cancel)` returns color-managed SDR PNG
bytes (edge 1–1024). The desktop thumbnailer writes the requested output. The caller
owns cache policy. Media callers can use ordinary canonical pixel buffers; no video
or media-frame timing interfaces are provided.
