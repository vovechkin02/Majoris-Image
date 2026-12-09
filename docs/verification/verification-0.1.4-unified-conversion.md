# Majoris-Image 0.1.4 — unified conversion verification

## Implementation boundary

Priority 5 adds typed source selection, output planning, standard color-space
selection, quality-controlled compression and canonical pixel export to the
ordinary image conversion facade. All paths delegate to the existing encoder
policy and protected publication transaction. No worker protocol, native codec,
GTK control, thumbnail implementation or dependency was removed or replaced.
Legacy ABI 2 signatures and serialized option tokens remain supported.

The integration tests exercise the typed facade across all 34 output identities
in a full build, including automatic JPEG-to-Ultra-HDR selection, an original
resolution crop from a bounded preview, direct HDR pixel-buffer export, HDR to
SDR conversion, alpha retention, explicit lossy WebP conversion, complete
sequence conversion, and canceled/rejected publication. They retain the existing
numerical pixel, source integrity, timing and color/metadata assertions.

## Observed checks

- Python release-policy suite: 105 tests passed.
- Declaration-comment checker: 1035/1035 Vala declarations, 398/398 Python
  declarations, 436/436 native header declarations and 1080/1080 native
  definitions documented. This checker verifies presence, not prose quality.
- All 472 original archive files retained, with original file permissions.
- All 171 original native, VAPI, worker, GTK and thumbnail files unchanged.
- All 34 original encoder descriptors retained.

## Required target qualification

Meson, valac and the full native development toolchain are unavailable in the
editing environment. Compilation, the modified integration tests, installed
ABI checks, physical HDR output and codec fidelity qualification were not run.
No successful 34-format runtime matrix or Cartesian source/destination matrix
is claimed. Run the complete required full-profile build and test suite on
Debian with all dependencies and sandbox support installed.

The existing compatibility limits still apply. A format cannot preserve
representations it cannot encode; explicitly request SDR conversion or alpha
loss where appropriate. RAW/vector inputs are decoded to raster outputs, not
recreated as RAW/vector authoring formats. Linear-only formats do not expose
an ordinary SDR encoding mode. Sequence conversion retains its existing
codec-specific timing, alpha, precision, and collection limits; GIF sequence
export still requires explicit compositing or discard rather than an automatic
preserve-alpha promise. The plan is policy-only, not a guarantee of installed
codec support or per-pixel representability.
