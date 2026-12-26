# Sequence Optimization Priority 2 — GIF indexed viewing

## Scope and validation boundary

Based on qualified commit `b8d1be4372f729142405ef3cd201f73de863bc84`,
GIF was the next measured animation bottleneck after JPEG XL: the prior
production measurements showed roughly 55–67 ms for ordinary repeat worker
selection and approximately 74 ms per mapped playback advance on the 40 ms
workload. This change targets GIF repeat selection only. AVIF, APNG, WebP,
JPEG XL decoding and all other formats are unchanged in intent.

Initial loads and ordinary indexed GIF requests continue to decode every
LZW row, validate palette indices and bounds, and traverse the entire GIF
through its trailer. After a successful load, only the same retained immutable
GLib.Bytes and accepted animation count authorize the private
`--validated-gif-index INDEX COUNT` request. Reloads, replacements and cleared
views must undergo ordinary validation again. The option is not a public
validator for arbitrary unvalidated bytes; skipped compressed pixels are not
revalidated. The worker rejects non-GIF input, invalid counts/indices,
structurally malformed record streams and count mismatches.

The existing record parser first scans compressed sub-blocks without LZW
expansion, retaining the total count, loop metadata (even after the selected
frame), and latest safe restart index. An opaque full-canvas frame can
replace all earlier pixels, except a restore-to-previous frame when a later
frame is requested. The second pass skips compressed records before that
restart, decodes/composites the necessary frames with the existing palette,
interlace, transparency and disposal handling, then stops at the selected
presentation. If there is no safe restart, replay begins at frame zero.
Long fully dependent sequences cannot avoid their required history; the
additional metadata scan is bounded by the existing encoded-input limit.
No frame cache, persistent worker, public API, new dependency, sandbox
exception, memory budget change or playback scheduler change is introduced.

## Local verification (not native qualification)

The indexed worker regression compares complete headers and RGBA bytes
for the frozen GIF fixtures and a hand-encoded seven-frame animation with
opaque restart, restore-to-previous, background disposal, transparent and
interlaced frames and a loop extension after the final frame. It checks
first/middle/last/backward selection, wrong index/count/type, truncated
streams and invalid compressed tails on ordinary requests. The existing
command-sensitive isolated integration test adds GIF between JPEG XL and TIFF
loads, verifying ordinary initial commands and GIF-specific indexed commands.
The profiler adds an explicit candidate GIF selection flag and a command
regression without adding a test registration.

The local environment does not have Meson, Vala, GTK or the complete codec
development stack. GCC compiled a GIF-only harness with warnings as errors
against giflib 5.x headers and the installed libgif.so.7 runtime. It uses
the actual baseline and candidate GIF routines, common allocation, input
reader, output, argument parsing and layout checks, with GIF-only dispatch.
It does not exercise the GTK host, full codec dispatch or sandbox.

The harness passed the generated seven-frame regression, all six frozen
animation selections (including independent pixel references), and 288
deterministic differential selections with mixed rectangles, transparent
pixels, interlace, local palettes and disposal methods. The documentation
checker passed 1,344/1,344 declarations, the documentation regression 8/8,
qualification-tool regression 23/23, and sequence profiler regression 13/13
with its native meter. The mandatory and extended non-AVIF/non-JXL
analytical sequence fixture verification passed all seven workloads.
The command-sensitive test worker passed C syntax/warning checks.

Six alternating rounds of the existing native meter measured the 128-frame,
320 × 240 independent GIF fixture. Every sample was verified against the
analytical pixel and metadata oracle. The raw report is
[sequence-optimization-priority2-subset.json](sequence-optimization-priority2-subset.json).

| Request | Baseline ordinary median (ms) | Candidate median (ms) |
| --- | ---: | ---: |
| Initial index 0 (ordinary) | 62.34 | 58.82 |
| Index 64 | 71.65 | 2.98 |
| Index 127 | 68.78 | 3.06 |
| Backward to index 0 | 63.90 | 2.97 |

Repeat-selection CPU medians decreased from 62–71 ms to 2.7–2.8 ms.
Median child RSS was 1,024 KiB in the baseline subset and 1,152 KiB in the
candidate subset; these small harness measurements are not full-process or
GTK memory evidence. The repeat-worker elapsed improvement is approximately
22–24 times for this independent fixture, not a guaranteed gain on all GIFs.
The initial load remains an ordinary full validation in both variants.

## Regression closure

The closure is based on the delivered Priority 2 GIF archive. All production
sources under `src/` are byte-identical; only the existing indexed worker
test, mapped interaction test, sequence profiler formatting and documentation
are changed. No dependency, public API, fixture asset, installed code,
mandatory test registration or resource limit is added or changed.

The indexed worker test now also constructs a 128-frame GIF whose later
frames update only half the canvas. First, middle, last and backward
selection compare complete headers and pixels with ordinary requests and
an independent analytical RGBA oracle. A separate small transparent GIF
checks the exact 4,096-frame boundary, first/middle/last/backward output,
and rejection of 4,097 frames on both ordinary and validated paths. A still
GIF is rejected by the private animation request. All cases reuse the
test's existing in-memory LZW encoder.

