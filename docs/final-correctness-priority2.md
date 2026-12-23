# Final Correctness Priority 2 — Long image sequence performance

## Scope and status

The production baseline is commit `02a862605daa0f128a71cad092c54a2eb4834f75`
(Final Correctness Priority 1). This priority investigates indexed viewing and
timed playback as image history grows. It does not change production code,
public API, worker protocol, decoder limits, formats or playback policy. There
is no frame cache, decoder session, parallel playback or speculative prefetching.

The independent SOURCE APNG restart behavior is retained. Partial APNG updates
require persistent canvas content. GIF validates the entire stream on each
request and composites through the selected frame. WebP advances its decoder
through the selected frame. TIFF counts directories before selecting a page.
JPEG XL traverses the coalesced sequence and AVIF uses its indexed decoder.
These are source observations, not measured bottleneck rankings. Any production
optimization must preserve malformed-tail rejection, pixel and color fidelity,
cancellation, limits, isolation and playback semantics.

## Reproducible measurement

The existing mandatory resource test checks first, middle, last and backward
selection in five small generated sequences. The opt-in profiler adds
representative larger and modern workloads:

| Input | Presentations | Dimensions |
| --- | ---: | --- |
| Independent and dependent APNG (each) | 128 | 320 × 240 |
| GIF and lossless WebP (each) | 128 | 320 × 240 |
| Deflate TIFF | 256 | 320 × 240 |
| Patterned independent APNG | 64 | 960 × 720 |
| Large TIFF collection | 1,024 | 96 × 64 |
| Lossless identity-matrix AVIF | 128 | 320 × 240 |
| Lossless JPEG XL | 128 | 320 × 240 |

The last two workloads are generated with the existing native codec SDKs.
The extended suite is opt-in so ordinary correctness runs remain bounded.
The report rejects incorrect complete worker headers and RGBA payloads.
The GTK run measures manual navigation and 32 continuous automatic advances
starting eight frames before the end, crossing the wrap, retaining individual
publication times and mapped frame-clock paint observations. It reports
which publications received a subsequent paint, rather than assuming every
publication was painted. Only manual and final automatic viewport samples
are read back for pixel verification, avoiding readback during playback.
Memory observations are taken before playback and every eight advances.
These are bounded 32-transition measurements, not a long-duration leak test.

Use the existing Debian 13 dependencies, including Pillow, and a display
with working bubblewrap. Build release binaries and explicitly request the
opt-in AVIF fixture generator. From the candidate repository:

```sh
python3 tests/performance/profile_sequences.py --verify-fixtures --extended
meson setup build-sequences --buildtype=release
meson compile -C build-sequences
meson compile -C build-sequences make-avif-animation measure-sequence-worker
meson test -C build-sequences --print-errorlogs
python3 tests/performance/profile_sequences.py \
  --extended \
  --worker-meter build-sequences/tests/performance/measure-sequence-worker \
  --avif-generator build-sequences/tests/performance/make-avif-animation \
  --jxl-generator build-sequences/tests/make-jxl-animation \
  --candidate-worker build-sequences/src/worker/majoris-image-decode \
  --candidate-view build-sequences/tests/test-image-loading \
  --rounds 4 --output sequence-performance.json
```

For later production changes, add `--baseline-worker` and `--baseline-view`
pointing to equivalent release builds from the baseline. Copy only the
updated test-only `tests/integration/test-image-loading.vala` into the
isolated baseline checkout before building its profiling executable.
Use the same renderer, display, machine, SDKs, power settings and compiler
options. Because this priority does not change production, candidate-only
measurement is sufficient to characterize the existing baseline; it cannot
prove a speedup. Omit both view arguments for worker-only runs. Use a fresh
report filename for each run; existing reports are not overwritten.

Run on the target Wayland session and optionally repeat in Xvfb under an
explicit renderer. The small Linux test-only `measure-sequence-worker`
executable forks and uses `wait4` to collect per-child CPU time and peak RSS.
It is launched after an exec boundary and never reads or retains the Python
fixture buffer; input and output use the existing pipes. It writes metrics
to a private separate file only after successful child completion. The
Python wall-clock timeout terminates the meter and the worker receives
a parent-death signal. Ordinary worker correctness tests invoke the bounded
worker directly without the meter. No installed dependency or public
interface changes.

