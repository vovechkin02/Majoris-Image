# Optimisation Priority 1 — HDR memory profiling

## Scope and baseline

This update is based on the qualified post-Codex 0.1.39 source at commit
`c00152c831a1fd09898ce5b47ee69a741d3585e4`. It implements measurement before
changing the memory architecture, in accordance with Engineering Standards
v1.8, section 16.3. The prior committed qualification report records 1,001,964
KiB consumer peak RSS and 2,967.8 ms for its maximum HDR scenario, and
1,806,836 KiB peak during the full installed corpus. Those are historical
measurements in the Codex target environment, not fresh results of this update.

The existing viewer, decoder, two-slot policy, resource ceilings, color
precision, native/SDR texture selection, cancellation and exported API remain
unchanged. Only the dedicated profiling build defines
`IMAGEVIEW_MEMORY_PROFILE`. Ordinary production and integration targets do not
compile or execute the probes. The existing real worker is used through the
unchanged sandbox, not a fake decoder. The new evidence regression is the 21st
mandatory Meson test; the profiling workload itself is opt-in.

## Measurement contract

The separate `profile-hdr-memory` target uses the same image sources and GTK
backend as the regular widget. It records process-local stages:

| Stage | Payload bytes recorded |
| --- | --- |
| encoded-ready | Encoded stream bytes |
| response-allocated | Exact validated pixel allocation (may not be resident yet) |
| response-ready | Fully received, validated response bytes |
| native-ready | Shared native texture source bytes |
| fallback-start | Source bytes shared with fallback task |
| fallback-measure-strip | First live linear float strip, including GDK padding |
| fallback-measured | End of the global peak pass |
| fallback-allocated | Requested SDR output allocation |
| fallback-map-strip | First live linear strip of the mapping pass |
| fallback-mapped | Completed SDR output bytes |
| fallback-ready | SDR texture source bytes |
| ready | Public asynchronous load completion |
| painted | All requested widgets painted and produced nonempty GTK snapshot nodes |
| cleared, cycle-end | Public clear and paint followed by a 250 ms settling interval |
| final-cleared, destroyed | Final clear and post-destruction observations |

Each sample includes a monotonic timestamp, Linux thread ID, RSS and PSS from
`/proc/self/smaps_rollup`, VmHWM and RssAnon from `/proc/self/status`, private
clean/dirty pages, and glibc `mallinfo2` arena-used and mapped-allocation bytes.
These counters describe the consumer process, not worker or GPU memory. The
payload columns describe individual buffers, not a sum of unique allocations;
shared source references must not be counted as additional allocated bytes.
The glibc counters do not account for every custom or renderer allocation.
The test does not force allocator trimming, clear GDK caches, relax timeouts,
change compiler math flags or change production rendering. First-strip probes
sample live scratch buffers without instrumenting every pixel or every strip.
HWM covers short-lived peaks between samples but does not identify their source.
Sampling itself adds overhead and can perturb timing. A high-water mark never
establishes a leak; compare settled current RSS/PSS, live allocator allocations
and allocation traces across cycles.

## Run on the qualified Debian 13 target

Use the existing documented SDK configuration. Build the normal project and
explicitly compile the opt-in target, using the same compiler, build type and
renderer configuration for before/after comparisons:

```sh
meson compile -C build profile-hdr-memory majoris-image-decode
meson test -C build --print-errorlogs 'HDR memory evidence regression'
```

For a fresh build, configure with the normal documented Meson setup first.
Perform a small smoke run on a real GTK display or Xvfb:

```sh
xvfb-run -a python3 -B tests/performance/profile_memory.py \
  --build-dir build --evidence-dir build/memory-smoke \
  --scenario repeat --single-side 128 --cycles 1
```

Execute the complete uninstrumented-allocator measurement (the dedicated
stage probes remain enabled):

```sh
xvfb-run -a python3 -B tests/performance/profile_memory.py \
  --build-dir build --evidence-dir build/memory-priority1
```

The defaults execute five cycles in each of three fresh consumer processes:

- `repeat`: 4096 x 4096 float RGB TIFF, load, paint, clear, settle, repeat.
- `replace`: 4096 x 4096 TIFF, replace the previous image directly, paint and
  settle, then clear at the end. This measures the actual `load_async` contract,
  which publishes LOADING and drops the previous image.
- `concurrent`: two 2048 x 2048 TIFF loads initiated before pumping the GTK
  context, followed by paint, clear and settle. The smaller size intentionally
  keeps this a practical two-widget measurement rather than demanding two
  maximum-sized images. It reports observed overlapping loads and fallback
  intervals. The gate requires at least one actual overlapping-load cycle.

