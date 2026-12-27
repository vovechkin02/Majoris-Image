# Sequence Measurement Priority 1 — automatic playback profiler

## Scope

Based on qualified commit `8cd8bf9742d1b23a7a0fe8ad8b0b1ea9cad7b630`.
The historical patterned APNG workload (960 × 720, 40 ms frame hold)
showed roughly 103–105 ms automatic publication cadence despite manual
selection readiness around 30 ms. The automatic profiler slept for one
millisecond after each nonblocking main-context iteration; manual async
selection used the normal main loop. The extra sleep could accumulate across
decoder pipe I/O, async continuations and frame-clock dispatches. A local
GIO-only transfer experiment indicated a substantially larger delay from
polling a 2,764,800-byte RGBA payload; it did not measure mapped APNG or
establish the cause of the entire observed gap.

The existing mapped test now yields to the initiating GLib main context,
with one timeout source for the original 180-second deadline. Playback
stop readies that source, including synchronous refusal to start. The
source resumes once and is destroyed; the stop and publication handlers
are disconnected before cleanup pauses playback. An incomplete run fails
rather than reporting successful completion. The paint observation remains
connected until the final snapshot completes and must reach step 32.

The closure additionally checks the timestamp of the final publication
against the 180-second limit in both the native probe and independent
Python evidence parser. A timeout source may be ready while another
callback publishes the final frame; the recorded publication time, not
dispatch order or the later cleanup time, determines success. Exactly
180,000,000 microseconds is accepted; 180,000,001 is rejected. Final
painting and snapshot readiness may follow a timely publication, subject
to the unchanged external process timeout.

All 32 ordered publications, wraparound, per-frame hold validation, paint
evidence, initial/manual/final pixel samples, periodic and peak RSS
observations, and the external 240-second process timeout are retained.
The final snapshot helper is unchanged and runs outside automatic playback.
No production source, worker, dependency, fixture, public API, resource
budget, scheduler or mandatory test registration is changed.

## Local verification

The closure documentation declaration check passed 1,345/1,345;
documentation regression 8/8, qualification-tool regression 23/23 and
sequence-profiler regression 14/14 (using the existing native meter).
The new deadline regression checks one microsecond before, exactly at, and
one microsecond after the deadline, as well as the previously accepted
182.4-second transcript. Timely final publications remain valid with
later paint and snapshot readiness.
All seven Pillow-readable analytical sequence workloads passed exact
presentation verification, including patterned APNG.
During the preceding probe correction, the local GLib runtime was also
exercised with an equivalent one-shot
timeout source, testing a ready-on-stop notification, pre-dispatch
readiness, early stop and deadline expiry. Each scenario dispatched once
with no pending source afterward. This validates GLib source behavior,
not the compiled Vala integration or mapped GTK playback.

Local subset verification preceded the Debian build and mapped runs below.

## Reproducing the matched comparison

Use the qualified Debian 13 environment and identical release build
options, renderer, display, machine and codec libraries. In a Git checkout
containing the candidate changes, create a detached baseline and build both.
Keep the baseline's original polling profiler: **do not copy the candidate
test into the baseline** for this measurement-only comparison.

```sh
git worktree add --detach ../Majoris-Image-polling 8cd8bf9742d1b23a7a0fe8ad8b0b1ea9cad7b630
meson setup ../Majoris-Image-polling/build-measurement ../Majoris-Image-polling --buildtype=release
meson compile -C ../Majoris-Image-polling/build-measurement
meson setup build-measurement --buildtype=release
meson compile -C build-measurement
meson compile -C build-measurement make-avif-animation make-jxl-animation measure-sequence-worker
meson test -C build-measurement --print-errorlogs
```

Run the existing matched profiler in a real Wayland session:

