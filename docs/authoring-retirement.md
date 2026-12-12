# Physical authoring retirement (0.1.31–0.1.35)

## Scope

This pre-integration component does not need legacy public API compatibility.
The standard conversion contract remains in [Standard conversion options](standard-conversion-options.md).
The source is based on the correctly packaged Codex 0.1.30 distribution.

## Removed processing paths

- Removed the sequence timing enum, manual loop count, constant frame duration,
  and rounding policy from encoder settings and staging. The actual source loop
  count and exact duration are used; unrepresentable delays fail explicitly.
- Removed explicit JPEG XL minimum luminance, linear threshold, and relative
  threshold settings from Vala, the worker dispatch and worker capability
  catalog. Version 22 and those retired fields are rejected. Ordinary JPEG XL
  SDR/HDR encoding and native metadata decoding are retained. The unused native
  sequence bridge wrapper and its Vala declarations were removed.
- Replaced the production export GObject with direct serialization of typed
  settings. The encoder field parser checks JSON scalar types, integer width,
  finite numbers and retired field names. Outer request validation and existing
  selection/version checks remain. The `ExportOptions` class is now a
  non-installed test adapter, outside the production build source list.

## Verification

The security protocol test now covers malformed scalar fields and rejected
retired authoring settings; sequence tests compare output durations and loop
counts against the source. Ordinary JPEG XL pixel round-trip assertions remain.
The native codec and source metadata regression fixtures remain intact.

## 0.1.35: native authoring removal

The baseline for this revision is the nested, correctly packaged Codex-tested
0.1.34 source distribution. The following authoring implementations have now
been deleted, rather than merely hidden from the installed API:

- Native JPEG XL still and animation tone-authoring entry points, forwarding
  wrappers, additional sample loops and explicit metadata verification helpers.
  Ordinary intensity targets are still derived by the existing encoder, and
  the decoder still reads original tone metadata.
- Configurable output reference white and peak luminance in the typed settings,
  test adapter, worker serialization, validation and capability catalog. The
  encoder uses the existing 203-nit working reference white and transfer-defined
  PQ (10,000 nits) and HLG (1,000 nits) ceilings. The decoder still interprets
  source-specific white luminance and transfer metadata. The worker rejects
  retired fields rather than ignoring them. Use a matched library and worker;
  older private requests containing those fields are intentionally incompatible.
- Native OpenEXR named-plane collection assembly and generated mipmap/ripmap
  authoring, including selectors, validation, staging, catalog advertisement and
  worker dispatch. Ordinary scanline and single-level tiled encoding and
  decoding existing auxiliary channels and resolution levels remain available.
- The native configurable OpenEXR reference-white writer. New OpenEXR files use
  the fixed working white; externally generated files with other white values
  are still read and normalized correctly.

The independent libjxl and OpenEXR test fixtures replace authoring-only test
setups, so decoding assertions do not depend on the retired production writers.
The remaining ordinary encoding and sequence tests are retained. These native
and Vala tests require the full compiler and dependency environment.

## Remaining physical scope reduction

Manual mastering-display and content-light settings and manual HDR gamut
choices still exist in the private conversion and native paths. Their removal
requires preserving and testing automatic source metadata and measured output
light independently. Other remaining private storage selectors include source
channel copying, custom texture block and cube/array layouts, portable sample
maxima and specialist TIFF layouts. The remaining native source-channel copy
is a source-preservation path, not the deleted named-plane assembly writer.
The non-installed duplicate Core test target and test-only ExportOptions
adapter are still needed by the retained private regression callers. Further
removal is outstanding. No new public parameters have been introduced. All 34
encoder identities remain registered; the ABI 4 public inventory is unchanged
in source. Full compiled verification is required before release.