Elapsed time is the meter's fork-to-reap interval, including bounded
prlimit/worker startup, decoding and pipe transfer during that interval;
fixture generation, meter startup and pixel validation are excluded.
CPU time and peak RSS describe the launched child, including the small
prlimit/exec overhead, not a decoder allocation trace. The report includes
the meter binary hash alongside the other binary identities.
The GTK ready sample includes actual sandbox preparation. Paint timing
includes waiting for a fresh mapped paint and snapshot, excluding the
subsequent pixel readback. Automatic timing includes intentional frame holds.
Whole-process GTK RSS includes the renderer; periodic RSS is not precise
source-allocation accounting. Linux RSS accounting can fluctuate, so the
reported peak is the greater of the final kernel high-water reading and
all periodic current RSS observations. Evidence validation rejects a peak
below any observed RSS, a publication before the configured minimum frame
hold, and a completion timestamp preceding the last publication. Each GTK
run uses a fresh consumer process.

The report retains alternating baseline/candidate raw samples, per-position
medians, CPU and memory observations, playback and paint events, fixture
size/hash, binary hashes, Pillow version and platform/display environment.
Record the actual source commits, renderer, driver and dependency versions
with the report. Compare early/late selection, backward navigation, playback
intervals, mapped paint coverage and memory before deciding on code changes.
Do not treat frame holds as decoder CPU time. Do not infer performance for
all container variants from these synthetic workloads.

## Initial source-only verification (history)

This revision adds fail-closed profiling evidence regression tests to the
mandatory test inventory (29 registered tests). It keeps the original 28
Priority 1 pass results as historical evidence only. The local environment
verified 1,856 Pillow-readable generated presentations (including the two
extended APNG/TIFF workloads) against their analytical pixel oracles.
The source declaration checker passed 1,330/1,330 declarations. The 56
documentation, qualification and fixture catalog Python tests and all 11
sequence evidence regressions passed locally. The sequence regression
includes the compiled native meter, a constant-memory streaming child
with empty and 16 MiB inputs, failure propagation, and the three
cross-observation validation checks. The native meter compiled locally
with strict GCC warnings, and observed identical 5,888 KiB child peaks
for the streaming child's two input sizes. These are meter-control
observations, not native Majoris decoder performance measurements.
The five ordinary sequence report paths also completed with an independent
synthetic worker through the native meter; those timings are not Majoris
performance data.
The existing HDR profiler passed 11 of 12 tests; its remaining float
fixture test was blocked by the unavailable existing `tifffile` dependency.
The native AVIF and JPEG XL generation, native compilation, sandboxed GTK
execution, resource regression, matched performance data and target
requalification require the Debian 13 build environment. Neither native
performance nor an optimization speedup is claimed. If the measurements do
not reveal a material bottleneck, retain the existing implementation.

## Debian 13 qualification closure

The Priority 1 production baseline `02a862605daa0f128a71cad092c54a2eb4834f75`
was qualified on Debian 13.5 with GCC/G++ 14.2.0, Vala 0.56.18, Meson 1.7.0,
Ninja 1.12.1, GTK 4.18.6, GLib 2.84.4, libavif 1.2.1, libjxl 0.11.2,
libheif 1.23.6 and libultrahdr 2.0.2 with the pinned Priority 1 patches.
Mesa 25.0.7 and GSK OpenGL (`GSK_RENDERER=opengl`) were used on WSLg Wayland
and Xvfb. The native build used `--buildtype=release` on the Linux filesystem.