```sh
GDK_BACKEND=wayland GSK_RENDERER=opengl python3 tests/performance/profile_sequences.py \
  --extended \
  --worker-meter build-measurement/tests/performance/measure-sequence-worker \
  --avif-generator build-measurement/tests/performance/make-avif-animation \
  --jxl-generator build-measurement/tests/make-jxl-animation \
  --baseline-worker build-measurement/src/worker/majoris-image-decode \
  --baseline-view ../Majoris-Image-polling/build-measurement/tests/test-image-loading \
  --candidate-worker build-measurement/src/worker/majoris-image-decode \
  --candidate-view build-measurement/tests/test-image-loading \
  --rounds 4 --output build-measurement/playback-comparison-wayland.json
```

Repeat with `GDK_BACKEND=x11 GSK_RENDERER=opengl xvfb-run -a python3`
in place of the Wayland command prefix and a distinct
`playback-comparison-xvfb.json` output. Both runs use the same worker
binary for baseline and candidate; direct worker requests remain ordinary
in both. Actual mapped view requests retain their existing automatic
format-specific routing. Neither candidate validated-request flag is
needed: this is a probe comparison, not a decoder optimization.

Retain the matched raw JSON reports, source and binary hashes, build
environment and renderer. Require the 29 mandatory tests and complete
profiler evidence for all nine extended workloads on each display.
For animations, compare per-round publication deltas from zero and between
successive `advances[].elapsed_us` observations (divide by 1,000 for ms);
report the median of each round's median and the spread across rounds.
Compare manual readiness, paints, memory and ordinary worker evidence
alongside cadence, especially patterned and smaller APNG, GIF and JPEG XL.
The hold, final-publication deadline, image ordering, pixel and rendering
evidence must continue to pass.

There is no assumed cadence improvement or artificial speedup threshold.
Any change measures the effect of the profiler, not new production code.
If patterned APNG remains slow, retain that result and separately identify
the production decoder, transfer or host/paint contribution before proposing
a targeted optimization. AVIF and other codec changes are outside this
priority. Retain the historical reports separately.

## Native qualification

The delivered closure archive
`Majoris-Image-0.1.39-Sequence-Measurement-Priority1-Closure.zip` matched
SHA-256 `29b5f4783e4a1c282016d8b786bf2b596cd927904fd82efdde4f7b4d51f31deb`.
All 757 entries were verified and extracted with the supplied mode bits and
hidden files. The archive's 42 production files match the exact Git blobs
at baseline `8cd8bf9742d1b23a7a0fe8ad8b0b1ea9cad7b630`. Twenty-four LFS
pointers were hydrated from the existing qualified assets after SHA-256 and
size verification.

The baseline's original polling probe was built in its detached worktree.
Both builds used identical Meson release options, optimization level 3,
and Debian 13.5 on WSL2 kernel 6.18.58.1. The toolchain was GCC/G++ 14.2.0,
Vala 0.56.18, Meson 1.7.0, Ninja 1.12.1, GTK 4.18.6 and GLib 2.84.4.
The pinned codec stack included giflib 5.2.2, libavif 1.2.1, libjxl 0.11.2,
libheif 1.23.6 and libultrahdr 2.0.2. The displays used GSK OpenGL with
Mesa 25.0.7, WSLg 1.0.79 with Weston 9.0.0-215-ga7e35fda, and Xvfb
21.1.16. Bubblewrap namespace creation passed. Python 3.13.5 and system
Pillow 11.1.0 ran the matched profiler. The fixture environment supplied
Pillow 12.3.0, NumPy 2.2.4 and tifffile 2025.3.30.

The initial native build found a Vala-generated unused label in the new
playback probe. The block contained no throwing operations, so the probe
now performs the same timeout and signal cleanup directly after resuming.
The final build introduced no compiler warning categories or distinct warning
messages after normalizing generated temporary identifiers. The additional
Vala signal handler emits three instances of existing generated-C diagnostics
for unused callback parameters and a closure cast. Both native
animation generators and the worker meter compiled.

