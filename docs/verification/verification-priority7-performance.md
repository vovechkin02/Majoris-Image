# Priority 7 — Large-image and animation performance

## Scope and implementation

Based on the Priority 6 crop and geometry source release, version 2.0.1 and
public ABI 2 are retained. The work addresses responsive viewing and navigation,
not professional animation editing. No additional mandatory codec dependency
is introduced. The timing operations are additive names using the existing
request schema, not new protocol versions.

- Source-stamped native timing tables: APNG, GIF, WebP, JPEG XL, AVIF and HEIF
  where supported by the same decoder route. APNG checks bounded container
  framing, CRCs, frame sequence and geometry in fixed-size scratch storage.
  GIF/WebP read loader delays, JPEG XL reads frame events, AVIF queries nth-image
  timing, and HEIF reuses the selected track/edit-list validation logic. Core
  checks timing against the existing selected frame and count. Unsupported or
  mismatched timing falls back to indexed previews. A timing table is not a
  full raster integrity check.
- `ImageDocument.read_frame_durations()` exposes a copy of the timing table.
  The GTK selector can resume in batches without opening one worker per frame.
- Source-stamped native indexed preview LRU: 16 entries and 64 MiB of preview
  bytes per owner, keyed by index and preview edge; no nested child caches.
- Verified JPEG XL indexed decode stops after the requested frame rather than
  decoding all later frames again. Full initial decode and writer verification
  remain unchanged in intent. Previous frames may still have to be decoded.
- Prepared GTK playback texture LRU: eight entries, 32 MiB including the retained
  source preview and conservative float RGBA charge. Reuse requires exact source
  object and color encoding; source/output changes clear the cache. Corrected
  a stale frame reference and SDR/HDR presentation decision comparison.
- Adjacent-image preload retains matching source stamps and decode parameters
  across overlapping requests; prunes obsolete entries before admitting new
  previews. Existing four-neighbor and 64 MiB limits remain.

## Executed checks

- Standalone production APNG timing scanner: compiled with C11, warnings as
  errors and undefined-behavior sanitization; regression executable passed.
  Default-image and poster cases, count mismatch, CRC damage, zero duration,
  invalid geometry, incorrect sequence numbers, missing IEND and empty poster
  payload were tested.
- Python release-policy tests: 68 passed.
- Declaration documentation check: passed (914 Vala, 282 Python, 409 native
  header and 1,084 native definition declarations; 2,689 total).

## Registered but not executed in this environment

The full native/Vala/GTK build and Meson suite, installed ABI/GIR tests, and
actual codec integration are not executed. Added integration cases compare
native timing to known APNG, JPEG XL, AVIF and HEIF sequence timing, check
independent timing copies, verify exact preview-edge reuse, and verify overlap
of adjacent-image preload requests. Existing GTK lifecycle and performance
suites remain necessary for cancellation, monitor changes, and playback.

## Remaining limits and qualification

The initial full native decode, first-pass navigation through dependent frames,
remote source staging and large-image export still use existing worker and
codec resource limits. Persistent native JPEG XL/HEIF/AVIF decoder sessions,
a concurrent decode/encode pipeline and a matched before/after measurement of
latency, memory peaks and worker counts were not delivered. Container timing
reads may scan compressed bytes even when they do not materialize raster
pixels. Timing for unsupported or custom decoders retains the existing indexed
fallback. The new caches are bounded retention limits, not a bound on total
process memory or codec allocations. No speedup percentage or full release
qualification is claimed. Run the full build, native/GTK tests, and matched
performance suite before declaring this priority fully complete.