The mapped interaction test retains the original GIF file load and playback
checks. It then replaces the valid source with a copy missing its trailer,
asserts FAILED state with no metadata, texture or playback, reloads the valid
bytes and selects a non-default frame. This complements the existing
command-sensitive worker test, which independently enforces ordinary loading
and format-specific validated selection. No extra mapped test is registered.

The new GIF regressions, all seven frozen GIF selections including the still,
and the malformed replacement fixture's worker-side conditions passed the
existing GCC GIF-only subset rebuilt during the audit from the identical
production sources. The validation-selection helper also passed all nine
JPEG XL generation modes and bounds against the previous Priority 1
JPEG XL subset linked with Little CMS. The declaration documentation checker
passed 1,344/1,344; documentation regression 8/8, qualification-tool regression
23/23, and sequence profiler regression 13/13 with its native meter.
All seven non-AVIF/non-JXL analytical sequence workloads passed verification.
The command-sensitive test worker passed C warning-as-error syntax checking.
The newly introduced Python lines in the Priority 2 changes comply with
the configured 88-character line limit.

No new production performance claim is made by this test-only closure:
the original matched raw subset report remains applicable to identical
production code. Target compilation and mapped integration were pending at this stage:
the workspace lacks Meson, Vala and the GTK development environment, and its
bubblewrap namespace probe failed with operation-not-permitted. The local subset could exercise only the worker-side conditions of the
host replacement test.

## Debian 13 release qualification

The candidate was extracted from
`Majoris-Image-0.1.39-Sequence-Optimization-Priority2-Closure.zip` with SHA-256
`1b1dbe1fcf08899f1fea759e9bf785f4d94043d37144330e7d3c4a2e5504be74`.
All 756 archived files matched the supplied workspace, accounting for text
line endings. The extracted hidden project files were included. The exact
performance baseline was `b8d1be4372f729142405ef3cd201f73de863bc84`.
The sole baseline worktree change copied
`tests/integration/test-image-loading.vala` for compatible profiling. Both
native release builds used identical Meson options.

The native and benchmark environment was Debian 13.5 on WSL2 kernel
6.18.58.1, with GCC/G++ 14.2.0, Vala 0.56.18, Meson 1.7.0, Ninja 1.12.1,
GTK 4.18.6, GLib 2.84.4, giflib 5.2.2, libjxl 0.11.2, libavif 1.2.1,
libheif 1.23.6 and libultrahdr 2.0.2 with the pinned compatibility patches.
Both displays used GSK OpenGL with Mesa 25.0.7. Wayland ran on WSLg 1.0.79
with Weston `a7e35fdab455dce5774b43b8aff682f748307e31`. The Linux
qualification environment supplied Python 3.13.5 and the existing fixture
venv with Pillow 12.3.0, NumPy 2.2.4 and tifffile 2025.3.30. The full
inventory is in `build-priority2/logs/environment.log`.

The Git LFS pull and integrity check passed. Twenty-four archive LFS
pointers were hydrated from the existing qualified checkout with each
pointer's expected SHA-256 and size checked. The declaration checker found
1,344/1,344 documented declarations, and all 56 standalone Python tests
passed. Both fixture manifests verified, covering 100 base cases and
119 strict cases. The standalone sequence command verified 1,856 exact
Pillow-readable presentations. Native AVIF and JPEG XL generation and
selection were exercised in the extended matched runs.

Bubblewrap passed the namespace probe. The release build, both native
animation generators and the worker meter compiled successfully. The
candidate and baseline builds emitted the same warning categories after
normalizing Vala-generated temporary identifiers. All 29 native tests
passed with zero failures, skips, timeouts or unexpected passes. These
tests exercised the ordinary initial GIF validation, exact indexed pixels
and metadata, disposal, transparency, interlacing, malformed tails, dependent
128-frame replay, the 4,096/4,097 frame boundary and still-image rejection.
The mapped tests covered invalid replacement, successful reload and selection,
and GIF and JPEG XL routing in the existing isolated worker path.

| Gate | Result |
| --- | --- |
| Native release compilation | PASS, including the three opt-in measurement tools |
| Mandatory native tests | 29/29, zero failures, skips, timeouts or unexpected passes |
| Foundation qualification | PASS, including C, Vala, PyGObject, GIR and typelib checks |
| Strict qualification | PASS, 119 qualified cases across 37 families, 138 independent comparisons and 138 staged-install presentations |
| Debian package construction | PASS, all 29 tests passed again during construction |
| Installed-only qualification | PASS, foundation and strict checks against the exact new packages |
| Installed API autopkgtest | PASS in a machine-isolated Debian QEMU guest |
| Wayland matched profiling | PASS, nine workloads and four alternating rounds |
| Xvfb matched profiling | PASS, nine workloads and four alternating rounds |
| Pixel and metadata fidelity | PASS, exact GIF checks and all existing numerical oracles |
| Scope and regression review | PASS, all 42 production files retained from the closure ZIP |

