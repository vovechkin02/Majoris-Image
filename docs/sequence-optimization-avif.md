# AVIF sequence optimization

## Scope and diagnosis

Based on qualified main commit `2ad5a3c79fa2be9748217c970ff1d8b0b54b221c`.
[Sequence Measurement Priority 2](sequence-measurement-priority2.md) recorded
AVIF late-frame medians of 66.75 ms on Wayland and 66.15 ms on Xvfb
against the 40 ms hold. The corresponding late p95 values were 68.39 and
68.01 ms. Other measured animation formats sustained near-hold cadence.

Each ordinary isolated selection opens libavif and calls
`avifDecoderNthImage`. In the existing lossless 128-frame workload there is
only one keyframe at zero. A local libavif-only probe measured roughly
0.46, 25.34 and 48.45 ms for indices 0, 64 and 127. A separate every-16-keyframe
diagnostic reduced index 127 to 6.94 ms. These are codec observations, not
mapped measurements. A decoder-backend comparison found no faster backend
than the existing automatic choice on this workload. The encoded fixture
and its default keyframe policy are unchanged.

## Bounded implementation

The private `--avif-range-index INDEX COUNT` command admits two to eight
consecutive frames without wraparound, using one libavif instance and the
ordinary AVIF output, geometry, color, metadata and final response checks.
Only opaque 8-bit AVIF with explicit sRGB transfer and BT.709 primaries,
without embedded ICC or gain-map data, is eligible. The decoded window is
bounded by four MiB of pixel storage; the worker checks source geometry
before conversion and the host checks the aggregate wire payload before
allocation. Every indexed frame response retains the existing 76-byte
header. No response is accepted until all requested frames validate, the
stream ends exactly and the worker exits successfully.

The existing automatic selection owner may retain the unread pixel window.
Only the next displayed texture is prepared under the existing preparation
admission limit. Retained pixels are bounded per view and consumed in
encoded order; the array is released when exhausted. Pause, manual
selection, unmap, replacement, failure and disposal discard retained
frames. There is no persistent worker, new thread, decoder library, public
API, dependency, new test registration or change to the sandbox limits.
Manual selection, still images, other formats and ineligible AVIF remain
on the existing ordinary request path.

If an optional range is unsupported (including failure to decode a later
frame), the current frame is requested normally under the same selection
deadline, and further range requests are disabled for the current source.
This avoids prematurely rejecting a valid frame due to speculative future
data. Only an unsupported exit with zero response bytes on the first frame
permits that retry. An unsupported exit after any header or frame data is
invalid, even if all requested pixels arrived. A malformed response, failed
transport or cancellation does not trigger a retry. The ordinary AVIF acceptance boundary is unchanged.

This amortizes dependency replay but deliberately does not claim to remove
the first-frame or range-boundary wait. A cold window must decode and
validate its complete response before publication; it can take longer than
one ordinary selection. Late-frame p95 and worst intervals therefore remain
target measurement questions. No frame is dropped or hold shortened.

## Local evidence

The local native environment lacks the full GTK/Vala and codec development
toolchain. A reduced AVIF-only compiled worker exercised the actual AVIF
reader, shared layout, orientation, ordinary color and final header/response
code with libavif; unrelated formats and ICC/gain operations were unavailable
in that harness. It was not the installed or sandboxed full worker.

The existing deterministic generator, exact SDR8 oracle and new range
regression passed for start, middle and late ranges, a keyframe-interval
variant, truncated bytes and invalid command/byte-budget cases. The
ordinary indexed header and pixel bytes matched range output exactly.
The wide four-frame variant exceeded the aggregate admission bound and
was rejected without output. The mapped regression tests cache consumption
and pause invalidation using the existing three-frame AVIF fixture.

Four alternating rounds using the reduced worker, native subprocess input
and output, and the existing 768 MiB address-space and five-second CPU
limits yielded these median aggregate elapsed times:

| Selected frames | Ordinary individual requests (ms) | One range (ms) |
| --- | ---: | ---: |
| 0–7 | 69.71 | 20.98 |
| 64–71 | 307.70 | 50.49 |
| 121–127 | 398.75 | 61.41 |

A separate three-run native-meter check of the same reduced worker observed
median peak RSS of 7,168 KiB for one final-frame request and 8,960 KiB for
the seven-frame late range. These are local subset measurements, not full
worker or GTK resource qualification.

The local comparison measures amortized request cost, not individual
publication cadence, GTK preparation, physical scanout or full-worker RSS.
The result does not establish a native p95 improvement. The upper bound
on retained pixel storage is four MiB per active AVIF view in addition
to the currently displayed texture.

## Qualification procedure

Rebuild in the qualified Debian 13 environment and run the existing 29
mandatory tests, Xvfb integration, profiler native-meter regression,
foundation and strict gates. Require the new indexed AVIF range and mapped
ownership regressions to pass without weakening previous checks. Verify
public exports and SONAME; rerun packaging and installed-only/autopkgtest
as production code changed.

