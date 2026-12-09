# Integrating ImageKit into applications

For new 0.1 consumers see [the typed API](api-0.1.md). The examples below
cover the legacy ABI 2 compatibility surface; do not extend specialist paths.

Use the installed ABI 2 libraries and worker from the same five production
Debian packages. This guide describes integration responsibilities, not results
from the actual Photos, Files, Paintbrush, or Media repositories. The installed example
consumers exercise representative workflows; the real applications must be
qualified separately on the target system.

## Build and deployment

Install `libmajoris-image-dev`, `libmajoris-image2`,
`libmajoris-image-gtk4-2`, `majoris-image-worker`, and
`majoris-image-thumbnailer` from the same tested release. The development
package provides the VAPI, headers, pkg-config descriptors, and GIR files;
the runtime libraries supply the corresponding GI typelibs.
Do not copy native codecs or the worker into an application repository, or
set `MAJORIS_IMAGE_WORKER` to an in-tree worker in production.

Use `dependency('majoris-image-1', version: '>=2.8.0')` in a Core-only Meson
consumer and `dependency('majoris-image-gtk4-1', version: '>=2.8.0')` for GTK
consumers. The pkg-config names are retained for compatibility; the libraries
have SONAME 2. The GI namespaces are `ImageKit-2.0` and `ImageKitGtk-2.0`.
Verify discovery with:

```sh
pkg-config --modversion majoris-image-1 majoris-image-gtk4-1
```

For a Vala consumer, use the corresponding `--pkg` name. Vala GTK classes
remain in the `ImageKit` namespace. Register `ImageView` or `ImageCropView` before constructing its GtkBuilder object. See
[public API](api-2.md) for exact types, ownership, and error contracts.

## Photos: viewing, saving and cropping

Keep the viewer on the GTK main context. Load through `load_file()` or
`load_source()` and handle errors from the asynchronous operation. Use the
viewer’s ready state and selected document when enabling Save As. Never save
the preview texture, which may be downsampled or tone-mapped for the monitor.

```vala
// Inside an asynchronous consumer method on the GTK main context.
yield view.load_file (source, null, cancel);
yield view.export_still (destination, null, cancel);
```

For a rectangular crop, use the crop widget's original pixel coordinates.
The captured edit owns an independent recipe and retains the source, so
navigating the viewer does not change the pending export:

```vala
yield crop.image_view.load_file (source, null, cancel);
crop.set_crop (x, y, width, height);
var edit = crop.capture_edit ();
yield edit.export_still (destination, null, cancel);
```

For complete animation or collection conversion (rather than the displayed
frame or page), open the document and use `encode_complete_document()`.
Before committing a Save As dialog, inspect `plan_complete_document()` if the
application needs to report the negotiated representation. It is a capability
plan, not a measured per-pixel gamut analysis.

```vala
var options = ExportOptions.for_destination (destination);
var encoder = new EncoderRegistry ();
var plan = encoder.plan_complete_document (document, options);
// Present the negotiated settings if useful, then export with the request.
yield encoder.encode_complete_document (document, destination, options, cancel);
```

An incompatible destination must produce an explicit error. Offer a supported
format or ask the user to authorize SDR conversion or alpha compositing; do
not retry with silent fidelity loss. See [format coverage](format-scope.md)
and [metadata policies](metadata-preservation.md) for the remaining limits.
The installed `photos-viewer.vala` example exercises the consumer workflow.

## Files: previews and thumbnails

Use one reusable view per preview surface, bounded preview options, and a
headless `ThumbnailService` for thumbnails. The control supplies cancellation
and invalidation; the host must also discard results belonging to an obsolete
selection (including callbacks that arrive after the preview is closed).

```vala
var options = new DecodeOptions ();
options.preview_size = 256;
options.allow_regions = false;
options.raw_preview_only = true;
view.scroll_zoom_mode = ScrollZoomMode.CONTROL;
yield view.load_file (selected_file, options, cancel);
var thumbnail = yield new ThumbnailService ().generate (
    new ImageSource (selected_file), 128, cancel);
```

Own a cancellable for each selection, cancel it when the selection changes,
and call `view.clear()` when the preview is no longer needed. Treat a
canceled request differently from an unsupported or corrupt image. Keep
thumbnail generation bounded; do not launch an unbounded job per directory
entry. A RAW embedded preview is not an original-resolution developed export.
The installed `files-preview.vala` example exercises rapid selection,
thumbnail generation, and canceled-request handling.

## Paintbrush: mutable raster and canvas

Use `ImageCanvas` with a caller-owned `MutablePixelBuffer` on the GTK owning
context. Convert the decoded original-resolution pixels to the selected storage
format; integer formats are SDR-only and HDR requires floating-point storage.
Use the typed `pointer_input` signal for original-pixel input. Brushes, stroke
interpolation, compositing choices and history are owned by the application.
Handle dirty notifications and take an immutable snapshot before asynchronous
saving. Presentation fallback must never change the snapshot's dynamic range.

```vala
var buffer = new MutablePixelBuffer (320, 240, PixelFormat.RGBA8);
var canvas = new ImageCanvas ();
canvas.buffer = buffer;
buffer.set_pixel (10, 10, PixelColor (1, 0, 0, 1));
var snapshot = buffer.snapshot ();
var options = new ConversionOptions (ImageFormat.PNG);
yield new ImageConverter ().convert_pixels (snapshot, buffer.dynamic_range,
    destination, options);
```

The installed `image-canvas.vala` example illustrates the input boundary. The
installed consumer tests exercise actual texture readback at scale 1 and 2,
mutable-buffer snapshots and typed HDR-to-SDR export. Real Paintbrush workflows
and stylus hardware require separate target evidence.

## Media: companion discovery and still-frame exchange

Use [Media interoperability](media-interoperability.md) for Motion Photo and
Live Photo companion validation and the complete decoded-frame contract.
Media remains responsible for video/audio decoding, playback and timing.
ImageKit accepts immutable, oriented native-endian float32 straight-alpha
linear sRGB RGBA frames, with HDR reference white at 203 nits. The producer
must perform required YUV/range, transfer, gamut, orientation and alpha
conversion before supplying a `MediaFrame`. Supply the producer-declared HDR
state and original timestamps; do not infer HDR solely from pixel maxima.

```vala
var frame = new MediaFrame (pixels, hdr, timestamp_us, duration_us);
yield crop.load_media_frame (frame, 4096, cancel);
crop.set_crop (x, y, width, height);
var edit = crop.capture_media_edit ();
yield edit.export_still (destination, null, cancel);
```

For file-backed frames, use `MediaFrameSource` and `load_media_source()`
instead. Do not convert the displayed monitor texture back to image pixels.
Retain the captured edit until export completes; it does not own a video
session.

## Integration acceptance

Run the existing installed consumer suite first on a disposable Debian runner:

```sh
python3 tests/release/installed_consumers.py /absolute/path/build/tests/large.tiff
python3 tests/release/installed_consumers.py --gainmap
```

Then build the actual applications with their own build instructions and the
installed candidate packages. Test original-resolution export, color and HDR,
rapid navigation, thumbnails, metadata, and actual decoded Media frames. Use
[the target qualification record](target-qualification.md) to capture real
application revisions and mapped libraries before recording observations.
Each recapture resets that application's observations and performance samples;
repeat its workflows before qualifying the new capture. Keep raw measurement
logs outside the source tree. Physical display and GPU measurements are
separate requirements. A passing installed example does not qualify an actual
application or monitor.