`--cycles` permits 1–20. Image sizes are bounded multiples of 128. The existing
maximum-size TIFF tile pattern is reproduced without storing a large fixture
in GitHub or this ZIP. Each report records the actual encoded SHA-256, renderer,
backend, initial viewport/scale, build/worker binary hashes, platform and
available Meson build-option and compiler metadata. Logs are retained on
failure; passing JSON is written only after strict stage validation. The
measurement runner fails on missing stage counters, wrong buffer sizes, wrong
order, incomplete cycles, missing destruction evidence or failed native loads.

The old release gate's maximum-size scenario also calls the renderer's explicit
`render_texture` operation. This new test exercises mapped frame rendering and
snapshot node creation without deliberately allocating an additional offscreen
texture. Its RSS and duration are therefore not directly comparable to the old
release-gate numbers. Rerun that original scenario separately with the same
backend/build before evaluating a claimed end-to-end speed or memory gain.

## Optional allocation traces

Install heaptrack or Valgrind/Massif as a development-only tool if available.
The production library has no new dependency. Use a separate evidence directory
and, if profiler overhead causes the existing request deadline to expire,
reduce the profiling image size rather than raising the production timeout:

```sh
xvfb-run -a python3 -B tests/performance/profile_memory.py \
  --build-dir build --evidence-dir build/memory-heaptrack \
  --scenario repeat --single-side 2048 --cycles 3 --profiler heaptrack

xvfb-run -a python3 -B tests/performance/profile_memory.py \
  --build-dir build --evidence-dir build/memory-massif \
  --scenario repeat --single-side 1024 --cycles 2 --profiler massif
```

The runner requires a nonempty trace if a profiler is requested. Inspect the
allocation stacks for GDK memory texture construction, GDK conversion scratch,
renderer uploads, GIO callbacks and retained objects. Profiler-instrumented
latencies must not be compared to unprofiled latencies. Never treat simulated
HDR, headless rendering or these counters as physical display qualification.
Keep logs and traces as build or release artifacts, not in the source tree.

## Completion criteria and next optimization decision

1. Compile and run the new target in the qualified SDK environment.
2. Obtain all three fresh scenario reports, inspecting each stage's allocation
   and current-memory counters. Confirm the complete stage inventory.
3. Attribute large additional allocations with an allocation trace, or record
   why a particular tool is unavailable. Compare live allocations after clear
   and after widget destruction; distinguish allocator/renderer retention from
   a growing live object leak. Do not add a leak heuristic or arbitrary ceiling.
4. Repeat the matching release-gate maximum-size benchmark. Retain the existing
   119-case/138-presentation strict qualification and unchanged public ABI.
5. Modify production code only where evidence identifies avoidable work.
   No speculative optimization, new caching, IPC or rendering architecture is
   part of this priority.

## Actual local verification of this update

The full GTK and codec development toolchain is absent locally (Meson, Vala and
GTK development files unavailable), so the new Vala profiling target has not
been compiled or executed. The repository clone failed DNS resolution. Exact
post-Codex source contexts were retrieved through GitHub, the five edited base
files were verified by Git blob hash, and `git apply --check` and reverse check
passed on those exact files. The update is distributed as an overlay to avoid
reverting any of Codex's other changes or duplicating large fixtures.

| Check | Actual local result |
| --- | --- |
| Original Python tests on local reference tree | 52/52 passed |
| New profiling evidence tests | 6/6 passed, including synthetic child orchestration |
| Declaration documentation on reference tree with exact edited files | 1117/1117 documented |
| Frozen baseline fixture integrity | 100 files and all pixel references, 37 families |
| Standalone C sampler | GCC `-Wall -Wextra -Werror` and UBSan passed |
| Real 16 MiB sampler exercise | Current RSS 1744 → 18160 → 1780 KiB; glibc mapped bytes 0 → 16781312 → 0 |
| Generated 4096 x 4096 float tiled TIFF | 2,529,536 bytes; first and last tiles verified |
| Generated 2048 x 2048 float tiled TIFF | 632,576 bytes; first and last tiles verified |
| Native GTK profiling, heaptrack/Massif and matched target measurement | Not executed; target required |

The 16 MiB probe demonstrates sampler operation only; it is not an ImageView
memory result. The Python synthetic evidence tests exercise the evidence parser
and process orchestration only, not a real decoder. No claimed reduction in
ImageView memory or latency is supported yet. Production source behavior is
unchanged when the profiling macro is disabled.