Use the original event-driven probe in both checkouts, unlike the
Priority 1 polling comparison. Build the baseline at
`2ad5a3c79fa2be9748217c970ff1d8b0b54b221c` and the candidate with the same
release flags, compiler, codecs and fixture generator. Follow the matched
procedure in [Sequence Measurement Priority 1](sequence-measurement-priority1.md),
substituting that baseline commit and its worker and view binaries for the
polling baseline; use distinct fresh output paths for each display.
Use four alternating rounds with all nine extended workloads and the
default unchanged AVIF fixture. Both probes must use event-driven
publication observation; the candidate mapped consumer must exercise its
bounded range route. Direct indexed worker requests remain ordinary and
should not be interpreted as measuring the range improvement.

Review AVIF late-frame median, p95, maximum, per-round results, worker and
consumer peak RSS, exact pixels, ordered transitions, 40 ms minimum hold
and wraparound. Record the cold range-boundary delay and check the other
six animations and two page workloads for regressions. If p95 is still
high, retain that result rather than claiming the optimization eliminated
the cold replay cost. No broader cache redesign or scheduling changes are
authorized by this priority.

Available source verification passed: 1,373 documented declarations; eight
documentation, 23 qualification tooling, 25 fixture regression and 21
profiler regression tests (including a freshly compiled native resource
meter); 100 bundled fixtures, 37 represented families and 1,856 analytical
sequence presentations. This source-level verification preceded the native runs below.

## AVIF closure pass

The host now enforces the zero-output unsupported fallback boundary without
changing ordinary decoder status mapping. In the existing selection-deadline
test, synthetic worker cases verify unsupported ineligibility, a truncated
first header, a missing or truncated subsequent header, and a complete range
followed by an unsupported exit. The mapped checks require ordinary playback
through wraparound after genuine ineligibility, retention of the last ready
texture on malformed output, and cancellation/replacement during a stalled
range without publication or preparation-slot leakage. The real AVIF mapped
regression also issues a manual selection while an unread frame is retained.
No new registered tests, worker protocol fields, public API, dependencies,
cache modes, or production scheduling changes were added.

Local closure verification: 1,376 documented declarations; all eight
documentation, 23 qualification tooling, 25 fixture and 21 sequence-profiler
regressions passed. The reduced native AVIF worker and generator were rebuilt
and the existing exact range regression passed. The invalid-worker helper
compiled with warnings as errors; a direct emitter probe confirmed all six
synthetic response cases, without claiming sandboxed host execution.
All 100 bundled fixture files and pixel references verified, covering 37
format families. Strict corpus coverage still requires the existing external
assets and target-generated variants.

## Debian 13 closure qualification

The candidate was the 759-file closure archive
`Majoris-Image-0.1.39-Sequence-Optimization-AVIF-Closure.zip` with SHA-256
`1055bcb2a86d1ae2ca18d274ae94aa6699b36d7bcb67d35ff560a2fff05bb370`.
Its workspace contents matched the delivered archive. The archive differed
from the preceding Lookahead ZIP in the eight specified paths. The baseline
was `2ad5a3c79fa2be9748217c970ff1d8b0b54b221c`, built from its own
detached worktree with its event-driven probe. Git LFS retrieval and
integrity checks passed. Each of the 24 hydrated assets matched its pinned
SHA-256 and size.

Both matched builds used Meson release optimization level 3 under Debian
13.5, WSL2 kernel 6.18.58.1, GCC/G++ 14.2.0, Vala 0.56.18, Meson 1.7.0,
Ninja 1.12.1, GTK 4.18.6 and GLib 2.84.4. Pinned codec dependencies
included libavif 1.2.1, libjxl 0.11.2, libheif 1.23.6, libultrahdr
2.0.2, KTX 4.4.2 and ASTC 5.2. The renderer was GSK OpenGL with Mesa
25.0.7 on WSLg 1.0.79 Wayland and Xvfb 21.1.16. Bubblewrap namespace
creation passed. The fixture environment used Python 3.13.5, Pillow
12.3.0, NumPy 2.2.4 and tifffile 2025.3.30.

Both builds and the three optional measurement targets compiled. The
candidate added a Vala unused-method diagnostic for the AVIF test accessor
when building the installed library. The test executable uses that accessor.
This is an existing diagnostic category. No new handwritten-C warning
was observed. The public library retained all 44 baseline exports and
SONAME `libmajoris-image.so.0`.

| Gate | Result |
| --- | --- |
| Documentation | 1,376/1,376 declarations |
| Standalone regressions | 8/8 documentation, 23/23 qualification tooling, 25/25 fixture |
| Fixture verification | 100 bundled, 119 strict, 37 families and 1,856 exact analytical sequence presentations |
| Native Wayland | 29/29 mandatory tests |
| Xvfb integration | 9/9 tests |
| Profiler regression | 21/21 with the native meter |
| Foundation | C, Vala, PyGObject, GIR, typelib, ABI and SONAME passed |
| Strict | 119 cases, 138 independent numerical comparisons and 138 staged-install presentations passed |
| Debian packages | All 29 package-build tests passed. Three binary packages inspected |
| Installed-only | Foundation and strict passed with the exact new packages in Debian QEMU |
| Installed API | Existing autopkgtest passed with machine isolation |

