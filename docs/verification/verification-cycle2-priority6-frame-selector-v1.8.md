# Cycle 2, Priority 6 — Frame selector completion

## Implementation scope

Input: `Majoris-Image-2.0.1-Cycle2-Priority5-Crop-Completion(1).zip`.
The bundled Majoris Engineering Standards v1.8 matches the supplied standard
byte for byte. The existing selector, image view, animation controller and
Core document gain additive behavior; existing export APIs, worker protocols,
codec paths, dependencies and benchmark sources are preserved.

- `ImageDocument.open_preview_index()` reuses source-verified indexed decoding
  with an explicit 1–256 pixel preview edge, preserving original geometry and
  selection identity. APNG uses the existing composited Glycin frame route.
- `FrameFilmstrip` owns seven 128-pixel-edge preview textures, with sequential
  cancellable loading, generation checks, and explicit signal disconnection.
  Loading is suspended during playback and selection; window replacement or
  unmap cancels obsolete work. Full source decode memory is not bounded by the
  thumbnail edge, especially for fallback codecs.
- `FrameTimeline` builds an immutable cumulative duration table on demand,
  using 1-pixel previews and a 512-frame scan bound. It rejects nonpositive,
  discontinuous, or unrepresentable timing. The index slider remains usable
  when an elapsed-time table cannot be built. Total duration describes one
  pass; timestamp lookup uses half-open intervals. No timing is fabricated.
- Preview speed (0.25–4) and repeat preferences are handled by the existing
  animation controller. The default timer policy and source loop behavior
  are retained; the minimum timer delay is 10 ms. Preview playback does not
  rewrite source timing or modify export settings.
- `SequenceSelection` captures an inclusive frame/page range as a source,
  first index, and count. Native GTK spin controls and timeline marks expose
  trim endpoints. Host applications use the captured range with existing
  `encode_animation()` or `encode_sequence()` methods. The export transaction
  still enforces source identity, codec compatibility, and the 128-image
  per-call limit. Capturing a range does not itself authorize publication.
- The UI stays in the existing embedded GTK resource. No new dependency,
  decoder hierarchy, video path, worker operation, or protocol version is
  introduced. Image/media ownership remains unchanged.

## Verification performed

| Check | Result |
| --- | --- |
| Input ZIP integrity | Passed |
| Existing Python release-policy tests | 68/68 passed |
| Python syntax | 29 files parsed |
| XML/UI syntax | 4 files parsed |
| Builder references | 27 referenced object IDs and all adjustment links checked |
| Shell syntax | 2 files checked |
| Source declaration documentation | Vala 680/680; Python 278/278; native headers 61/61; native definitions 170/170 |
| Engineering standard | Byte-identical |
| Existing encoder, worker, native, benchmark, ABI baseline files | Byte-identical to input |
| Native build, resource compilation, GTK runtime, actual range export and installed GI/ABI | Not run: Meson, valac, GLib/GTK and codec development packages unavailable |

The existing GTK lifecycle integration test now checks tiny-preview geometry,
loaded thumbnails, canceled scans, variable-delay WebP timing, timestamp
boundaries, speed and one-pass playback, captured range independence,
actual range export after replacing the source, and page-range preservation.
The existing installed GI test checks the additive selector and playback API.
No new test registrations or benchmarks are introduced. The lifecycle test's
existing timeout increases from 45 to 90 seconds for the extra operations.

## Native acceptance and remaining limits

On Debian 13 with the repository's required dependencies, compile and run the
normal unit, integration and security suites and installed GI/ABI checks. Run
`GTK view lifecycle and navigation` with the existing generated GIF/WebP and
TIFF fixtures. Inspect the GTK resource, filmstrip and time controls in a
real GTK session. Check that exported timing and selected pixels are correct
and that cancellation and disposal release background work. Native execution,
physical display verification and compiled ABI compatibility have not been
established here. The previous mandatory libuhdr package dependency and other
unqualified features remain outstanding.

The filmstrip is a bounded moving window rather than an all-frame thumbnail
cache. The timing scan can be expensive on large source frames and APNG, and
is not available above 512 frames. The range uses endpoint entries and scale
markers rather than draggable handles. This pass does not expand animated
format coverage, remove sequence-export limits, or implement incremental
full-resolution sequence processing; those are subsequent priorities.
