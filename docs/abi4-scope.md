# ABI 4 standard-conversion scope reduction (0.1.29)

This is a pre-integration breaking release. The installed public conversion
surface consists of `ImageConverter` and `ConversionOptions`, with typed
format, range, alpha, metadata, color, sample depth and applicable quality
and compression method. `ImageCrop` provides orthogonal geometry and
`ImageView.export_image()` exports the current image. No consumer migration
adapter is needed. `DecodeOptions.tone_policy` replaces the string property.
The private worker rejects retired arbitrary-angle, HLG and ICC authoring
fields. Source-driven HLG interpretation remains necessary for fidelity.

Core and GTK use SONAME 4, library 4.0.0, GIR versions 4.0 and corresponding
runtime package names. The development pkg-config names remain unchanged.
The ABI 4 inventory requires the retained typed APIs and rejects the retired
public types and methods. ABI 2 and 3 symbol lists are historical.

The build creates a non-installed private test library from the same Core
sources for deep codec regressions. Existing private codec selectors and
some authoring-only worker paths have not been completely removed; they
are not a compatibility promise or supported application interface. Their
physical removal requires additional focused codec review. All existing
encoder identities and native decoding functionality remain registered.

Source policy tests do not establish that the changed Vala visibility,
private test target, generated bindings or ABI checks compile successfully.
Run full qualification before release. See [standard options](standard-conversion-options.md).

Version 0.1.31 removes manual sequence timing and JPEG XL tone authoring from the processing contract. The former export GObject is located in `tests/private-core/` and is not built into the production library or worker. See [Authoring retirement](authoring-retirement.md).
