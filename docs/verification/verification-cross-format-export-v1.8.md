# Priority 2 — Full-resolution cross-format export

Baseline: `Majoris-Image-2.0.1-Priority1-Encoder-Capabilities(1).zip`.
Engineering standard: v1.8; repository copy matches the supplied standard.

## Implementation

- Existing `EncoderRegistry.encode()` now retries eligible native source-stage
  failures through the existing sandboxed Glycin adapter. An additive stage
  marker in the version-1 worker error envelope distinguishes source failures
  from encoder failures. Legacy categories remain unchanged.
- The original native source descriptor stays pinned throughout the transaction.
  Fallback stages the pinned inode via procfs, rather than reopening an
  untrusted source pathname. Source validation and destination publication
  retain the existing transaction. Remote staging retains existing GIO limits.
- Private full-resolution Glycin decoding uses edge zero; public preview size
  constraints are unchanged. The MIF1 reader and writer share the 16,384-axis
  and 16,777,216-pixel limits. Oversized fallback output fails explicitly.
- The `export-buffer` worker operation applies the existing render and encode
  engines to validated linear RGBA samples, without a second image decoder or
  an additional Core codec dependency. The original image is never rewritten.
- Render and export options are snapshotted before asynchronous work. JPEG
  coefficient transforms remain distinct from pixel-based cross-format export.
- Conditional still GIF and JP2 output use explicit libvips saver availability.
  GIF is palette SDR output; JP2 accepts 8/16-bit SDR and quality/lossless
  compression controls. Catalog version 1 is retained with two appended entries.

## Scope and limitations

Native exports retain their existing full-resolution route and resource limits.
Fallback exports are bounded by the existing pixel-buffer contract, not a
promise of arbitrarily large images. Glycin precision and color validation are
not relaxed. MIF1 does not carry original metadata, ICC profiles, or animation
information; fallback uses the working color state, and source metadata is
omitted. HDR/SDR and alpha policy extensions, selected pages/frames, interactive
crop, and sequence encoding remain subsequent priorities. Other read-only
formats are not advertised as output encoders without an implemented path.

## Verification performed

- 68 existing Python release-policy and diagnostic tests passed.
- Python AST parsing passed for the source tree.
- Source-documentation checker: Vala 484/484; Python 277/277; native headers
  46/46; native definitions 142/142 recognized declarations documented.
- Existing ABI baseline symbol lists are unchanged. No new public API
  declaration is intended; compiled ABI, VAPI and GIR checks are not run.
- Added one Meson integration test, one case in the existing Glycin native
  unit executable, and source-stage assertions in the existing protocol test.
  No benchmark additions. Tests are documented in `docs/TESTING.md`.
- Meson, valac and required GLib/libvips development packages are absent from
  the editing environment. Native compilation, native test execution, actual
  GIF/JP2 and fallback exports, and runtime performance are **not run**.

## Native acceptance

Build and run the unit, integration, and security suites with Glycin enabled
and disabled on Debian 13. The enabled profile should include the Glycin QOI
loader and exercise the fallback route with the wide fixture. Verify conditional
GIF and JP2 on a build with their actual savers; verify generated API/ABI and
installed consumers before release. No new performance campaign is required
unless the relevant export path exhibits a measurable regression.