| Gate | Observed result |
| --- | --- |
| Declaration documentation | 1,330/1,330, zero missing |
| Independent Python regressions | 67 passed (56 core plus 11 sequence evidence); all 12 HDR profiler regressions also passed |
| Frozen fixtures | 100 base cases, 119 strict cases, all 37 format families |
| Generated fixture oracle | 1,856 exact Pillow-readable presentations |
| Native release build | Passed, including both animation generators and native sequence meter |
| Mandatory Meson inventory | 29/29 passed; zero failures, skips, timeouts or unexpected passes |
| Foundation | C, Vala, PyGObject, GIR, typelib, 44 exports, SONAME and installed loading passed |
| Strict release | 119 cases; 138 independent numerical comparisons and 138 installed presentations passed, including twelve pinned RAW files and maximum-size and concurrent HDR checks |
| Debian packages | All 29 tests passed during binary construction; runtime, development and introspection packages installed and passed the installed-only strict gate |
| Sequence performance | Nine workloads and four rounds per display; 2,112 logical presentations per report, exact selected worker and viewport samples, wraparound and all evidence consistency checks passed |

Debian packaging initially failed because Windows-mounted source copying marked
debhelper configuration files executable. Restoring their ordinary tracked
permissions in the disposable Linux source resolved the packaging failure.
No source or package policy change was required.

### Sequence performance results

Each row uses first/middle/last/backward selection order. The elapsed, CPU,
GTK ready and mapped paint values are medians from four fresh runs, in ms.
Worker RSS is the maximum of the four position-specific peak medians, in KiB.
Consumer RSS is the median whole-process peak, in KiB. Automatic intervals
are the median of 128 publication intervals and include the intended hold.
Every animated workload produced 128/128 mapped paint observations across
its four runs on each display.

**Actual WSLg Wayland**

| Workload | Worker elapsed | Worker CPU | Worker RSS | GTK ready | GTK paint | Auto interval | Consumer RSS | Periodic RSS range |
| --- | --- | --- | ---: | --- | --- | ---: | ---: | --- |
| Independent APNG | 15.3/14.8/14.8/14.5 | 14.2/13.5/13.5/13.1 | 19570 | 23.7/23.0/23.5/23.7 | 29.1/2.9/2.8/2.7 | 41.2 | 209246 | 206268–209352 |
| Dependent APNG | 15.5/18.0/20.5/14.8 | 14.2/16.7/19.2/13.7 | 19630 | 24.5/24.7/27.8/22.2 | 29.9/3.1/2.8/2.7 | 41.2 | 209738 | 206356–210040 |
| GIF | 58.1/61.4/67.0/56.1 | 56.4/60.1/65.7/54.5 | 19500 | 65.8/69.0/75.9/63.5 | 21.2/3.3/2.8/2.7 | 73.9 | 209464 | 206360–209832 |
| WebP | 15.4/18.3/22.2/14.3 | 14.2/17.2/20.9/13.0 | 19730 | 23.8/26.3/30.6/22.8 | 24.9/3.2/2.7/2.9 | 41.2 | 209044 | 206404–210340 |
| TIFF | 17.8/17.9/17.2/17.1 | 16.3/16.8/16.1/15.8 | 20560 | 27.3/25.4/25.7/25.5 | 25.1/3.0/2.7/2.7 | — | 207818 | — |
| Patterned APNG | 23.2/22.4/22.4/21.9 | 20.1/19.4/19.8/19.1 | 24310 | 32.2/30.2/31.6/30.5 | 23.5/5.1/4.7/4.1 | 104.8 | 232370 | 223564–232868 |
| TIFF 1024 | 20.9/20.1/19.7/19.3 | 18.6/16.7/18.7/18.1 | 20400 | 29.1/27.6/28.0/28.0 | 22.5/3.0/2.6/2.6 | — | 207930 | — |
| AVIF | 15.9/39.2/59.9/15.3 | 15.0/37.8/58.5/14.2 | 21854 | 24.9/46.5/67.9/23.2 | 26.2/3.1/2.7/2.7 | 41.2 | 209276 | 206184–209688 |
| JPEG XL | 721.5/708.7/716.0/714.3 | 719.8/707.7/714.7/712.6 | 25572 | 738.1/721.8/718.9/725.2 | 20.5/3.1/2.8/2.7 | 727.5 | 209980 | 206296–209528 |

