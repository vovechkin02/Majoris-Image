# Majoris-Image

Majoris-Image is a GLib image library with GTK 4 widgets for viewing, cropping,
rotation, conversion, thumbnailing and pixel manipulation. The application owns
drawing tools, editing commands and thumbnail caching.

The current source version is 0.1.43. The shared libraries use SONAME 5 and the
introspection namespaces are `ImageKit-5.0` and `ImageKitGtk-5.0`.

## Image operations

- `ImageView` displays SDR and HDR images and navigates frames and pages.
- `ImageCropView` selects a rectangle in original image coordinates.
- `ImageCanvas` displays mutable pixels using bounded dirty-tile updates and
  reports original-coordinate pointer and stylus input.
- `ImageConverter` converts selected images and compatible complete animations
  or multipage documents. `ConversionOptions` controls ordinary output settings.
- `ThumbnailGenerator.generate` returns a bounded color-managed PNG. The desktop
  thumbnailer writes the requested output. Cache lookup and publication policy
  belong to the caller.

The encoder catalog covers JPEG, PNG, TIFF, WebP, GIF, BMP, QOI, TGA, ICO, ICNS,
Ultra HDR JPEG, AVIF, HEIF, JPEG XL, OpenEXR, Radiance HDR, PFM, DDS, KTX, KTX2,
ASTC, PBM, PGM, PPM, PAM, PCX, XBM, XPM, WBMP, Farbfeld, JPEG 2000, J2K, PSD and
PSB. Readers also handle SVG, SVGZ and supported camera RAW formats. Actual
availability and accepted settings depend on the installed codec stack and
source image.

The canonical pixel representation is straight-alpha linear sRGB RGBA float32.
ICC transforms and source color provenance are carried through display,
cropping and conversion. HDR output and metadata retention depend on what the
selected destination can represent. See [color and metadata fidelity](docs/automatic-fidelity.md)
and [ordinary codec settings](docs/standard-conversion-options.md).

## Build and test

Use Meson, Ninja, Vala, C and C++ compilers, GLib, GTK 4, Bubblewrap and the
development dependencies listed in [Debian control](debian/control). Enable
the provisioned codecs, extended GTK tests and introspection for a production
verification build.

```sh
meson setup build -Dextended_tests=true -Dglycin=enabled -Dsequence=enabled   -Dultrahdr=enabled -Dintrospection=enabled
meson compile -C build
meson test -C build --print-errorlogs
meson test -C build --benchmark --suite performance --print-errorlogs
```

Build and test the packages in a disposable, provisioned Debian environment
using `sh tests/release/qualify-debian.sh --candidate build`. The installed
packages supply C headers, Vala bindings, GIR files and typelibs. See
[packaging](docs/RELEASE.md) and [test configuration](docs/TESTING.md).

Source images are processed in isolated workers. Source-identity checks,
bounded allocation and transport, cancellation, worker timeouts and atomic
output publication protect the normal image workflows.

[Contributing](CONTRIBUTING.md) · [Engineering Standards v1.8](docs/engineering-standards-v1.8.md)
