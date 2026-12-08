# Stabilization Priority 5 — HDR presentation qualification

## Implementation

Input: `Majoris-Image-2.0.1-Stabilization-Priority4-Consumer-API(1).zip`.
This revision changes presentation, not image decoding or export format
support. It retains all existing codecs, legacy settings, ABI 2, worker
protocol 1 and release test registrations.

- HDR-to-SDR previews on compatible Display P3 and BT.2020 preferences
  now convert original linear samples into those primaries before luminance
  compression and bounded chroma mapping. Unknown outputs retain the
  existing conservative worker sRGB fallback. Explicit SDR on a compatible
  HDR output maps to BT.2020, with HLG transfer applied after tone mapping
  on HLG preferences. The selected texture encoding includes tone mapping
  so caches distinguish it from ordinary SDR and native HDR encodings.
- The additive read-only `ImageDocument.tone_mode` property exposes the
  retained decode mode across the Core/GTK library boundary. The native
  asynchronous conversion uses the corresponding placement. Tile, still,
  animation and media preview paths share the same policy; the worker is
  not asked to tone map a second time. Source and export pixels are unchanged.
- The native feedback classifier rejects an unmapped transfer and an encoding
  maximum below its reference white. The existing monitor transitions,
  cancellation, fallback behavior and `HDR_SUBMITTED`/`NATIVE_HDR` distinction
  are retained. The demo displays the current presentation diagnostic rather
  than labeling all HDR sources as SDR.
- The optional deterministic display-patch generator provides PQ and HLG
  203/400/1,000-nit neutral reference images and sRGB, Display P3 and BT.2020
  white and primary patches. Its manifest describes input signals only;
  physical measurements must be collected independently. The procedure is
  in `docs/hdr-presentation.md`.

## Regression coverage

The existing native HDR presentation tests verify target luminance, hue
preservation around neutral, P3/BT.2020 primary retention, the three tone
placements, HLG transport, alpha, invalid parameters, cancellation and
invalid compositor feedback. The existing GTK policy and GDK texture tests
exercise new encoding selections, readback/color state and explicit async
placement; the tile suite exercises output transition and preview/tile
agreement. The Core API suite checks retained tone mode. The existing Python
platform qualification suite verifies the generated reference PNG framing,
CRC, center samples, color signaling and reference-only manifest status.
No mandatory test has been removed or disabled.

## Executed checks

- Standalone native presentation suite compiled using C11, `-Wall -Wextra
  -Werror`, undefined-behavior sanitization and nonrecovering sanitizer
  errors: passed (production converter and shared transfer implementation).
- Python release-policy suite: 82 tests passed, including the new reference
  patch regression. All 18 reference images were generated and validated.
- Declaration documentation: 929 Vala, 319 Python, 411 native header and
  1,099 native definition declarations documented (2,758 of 2,758).
- Archive comparison: 20 existing files modified and two added; no original
  entries removed. Native codecs, worker, decoder implementations, format
  catalog, baseline ABI lists, Meson registrations and dependency declarations
  are unchanged. Existing archive Unix modes are preserved.

## Outstanding qualification

The full Vala/native build, installed ABI and GI checks, GTK and Wayland
integration suites, Debian package build and physical monitor tests have not
been executed for this revision. The previous 85/88 Codex result is historical
and the earlier Priority 3 corrections remain unqualified. Run the existing
full target-toolchain regression suite. Run the platform tests and calibrated
hardware procedure on representative HDR and SDR monitors and compatible
compositors. Unsupported custom luminance descriptions, ICC-only feedback
and renderer limitations still trigger conservative fallback. The compositor
remains responsible for actual monitor color-volume and luminance mapping.
Reference patches, GDK readback and compositor preference do not prove scanout.
No physical HDR accuracy or full release qualification is claimed.
