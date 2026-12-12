# Physical authoring retirement (0.1.31–0.1.40)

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

## 0.1.40: portable samples, textures and gamut selection

The baseline is the nested Codex-qualified 0.1.39 source archive.

- Deleted the custom portable-sample writer and its header, native build entry,
  and private arbitrary MAXVAL and binary PAM authoring selectors. Ordinary
  portable image encoding remains. Existing portable source decoding is not
  removed; independent PGM/PPM sources exercise nonstandard sample maxima.
- Deleted both native generated-mipmap algorithms, including their sampling
  helpers and entry points. Fixed per-level texture fixtures replace generated
  output regressions. Existing levels and block decoding remain supported.
- Removed custom cube/mip geometry requests from the Vala planner, worker
  capability catalog and native collection bridge. Ordinary equal-size array
  encoding and source decoding remain. Native staged geometry routines are
  still used by the low-level texture fixture tests.
- Removed the manually selectable HDR gamut policy from the typed settings,
  test adapter and serialized requests. The production encoder uses the
  existing reject policy. Older requests carrying the field are rejected;
  native low-level gamut alternatives remain outside this selector path.
- Migrated the external-image crop regression to installed public API types and
  stopped recompiling two native texture units for fixture-only authoring.

No public parameters or format identities were added or removed. Use matching
library and worker packages. Compiled regression and ABI verification are
required; Python policy and source-documentation checks alone cannot certify
codec behavior.

## Remaining physical scope reduction

Manual mastering-display and content-light settings remain in private
conversion and native paths. Their removal requires separating automatic
source metadata and output measurements from explicit authoring. Native
fixture geometry writers, block selectors, specialist TIFF layouts, and some
independent gain-map fixture authoring remain. The native source-channel copy
is a source-preservation path, not the deleted named-plane assembly writer.
The non-installed duplicate Core target and test-only ExportOptions adapter
are still used by private regression callers. This release does not claim
complete physical removal of those paths. All 34 encoder identities remain
registered and the source ABI 4 inventory is unchanged.
