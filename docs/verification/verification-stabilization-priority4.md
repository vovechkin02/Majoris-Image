# Stabilization Priority 4 — consumer API simplification

## Scope and implementation

Input: `Majoris-Image-2.0.1-Stabilization-Priority3-Color-Fidelity(1).zip`.
The ordinary image control continues to support every existing viewing and
conversion format. This revision changes consumer orchestration, not pixel
processing, the codec inventory or professional authoring compatibility.

- `ExportOptions.for_destination()` infers the canonical encoder from the
  destination basename and the existing identifier/alias catalog, with
  case-insensitive extensions and explicit APNG normalization. It performs no
  destination access. Missing, empty or unknown extensions fail before worker
  dispatch. Explicit settings can still select a different format regardless of
  the name. Existing `new ExportOptions()` and `for_conversion()` behavior is
  retained.
- An explicit boolean argument permits SDR conversion. The new
  `set_composite_background()` helper validates all encoded-sRGB components
  before updating the request and delegates to the existing linear compositing
  policy. No new HDR, color, alpha or metadata conversion implementation is
  introduced.
- Ordinary single-destination Core methods accept omitted or null options,
  which select the same fidelity-first policy. Explicit requests retain the
  original behavior. Multi-destination batches still take explicit options.
- `encode_complete_document()` routes a still, animated source or multipage
  document through the corresponding existing encoder. It does not silently
  extract a still when the destination cannot encode the whole sequence.
- `ImageView.export_still()` captures the presented frame/page and view
  rotation/mirroring before yielding. The original source remains authoritative;
  zoom, pan and display tone mapping are not saved. Empty/external/preview-only
  states are rejected. `CropEdit.export_still()` and `MediaEdit.export_still()`
  use their retained original source and recipe, independently of later navigation.
- Existing source verification, cancellation, worker validation, resource
  limits and publication paths remain authoritative. The catalog, all existing
  encoder format descriptors, decoder implementations, native codecs, worker
  protocol, dependencies and baseline ABI inventories are unchanged. Added
  APIs are additive; nullable options do not alter the C parameter types of
  existing async methods.

## Regression coverage

The existing installed-encoder suite checks destination inference for all 34
catalog identifiers and advertised aliases, mixed-case names, APNG, a GIO URI,
invalid extensions, explicit SDR selection, atomic background validation and
unchanged legacy defaults. Existing Core and cross-format tests exercise
inferred media and crop exports, background compositing with numeric comparison,
and full multipage conversion. The consumer workflow tests retained media and
image crops, HDR preservation, canceled export, displayed-frame rotation,
complete timed APNG conversion, sequence timing and loop count, rejection of
incompatible sequence targets, and empty-view rejection without replacing a
valid destination. The installed GI test verifies the additive consumer API.
No existing suite has been disabled, and the Meson suite inventory is unchanged.

## Executed checks

- Python release-policy suite: 81 tests passed.
- Declaration documentation: 927 Vala, 310 Python, 409 native headers and 1,096
  native definitions documented (2,742 of 2,742).
- Archive comparison: no original entries removed; native codecs, worker and
  decoder sources, format catalog, ABI baselines, build/dependency files and
  test registrations byte-identical to input. Existing archive Unix modes are
  preserved, including packaging and installed-consumer executables.
- Full Vala/native compilation, GTK/GI tests and Debian package build were not
  executed: the local environment does not provide the target build toolchain.
  Source-level compatibility is not a replacement for the installed ABI check.

## Remaining qualification

The original 85/88 Codex result is historical; Priority 3's three regression
corrections still require a fresh full build/test run. Run the existing 88
suites, installed-consumer and GI checks, ABI verification and Debian package
qualification in the target environment. Generic Glycin ICC attestation,
wide-gamut SDR sequence staging, hardware HDR verification and measured
performance limitations remain as documented in earlier reports. Unsupported
HDR/alpha/range/sequence combinations and resource-budget violations still
fail explicitly. No unsupported format conversion is claimed to work simply
because a destination extension is recognized.
