# Priority 3 — Explicit export policies

Baseline: `Majoris-Image-2.0.1-Priority2-Cross-Format-Export(1).zip`.
Engineering standard: v1.8; the repository copy matches the supplied standard.

## Implementation

- `ExportOptions` adds dynamic range, transparency and three normalized sRGB
  background components. Existing callers retain the legacy range switch and
  codec-specific alpha behavior by default. All settings are snapshotted.
- `EncoderFormat` validates range-specific sample depth, profile, compression
  and gain-map combinations. Zero depth selects the highest supported target
  depth, or codec-defined gain-map precision. It does not infer source depth.
- Explicit preservation resolves against the source decoder's range
  classification. The worker checks the resolved mode before applying render
  transforms. An unsupported mode is rejected, not silently converted.
- Explicit HDR-to-SDR source-profile requests use sRGB and the existing tone
  mapper. Floating-point HDR paths retain linear sRGB; gain-map paths use the
  native Rec.2020 input. No new direct PQ/HLG encoder or inverse tone mapper
  is introduced.
- Transparency policy uses lazy linear-light composition, after resizing
  and tone mapping, with a caller-selected background. Strict preservation
  checks opacity when the chosen format cannot preserve continuous alpha.
  Native and fallback exports share the same processing path.
- The catalog remains schema version 1 with additive sample-type, profile,
  automatic-bit-depth, and continuous-alpha fields. Legacy worker requests
  remain version 1; explicit policies use version 2, which older workers
  reject. Export failures retain their error category without triggering
  source-decoder fallback. The existing pin, output limits, cancellation,
  metadata handling boundaries and publication transaction remain in place;
  HDR TIFF also uses the existing metadata filter for filtered requests.

## Compatibility and limitations

The public `EncoderRegistry.encode()` signature and existing properties are
preserved. Five properties are additive; compiled ABI/GIR/VAPI verification
remains outstanding. Previously unrecognized tone/metadata/profile values and
incompatible HDR profile requests now fail static validation. JPEG coefficient
transforms retain their separate legacy-range and legacy-alpha contract.
Gain-map precision is codec-defined, and explicitly requested gain-map modes
require zero depth. The automatic alpha policy conservatively composites for
GIF and JP2; legacy codec behavior is unchanged. Neither target precision nor
an HDR container guarantees new source detail or physical HDR display.
Priority 2's full-resolution fallback limits and source metadata limitations
remain unchanged. Selected-frame/page export, crop and frame-selector widgets,
and animated format export remain subsequent priorities.

## Verification performed

- All 68 existing Python release-policy and diagnostic tests passed.
- All 29 Python files parsed with Python AST; both shell scripts passed syntax
  checks.
- Declaration-documentation checker: Vala 502/502; Python 277/277; native
  headers 46/46; native definitions 142/142 recognized declarations documented.
- Existing ABI baseline symbol files remain byte-identical. This is a source
  check, not a compiled ABI result.
- Existing catalog, headless Core, cross-format and worker protocol native
  tests were extended. No additional test registration or benchmark workload
  was added.
- Meson, valac and required GNOME/libvips development dependencies are absent
  in the editing environment. Native compilation, native test execution,
  codec output verification, compiled ABI and runtime performance are not run.

## Native acceptance

On Debian 13, build both Glycin profiles and run the existing unit,
integration and security suites. Run the focused tests documented in
`docs/TESTING.md`. Confirm native HDR/SDR and transparent-image outputs,
explicit mode rejection, fallback compositing and worker compatibility.
Verify generated C/Vala/introspection consumers and ABI before release.
No additional performance campaign is required unless measurements identify
an export regression.
