# Majoris-Image

Majoris-Image is a GLib image library with GTK 4 widgets for viewing, cropping,
rotation, conversion, thumbnailing and pixel manipulation. The application owns
drawing tools, editing commands and thumbnail caching.

The current source version is 0.1.62. The shared libraries use SONAME 6 and the
introspection namespaces are `ImageKit-6.0` and `ImageKitGtk-6.0`.

## Image operations

- `ImageView` displays SDR and HDR images, honors animation timing and navigates frames and pages. It supports fit, actual size, zoom, pan and typed quarter-turn rotation.
- `ImageCropView` selects a `PixelRegion` in original image coordinates. The same integer rectangle and typed orientation drive crop extraction, including native and fallback decoding.
- `ImageCanvas` displays mutable pixels using bounded dirty-tile updates and
  reports original-coordinate pointer and stylus input. Editable storage uses RGBA8, RGBA16, RGBA16F or RGBA32F; RGB-only source formats remain supported.
- `ImageConverter` converts selected images and compatible complete animations
  or multipage documents. `ConversionOptions` controls ordinary output settings, including automatic, SDR
  or HDR output. `FormatRegistry` provides installed and source-aware capabilities.
- `ThumbnailGenerator.generate` returns a bounded color-managed PNG. The desktop
  thumbnailer writes the requested output. Cache lookup and publication policy
  belong to the caller.

The encoder catalog covers JPEG, PNG, TIFF, WebP, GIF, BMP, QOI, TGA, ICO, ICNS,
Ultra HDR JPEG, AVIF, HEIF, JPEG XL, OpenEXR, Radiance HDR, PFM, DDS, KTX, KTX2,
ASTC, PBM, PGM, PPM, PAM, PCX, XBM, XPM, WBMP, Farbfeld, JPEG 2000, J2K, PSD and
PSB. Readers also handle SVG, SVGZ and supported camera RAW formats. Actual
availability and accepted settings depend on the installed codec stack and
source image. OpenEXR output is a selected RGB/RGBA scanline raster; existing
multichannel, multipart and tiled sources remain readable. JPEG 2000 output
uses ordinary unsigned samples; PFM output uses the ordinary RGB floatmap.
TIFF output uses ordinary strips. ICO, ICNS, DDS, KTX and KTX2 encode selected
images, not source collections. DDS, KTX and KTX2 use ordinary SDR or floating-point HDR output, and raw ASTC uses a fixed 4-by-4 footprint. Existing specialist source layouts remain readable.

The canonical pixel representation is straight-alpha linear sRGB RGBA float32.
ICC transforms and source color provenance are carried through display,
cropping and conversion. SDR tone mapping uses one automatic curve. RAW
documents are developed at original resolution; thumbnailing automatically tries
the embedded preview. HDR output and metadata retention depend on what the
selected destination can represent. See [color and metadata fidelity](docs/color-management.md)
and [ordinary codec settings](docs/formats.md).

Viewer playback follows the source loop count and frame timing. Ctrl+wheel zooms
without intercepting ordinary scrolling. Crop and canvas controls have no
composition-guide or pixel-grid policy. Use `capture_image()` or `capture_crop()`
to retain an original-resolution selection, then pass it to `ImageConverter.convert_crop()` for conversion.
Source and document conversion select a still or complete document through
`ConversionScope`; mutable conversion accepts an optional pixel region. The development API deliberately removes retired widget and storage members
without aliases; matching packages are required.

## Build and test

Use Meson, Ninja, Vala, C and C++ compilers, GLib, GTK 4, Bubblewrap and the
development dependencies listed in [Debian control](debian/control). Enable
the provisioned codecs, extended GTK tests and introspection for a production
verification build.

```sh
meson setup build -Dextended_tests=true -Dglycin=enabled -Dsequence=enabled \
  -Dultrahdr=enabled -Dintrospection=enabled
meson compile -C build
meson test -C build --print-errorlogs
meson test -C build --benchmark --suite performance --print-errorlogs
```

Build and test the packages in a disposable, provisioned Debian environment
using `sh tests/release/qualify-debian.sh --candidate build`. The installed
packages supply C headers, Vala bindings, GIR files and typelibs. See
[packaging](docs/release.md) and [test configuration](docs/testing.md).

Source images are processed in isolated workers. Source-identity checks,
bounded allocation and transport, cancellation, worker timeouts and atomic
output publication protect the normal image workflows.

[Contributing](CONTRIBUTING.md) · [Engineering Standards v1.8](docs/engineering-standards-v1.8.md)

[Public API](docs/api.md) · [Architecture](docs/architecture.md) · [Formats](docs/formats.md)

Run the source-only checks with `python3 -m unittest discover -s tests/release -p 'test_*.py'`
and `python3 tests/release/check_source_docs.py`. Native, GTK and installed
qualification requires the provisioned build environment.
