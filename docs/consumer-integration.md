# Integrating Majoris-Image

Use the matching ABI 3 runtime libraries, worker, development package and
thumbnailer. Install `libmajoris-image3`, `libmajoris-image-gtk4-3`,
`libmajoris-image-dev`, `majoris-image-worker` and `majoris-image-thumbnailer`.
Meson consumers use `dependency('majoris-image-1', version: '>=3.0.0')` for
Core and `dependency('majoris-image-gtk4-1', version: '>=3.0.0')` for GTK.
Rebuild consumers against ABI 3; do not mix libraries and worker versions.

The [typed API](api-0.1.md) documents ownership, properties and asynchronous
operations. The [migration guide](abi3-migration.md) lists retired interfaces.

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

Use `ThumbnailGenerator` or the registered desktop thumbnailer. Standard
thumbnail cache lookup and publication belong to the desktop infrastructure;
private arbitrary-size previews use the bounded preview cache. Use `ImageView`
for full-resolution previews, including HDR. Cancel work when a file selection
changes. Do not register a second independent image decoder.

## Paintbrush

Bind an `ImageCanvas` to a `MutablePixelBuffer`. The host owns tools and undo
history, handles the canvas pointer signal, and commits validated pixel/region
writes. Import original-resolution pixels with `MutablePixelBuffer.from_document()`
or `from_crop()`. Save with `ImageConverter.convert_mutable()` or
`convert_mutable_region()`; a full float32 snapshot is not required. See
[large raster limits](large-raster.md).

## Media

Pass canonical still pixels, not a video timeline or motion-photo container,
to image conversion. See [image and Media interoperability](media-interoperability.md).

## Qualification

Installed example consumers test representative APIs; they do not prove actual
application integration. Rebuild all consumers and verify the workflows on the
target desktop. See [testing](TESTING.md) and [release](RELEASE.md).