**Xvfb**

| Workload | Worker elapsed | Worker CPU | Worker RSS | GTK ready | GTK paint | Auto interval | Consumer RSS | Periodic RSS range |
| --- | --- | --- | ---: | --- | --- | ---: | ---: | --- |
| Independent APNG | 14.5/13.8/13.9/14.7 | 13.3/12.8/12.9/13.4 | 19530 | 21.4/21.0/20.8/20.7 | 67.2/3.2/3.2/3.2 | 41.4 | 152000 | 151756–152120 |
| Dependent APNG | 14.6/16.0/18.9/13.9 | 13.5/15.0/17.8/13.1 | 19598 | 21.3/24.3/25.9/20.8 | 66.0/3.1/3.3/3.2 | 41.4 | 152582 | 151476–153360 |
| GIF | 55.8/59.7/65.3/54.5 | 54.6/58.5/63.7/53.3 | 19436 | 60.8/67.5/72.7/61.2 | 58.7/3.2/3.2/3.4 | 72.4 | 152476 | 151720–153488 |
| WebP | 14.8/17.2/20.8/13.4 | 13.9/16.1/20.0/12.4 | 19692 | 20.4/24.6/28.7/21.0 | 65.7/3.1/3.1/3.1 | 41.3 | 151964 | 151536–152108 |
| TIFF | 16.9/17.1/16.5/16.7 | 15.9/16.0/15.6/15.5 | 20540 | 22.8/24.0/24.3/23.5 | 63.3/3.2/3.1/3.1 | — | 151800 | — |
| Patterned APNG | 22.9/22.1/23.0/23.1 | 20.0/19.2/19.9/20.4 | 24286 | 28.5/28.3/28.2/28.5 | 61.4/5.3/5.3/4.8 | 103.2 | 178126 | 160588–182164 |
| TIFF 1024 | 19.7/18.8/18.6/18.2 | 17.5/16.8/17.2/15.6 | 20424 | 25.8/26.7/26.3/26.2 | 75.7/3.1/3.1/3.1 | — | 153182 | — |
| AVIF | 14.8/37.1/58.7/14.7 | 13.6/35.6/57.2/13.6 | 21784 | 20.8/43.8/66.0/21.9 | 64.8/3.3/3.3/3.2 | 41.3 | 152146 | 151572–152028 |
| JPEG XL | 706.4/709.6/715.2/709.4 | 705.0/709.1/711.9/706.7 | 25598 | 712.0/719.6/716.8/717.2 | 59.1/3.4/3.3/3.3 | 724.1 | 151930 | 151764–152268 |

### Assessment and remaining limits

JPEG XL traversal is the largest measured bottleneck: every request walks the
complete coalesced sequence, including the tail, so worker CPU is close to
elapsed time even for first-frame or backward navigation. GIF similarly
validates the full stream and composites through the selected frame; its
automatic cadence exceeds the 40 ms hold. Dependent APNG and WebP exhibit
moderate increasing traversal cost, while AVIF indexed decoding rises toward
later frames. TIFF directory traversal remains bounded in these workloads.
The patterned APNG has a longer mapped playback cadence despite its much
shorter independent worker and manual ready times. The observations do not
isolate a specific renderer or host pipeline operation responsible for that
difference. Worker RSS is separated from whole GTK consumer RSS, which also
includes renderer state. The periodic observations cover 32 transitions and
do not establish long-duration allocation lifetime.

These are characterized limitations of the existing isolated decoder and
mapped playback. The measured costs do not establish a narrowly scoped
production optimization that preserves complete tail validation, coalescing,
resource restrictions, fidelity and playback semantics. Retain the production
implementation. Eight generated fixture hashes match across displays; AVIF's
independently generated 21,178-byte containers differ in time metadata, and
the selected numerical oracles passed in both reports. Physical HDR scanout
remains unverified because WSLg does not advertise the required color protocol.

Raw reports, build logs, test logs, package artifacts and installed evidence
are retained under `build-sequences/` in qualification evidence directories.