| Gate | Result |
| --- | --- |
| Declaration documentation | 1,345/1,345, zero missing |
| Standalone Python checks | 8 documentation, 23 qualification tools and 25 fixture tests passed |
| Frozen fixture and analytical checks | 100 base and 119 strict fixtures verified, plus 1,856 exact presentations across seven Pillow-readable sequence workloads |
| Native release builds | Baseline and candidate passed |
| Mandatory Wayland suite | 29/29, zero failures, skips, timeouts or unexpected passes |
| Xvfb integration suite | 9/9 passed |
| Sequence profiler with native meter | 14/14 passed, including the 180-second boundary |
| Foundation | Passed C, Vala, PyGObject, GIR, typelib, SONAME and export checks |
| Strict | Passed 119 cases across 37 families, 138 independent comparisons and 138 staged-install presentations |
| Matched profiling | Four alternating rounds across nine workloads on each display passed |

Strict qualification included twelve pinned camera RAW files, maximum-size SDR
and HDR and concurrent HDR preparation. The previous Debian binary packaging,
installed-only and machine-isolated autopkgtest results remain historical.
Those gates were outside this measurement refresh. Physical HDR scanout
remains unverified.

### Matched publication cadence

Each display run used the same candidate worker binary for both probes and
identical fixture bytes within each matched comparison. All worker samples
used ordinary requests. The mapped consumers exercised production routing,
including validated GIF and JPEG XL selections. The profiler verified the
worker headers and pixels, selected viewport pixels, ordered wraparound and
minimum holds. Each animated workload recorded all 32 publications and all
32 corresponding paints in every round on both displays.

The table gives the median of the four round medians in milliseconds. The
range shows the smallest and largest round median. The first interval was
measured from the start of playback.

| Workload | Wayland polling | Wayland event-driven | Xvfb polling | Xvfb event-driven |
| --- | ---: | ---: | ---: | ---: |
| apng-independent | 41.31 (41.17–41.44) | 40.61 (40.43–40.85) | 41.39 (41.30–41.50) | 40.56 (40.45–40.56) |
| apng-dependent | 41.34 (41.29–41.36) | 40.65 (40.58–40.83) | 41.41 (41.17–41.50) | 40.59 (40.55–40.67) |
| gif | 41.35 (41.24–41.41) | 40.70 (40.64–40.78) | 41.50 (41.40–41.56) | 40.64 (40.48–40.74) |
| webp | 41.25 (41.18–41.36) | 40.63 (40.60–40.71) | 41.33 (41.27–41.51) | 40.64 (40.55–40.73) |
| tiff | — | — | — | — |
| apng-patterned | 104.94 (104.76–105.30) | 40.64 (40.55–40.78) | 104.05 (103.84–104.45) | 40.66 (40.42–40.79) |
| tiff-1024 | — | — | — | — |
| avif | 41.27 (41.17–41.35) | 40.77 (40.65–40.79) | 41.26 (41.12–41.55) | 40.76 (40.71–40.77) |
| jxl | 40.78 (40.56–41.13) | 40.64 (40.53–40.72) | 40.76 (40.64–40.95) | 40.68 (40.66–40.73) |

The 960 × 720 patterned APNG reproduced the historical 103–105 ms gap in the
polling probe. The event-driven probe measured 40.64 ms on Wayland and
40.66 ms on Xvfb, close to the configured 40 ms hold. Manual readiness stayed
in the 28.5–34.1 ms range across the two probes and displays. The same
isolated worker, fixture bytes and rendering path were used within each
matched comparison. The cadence difference measures the effect of probe
dispatch on the observation. The change establishes no decoder or rendering
speedup.

The original 180-second publication deadline and 240-second external
process timeout are retained. The profiler rejects a final publication
later than 180,000,000 microseconds. The independent regression covers
one microsecond before and after, the exact deadline, and the previously
accepted 182.4-second transcript. Timely publication can be followed
by final paint and snapshot completion. Audited runs retained wraparound,
timing, pixel, paint, worker CPU and RSS, and consumer memory evidence.
No new dependencies, test registrations, runtime mechanisms or production
changes were required.

The raw reports `playback-comparison-wayland.json` and
`playback-comparison-xvfb.json` are retained under `build-measurement/`,
along with `matched-performance.md` containing both full performance tables,
the build and test logs, source and binary identities, and qualification
evidence. Earlier measurements remain historical.