Strict qualification covered all twelve pinned RAW files, maximum-size SDR
and HDR images, concurrent HDR preparation and isolated decode behavior.
The extracted source used the tracked executable permissions for
`debian/rules` and `debian/tests/installed-api`. Debian built `libmajoris-image-0`, `libmajoris-image-dev` and
`gir1.2-majorisimage-0.1`. Package inspection verified permissions,
runtime dependencies and the executable decoder at
`/usr/libexec/majoris-image-decode`. The package exports matched the
baseline's 44 symbols and the SONAME remained `libmajoris-image.so.0`.

The packages were installed in a disposable Debian 13.8 QEMU testbed with
autopkgtest 5.49 and kernel 6.12.117. The existing `installed-api` script
passed under its declared machine isolation. The separate installed-only
foundation and strict commands exercised the multiarch `/usr` installation.
The strict command passed all 138 installed presentations and both maximum
raster checks. Guest dependency installation used a local APT repository after
mirror access failed. The first installed strict attempt passed the corpus
presentations and stopped at the maximum HDR case because the guest lacked
NumPy. The rerun included the existing fixture Python dependencies and passed.

Native, foundation, strict, installed-only and autopkgtest evidence, package
inspection logs and the three binary packages are retained in
`build-priority2/`. Qualification edited only `README.md` and the two
qualification documents, which record the current status, gate outcomes and
measurements. The implementation, tests and historical subset report in the
diff against the baseline were delivered in the closure ZIP.

### Matched sequence measurements

Four alternating rounds on each display covered all nine workloads and
2,112 logical presentations per report. Both workers used ordinary initial
GIF decoding. The three repeat GIF requests used validated selection on
the candidate. Both mapped consumers exercised their normal production
routing. The benchmark used system Pillow 11.1.0, with exact worker output,
selected viewport pixels, metadata, wraparound and evidence checks passing.

The four-value rows follow first, middle, last and backward order. Timings
are medians, and automatic intervals include the intended 40 ms hold.
Worker RSS is the highest selection-specific median peak. Consumer RSS is
the median whole-process peak.

| GIF metric | Wayland baseline | Wayland candidate | Xvfb baseline | Xvfb candidate |
| --- | ---: | ---: | ---: | ---: |
| Worker elapsed (ms) | 60.6 / 63.2 / 66.9 / 55.4 | 59.9 / 15.2 / 15.3 / 14.8 | 56.7 / 61.2 / 67.2 / 55.4 | 56.7 / 15.0 / 14.4 / 14.5 |
| Worker CPU (ms) | 59.2 / 61.9 / 66.4 / 54.1 | 58.7 / 14.2 / 14.0 / 13.7 | 55.7 / 60.2 / 66.1 / 54.3 | 56.3 / 13.9 / 13.6 / 13.7 |
| GTK ready (ms) | 68.6 / 70.1 / 76.5 / 64.7 | 67.9 / 23.5 / 24.1 / 24.0 | 61.8 / 68.6 / 73.0 / 63.2 | 62.6 / 22.2 / 21.1 / 21.5 |
| GTK paint (ms) | 21.1 / 3.5 / 2.9 / 2.8 | 22.1 / 3.2 / 2.8 / 2.6 | 60.9 / 3.5 / 3.4 / 3.4 | 60.8 / 3.3 / 3.3 / 3.3 |
| Automatic interval (ms) | 74.7 | 41.3 | 73.5 | 41.4 |
| Worker peak RSS (KiB) | 19,430 | 19,506 | 19,524 | 19,476 |
| Consumer peak RSS (KiB) | 209,264 | 210,126 | 152,198 | 152,120 |
| Mapped paints | 128/128 | 128/128 | 128/128 | 128/128 |

Repeat worker selection improved 3.7–4.7×, and initial worker elapsed
time remained comparable. JPEG XL mapped playback retained the Priority 1
cadence at 40.8 ms on Wayland and 40.9 ms on Xvfb, with all 128 paints
observed for each candidate run set. Other direct-worker workloads used their
ordinary requests on both builds, including JPEG XL. The other eight
workloads showed no material regression. Their largest median manual GTK
ready increase was 11.1 ms on the 718 ms Xvfb JPEG XL initial load, with the
other positions within 2 ms of baseline. Across the remaining seven workloads
the largest increase was 1.9 ms. Every animated workload reported 128/128
mapped paints for each build on each display.

The raw reports `sequence-priority2-wayland.json` and
`sequence-priority2-xvfb.json` and the nine-workload timing and memory
summary `matched-performance.md` are retained in `build-priority2/`.
The raw reports record elapsed time, CPU, worker and consumer RSS, ready
times, individual publications, observed paints and wraparound.

Physical HDR scanout remains unverified. This WSLg compositor does not
advertise the required Wayland color management protocol.