Native runs had zero failures, timeouts, skips or unexpected passes.
The sandboxed AVIF tests covered exact range pixels and metadata, genuine
zero-output fallback through ordinary playback, partial first and later
headers, complete data followed by unsupported exit, retained texture on
failure, pause and manual-navigation invalidation, cancellation, replacement
and preparation-slot release. Strict qualification included the twelve
pinned RAW files, maximum SDR and HDR and concurrent HDR preparation.
No implementation repairs were needed for qualification. The existing
eight-frame limit, four MiB pixel budget and decoder isolation were preserved.

### Matched playback results

Both displays completed four alternating rounds of all nine workloads
with the unchanged AVIF generator and existing event-driven probes.
Direct worker selections used ordinary decoding on both builds. The
mapped candidate exercised the AVIF range route. Native pixel and
metadata checks, ordered publications, wraparound and paint observations
passed. Every AVIF build and display pair recorded 128 of 128 paints.

| AVIF metric | Wayland baseline | Wayland candidate | Xvfb baseline | Xvfb candidate |
| --- | ---: | ---: | ---: | ---: |
| Overall publication median / p95 / maximum (ms) | 40.67 / 67.42 / 74.97 | 40.17 / 42.17 / 82.52 | 40.74 / 66.32 / 69.06 | 40.16 / 40.85 / 70.14 |
| Late-frame median / p95 / maximum (ms) | 66.81 / 70.87 / 74.97 | 40.16 / 71.68 / 74.23 | 64.79 / 68.25 / 69.06 | 40.15 / 69.86 / 70.14 |
| First ordinary worker elapsed (ms) | 16.4 | 16.5 | 15.7 | 15.0 |
| Worker CPU, first / middle / last / backward (ms) | 15.0 / 37.5 / 58.1 / 14.0 | 14.9 / 38.3 / 57.8 / 14.2 | 14.5 / 36.2 / 57.3 / 14.1 | 13.8 / 36.4 / 56.1 / 13.6 |
| Largest ordinary worker peak RSS median (KiB) | 21,812 | 21,792 | 21,798 | 21,828 |
| Mapped consumer peak RSS median (KiB) | 209,248 | 210,932 | 151,892 | 152,384 |

The candidate late-frame median was near 40 ms in every round. The
first cold request, at index 121, took 71.36–74.23 ms on Wayland and
68.45–70.14 ms on Xvfb. The wrap to frame zero and later range
boundaries at indices 8, 16 and 24 took 40.19–42.17 ms. The cold
index 121 delay accounts for the candidate late-frame p95 on both
displays. The 82.52 ms overall maximum on Wayland occurred once at
index 2 in round four. The reports do not isolate its cause.

Mapped consumer peak RSS rose by 1,684 KiB on Wayland and 492 KiB on
Xvfb. In a separate full-worker check with the existing native meter,
every returned range frame passed the exact pixel and metadata oracle.
The 0–7 range worker's median peak RSS was 23,538 KiB, and the 121–127
range's median was 23,518 KiB. The highest observed range-worker peak
was 23,620 KiB. This was a direct worker memory check and did not
measure mapped playback. Initial ordinary decoding stayed comparable.

The other eight workloads showed no
material regression. The largest increase in their median manual ready
times was 2.48 ms for GIF on Wayland, and their automatic p95 values
stayed near 41 ms. All nine workloads, per-round statistics, cold
boundaries, CPU, timings, paints and memory appear in
`build-avif-closure/matched-performance.md`. The two raw files are
`avif-comparison-wayland.json` and `avif-comparison-xvfb.json`.
The separate range-worker observations are in
`logs/range-worker-supplement.json`.

### Debian package and installed qualification

The package build passed all 29 mandatory tests. The inspected packages
were `libmajoris-image-0`, `libmajoris-image-dev` and
`gir1.2-majorisimage-0.1`. Inspection confirmed dependency metadata,
C and Vala development files, GIR and typelib placement, and executable
mode 0755 for `/usr/libexec/majoris-image-decode`. The packaged
library's 44 exports matched the baseline exactly.

The tracked modes are 0755 for `debian/rules` and 0644 for
`debian/tests/installed-api`. The copy of the installed API script in
the disposable test source was marked executable. The workspace modes
were preserved. Autopkgtest 5.49 used the existing Debian 13.8 QEMU guest
image with kernel 6.12.117 and the qualified offline dependency repository.
The guest installed the exact newly built packages and passed the
existing `installed-api` test with machine isolation. Installed-only
foundation and strict passed the `/usr` multiarch consumers, all 138
catalog presentations and the maximum SDR and HDR render checks.

Package files, checksums, dependency inspection, native test reports,
foundation and strict evidence and the two installed-only evidence
directories are under `build-avif-closure/`. Exact source and binary
identities are recorded in the archive and binary identity logs.
Physical HDR scanout remains unverified.

Qualification updated `README.md` and `docs/qualification.md` to record
the gate results, and this report to retain measured performance and package
evidence. The supplied implementation, regression tests, fixture generator,
mandatory test registrations and dependencies were preserved.
