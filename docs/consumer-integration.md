# Integrating Majoris-Image

Use the matching ABI 4 runtime libraries, worker, development package and
thumbnailer. Install `libmajoris-image4`, `libmajoris-image-gtk4-4`,
`libmajoris-image-dev`, `majoris-image-worker` and `majoris-image-thumbnailer`.
Meson consumers use `dependency('majoris-image-1', version: '>=4.2.0')` for
Core and `dependency('majoris-image-gtk4-1', version: '>=4.2.0')` for GTK.
Rebuild consumers against ABI 4; do not mix libraries and worker versions.
The GTK runtime and thumbnailer now depend on the exact Debian Core version;
Core already requires the exact worker version. Install the five packages as
one coordinated update.

The [typed API](api-0.1.md) documents ownership, properties and asynchronous
operations. The [scope guide](abi4-scope.md) lists retired interfaces.

## Photos

Keep widgets on the GTK main context. Use `ImageView.load_file()` to display an
image, `seek_frame()` and `set_page()` for navigation, and `selected_document`
for a selected-frame or page export. The host supplies its own menus, dialogs,
filmstrip and timeline if needed. Use `ImageCropView.capture_crop()` for an
original-resolution crop. Do not encode a downsampled or display-tone-mapped
preview instead of the original.

```vala
var selection = crop.capture_crop ();
var settings = new ImageKit.ConversionOptions (ImageKit.ImageFormat.PNG);
yield selection.export_to (destination, settings, cancel);
```

## Files and desktop

Use `ThumbnailGenerator.get_desktop()` for library-managed standard thumbnails
of original local files. It handles exact and larger-tier reuse and safe
publication. `lookup_desktop()` is an exact-tier, decode-free lookup; hosts
that own publication can use the registered thumbnailer or `generate_desktop()`.
Use `generate()` for private arbitrary-size previews, including staged streams,
and `ImageView` for full-resolution previews, including HDR. Cancel work when
a file selection changes. Do not register a second independent image decoder.

```vala
var source = new ImageKit.ImageSource (file);
var generator = new ImageKit.ThumbnailGenerator ();
var png = yield generator.get_desktop (
    source, ImageKit.ThumbnailSize.NORMAL, cancel);
```

Do not assume a cache hit proves that the original is unchanged beyond the
donor's timestamp and optional stronger stamp. Cache unavailability can still
return an uncached PNG. The Files example exercises both shared and private APIs;
installed package qualification also runs the full cross-process cache suite.

## Paintbrush

Bind an `ImageCanvas` to a `MutablePixelBuffer`. The host owns tools and undo
history, handles the canvas pointer signal, and commits validated pixel/region
writes. Import original-resolution pixels with `MutablePixelBuffer.from_document()`
or `from_crop()`. Save with `ImageConverter.convert_mutable()` or
`convert_mutable_region()`; a full float32 snapshot is not required. Use
`color_provenance` to surface uncertain fallback color interpretation without
promoting it to verified source color. Canvas `presentation_sample_step`
reports presentation-only resolution; input and export remain in original
pixel coordinates. See
[large raster limits](large-raster.md).

## Media

Pass canonical still pixels, not a video timeline or motion-photo container,
to image conversion. See [image and Media interoperability](media-interoperability.md).

## Conversion dialogs

Use `FormatRegistry.installed_outputs()` for installed format availability.
After opening the source, query the `ImageConverter` source-aware precision,
compression, quality, and color-space methods with the selected document,
current `ConversionOptions`, and the intended selected or complete scope.
Requery after changing dynamic range or compression policy; these choices
are not independent. Perform `plan()` before committing the destination.
A valid plan is not a guarantee that every pixel or source metadata can be
represented; propagate conversion errors and keep existing destinations intact.

## Qualification

Installed example consumers test representative APIs; they do not prove actual
application integration. Rebuild all consumers and verify the workflows on the
target desktop. See [testing](TESTING.md) and [release](RELEASE.md).

For 0.1.34, installed qualification also exercises the public editable metadata
contract after source deletion, the full standard codec matrix and large PNG
compression diagnostics, and GI conversion capability methods. Use the
[candidate qualification profile](RELEASE.md#independent-candidate-qualification)
when the licensed corpus or publication identity is not ready. These consumer
regressions are not evidence that the actual applications have been integrated.

Starting with 0.1.39, application integration can be recorded against the
exact candidate packages before the release owner's identity and licensed
corpus are ready. Follow [candidate application integration](target-qualification.md#candidate-application-integration).
The application-only record requires all four real application workflows and
measured latency and host-memory budgets. It does not qualify publication,
physical display or GPU performance. Rebuild and repeat the required target
checks against the exact formal release packages after publication inputs
change the source fingerprint. Do not copy successful records between profiles.

## 0.1.43 installed HDR and evidence closure

Both installation cycles compile the public editable metadata regression with
JSON-GLib and use an independently encoded Rec.2020 PQ PNG carrying static HDR
metadata. The test imports pixels, deletes the source, edits the raster and
checks mastering retention, recalculated light measurements, optional metadata
removal, subsequent preservation and required HDR signaling. The existing
installed matrix includes the rational APNG/JXL/HEIF/AVIF timing round trip.
The candidate worksheet additionally retains and revalidates the original
software qualification and installation logs. Actual app repositories and
physical target observations remain required; installed examples are not a
substitute for integration.
