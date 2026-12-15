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

## Results on Debian 13

The overlay was already present in checkout `24b902f23c38309b17ad74dfae124eaae2163e85`. Its files matched the supplied ZIP byte for byte. All five Git blob identities matched baseline `c00152c831a1fd09898ce5b47ee69a741d3585e4`, and the patch checked in the forward direction on that baseline and in reverse on the overlay checkout.

The first full concurrent run exposed a harness allocation issue. A view could lose its viewport when its sibling became ready first. The profiling window now gives the two views equal widths. The corrected target passed a two-cycle native concurrent smoke test, then completed all three full five-cycle scenarios in separate processes. The production widget, renderer policy, codec SDK restrictions, and preparation limits were preserved.

### Environment and identity

| Item | Value |
| --- | --- |
| Platform | Debian 13 under WSL2, x86-64 Linux 6.18.58.1, glibc 2.41 |
| Compiler and build | GCC/G++ 14.2.0 and Vala 0.56.18, Meson 1.7.0, default `debug` build with optimization level 0 for measurements to match the prior release gate. The ordinary `release` configuration also compiled. |
| GTK and renderer | GTK 4.18.6, `GskGLRenderer` on `GdkWaylandDisplay`, scale 1, 640 × 480. GTK selected WSLg Wayland with `xvfb-run` present and default renderer and backend variables. |
| 4096 TIFF | 2,529,536 bytes, SHA-256 `a0e7240d6406fd63e2f20c00fb9e50a197b40e4574f3bfa34cca8ccf8eab4b64` |
| 2048 TIFF | 632,576 bytes, SHA-256 `f29683dfdeaf5c60858c4a059ea6433b8da8a209a74a16d3133f1895aa1f3fda` |
| Profiling executable SHA-256 | `b3fa453b036dd73523da5859b37b24b973e54a8d91baaf925fd56779a7cfa205` |
| Isolated decoder SHA-256 | `fbc4368a52bbcf8fa2928aed0e405e29611ef50c8bbb9a002c32d2e66fbe3168` |

### Stage and lifecycle measurements

The detailed tables list every sampled stage from the first cycle, including both concurrent preparations in timestamp order. RSS, PSS, VmHWM, anonymous and private page counters are in KiB. Arena, mapped and payload sizes are bytes. Arena plus mapped bytes describe glibc-accounted live allocations, including newly reserved pages. Elapsed time starts at `cycle-start`. The lifecycle tables track each settled cycle, final clear and destruction. The full JSON retains every stage from all five cycles. VmHWM and current RSS are read through separate kernel interfaces, so individual samples can differ slightly.

### Repeat

4096 × 4096 per widget. Peak sampled RSS **1,033,680 KiB**. Peak VmHWM **1,338,188 KiB**.

| First cycle stage | RSS | PSS | VmHWM | Anonymous | Private clean | Private dirty | Arena used | Mapped | Live allocator bytes | Payload bytes | Elapsed ms |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| `mapped` | 199,472 | 133,403 | 199,472 | 96,692 | 412 | 96,756 | 100,848,496 | 3,686,400 | 104,534,896 | 0 | -4.0 |
| `cycle-start` | 199,472 | 133,399 | 199,472 | 96,692 | 412 | 96,756 | 100,848,496 | 3,686,400 | 104,534,896 | 0 | 0.0 |
| `encoded-ready` | 201,948 | 135,905 | 201,948 | 99,164 | 416 | 99,228 | 100,850,272 | 7,884,800 | 108,735,072 | 2,529,536 | 50.5 |
| `response-allocated` | 202,044 | 135,589 | 202,044 | 99,168 | 436 | 99,232 | 100,862,256 | 276,324,352 | 377,186,608 | 268,435,456 | 473.9 |
| `response-ready` | 464,188 | 397,737 | 464,188 | 361,312 | 444 | 361,376 | 100,861,792 | 276,324,352 | 377,186,144 | 268,435,456 | 5,701.1 |
| `native-ready` | 464,188 | 397,737 | 464,188 | 361,312 | 444 | 361,376 | 100,864,704 | 276,324,352 | 377,189,056 | 268,435,456 | 5,706.6 |
| `fallback-start` | 464,188 | 397,737 | 464,188 | 361,312 | 444 | 361,376 | 100,861,952 | 276,324,352 | 377,186,304 | 268,435,456 | 5,712.1 |
| `fallback-measure-strip` | 464,188 | 397,737 | 464,188 | 361,312 | 444 | 361,376 | 100,861,184 | 276,324,352 | 377,185,536 | 1,048,576 | 5,727.5 |
| `fallback-measured` | 464,188 | 397,737 | 464,188 | 361,312 | 444 | 361,376 | 100,861,136 | 276,324,352 | 377,185,488 | 0 | 5,864.2 |
| `fallback-allocated` | 464,192 | 397,741 | 464,192 | 361,316 | 444 | 361,380 | 100,861,136 | 410,546,176 | 511,407,312 | 134,217,728 | 5,870.0 |
| `fallback-map-strip` | 464,704 | 398,253 | 464,704 | 361,828 | 444 | 361,892 | 100,861,136 | 410,546,176 | 511,407,312 | 1,048,576 | 5,881.0 |
| `fallback-mapped` | 595,264 | 529,260 | 595,264 | 492,388 | 444 | 492,452 | 100,861,136 | 410,546,176 | 511,407,312 | 134,217,728 | 7,595.5 |
| `fallback-ready` | 595,264 | 529,260 | 595,264 | 492,388 | 444 | 492,452 | 100,861,136 | 410,546,176 | 511,407,312 | 134,217,728 | 7,602.1 |
| `ready` | 595,264 | 529,260 | 595,264 | 492,388 | 444 | 492,452 | 100,861,248 | 410,546,176 | 511,407,424 | 0 | 7,609.2 |
| `painted` | 1,031,268 | 964,758 | 1,031,268 | 926,924 | 444 | 928,328 | 101,339,872 | 853,749,760 | 955,089,632 | 0 | 8,014.7 |
| `cleared` | 638,044 | 570,958 | 1,029,920 | 533,700 | 444 | 533,952 | 101,339,136 | 451,088,384 | 552,427,520 | 0 | 8,046.0 |
| `cycle-end` | 638,044 | 570,958 | 1,029,920 | 533,700 | 444 | 533,952 | 101,339,088 | 451,088,384 | 552,427,472 | 0 | 8,303.1 |

| Observation | RSS KiB | PSS KiB | VmHWM KiB | Arena used bytes | Mapped bytes | Load to paint ms | Overlap load / fallback ms |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Mapped | 199,472 | 133,403 | 199,472 | 100,848,496 | 3,686,400 | — | — |
| Cycle 1 settled | 638,044 | 570,958 | 1,029,920 | 101,339,088 | 451,088,384 | 8,014.7 | — |
| Cycle 2 settled | 640,456 | 573,812 | 1,338,052 | 101,331,568 | 451,088,384 | 7,834.9 | — |
| Cycle 3 settled | 640,456 | 600,174 | 1,338,164 | 101,331,568 | 451,088,384 | 7,825.6 | — |
| Cycle 4 settled | 640,456 | 601,143 | 1,338,188 | 101,331,824 | 451,088,384 | 7,746.4 | — |
| Cycle 5 settled | 640,456 | 600,089 | 1,338,188 | 101,332,496 | 451,088,384 | 7,752.9 | — |
| Final clear | 640,456 | 601,089 | 1,338,188 | 101,332,496 | 451,088,384 | — | — |
| Destroyed | 637,792 | 599,667 | 1,338,188 | 101,120,016 | 451,088,384 | — | — |

### Replace

4096 × 4096 per widget. Peak sampled RSS **1,033,452 KiB**. Peak VmHWM **1,337,680 KiB**.

| First cycle stage | RSS | PSS | VmHWM | Anonymous | Private clean | Private dirty | Arena used | Mapped | Live allocator bytes | Payload bytes | Elapsed ms |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| `mapped` | 199,224 | 159,477 | 199,224 | 96,444 | 45,264 | 96,508 | 100,847,456 | 3,686,400 | 104,533,856 | 0 | -3.9 |
| `cycle-start` | 199,224 | 159,477 | 199,224 | 96,444 | 45,264 | 96,508 | 100,847,456 | 3,686,400 | 104,533,856 | 0 | 0.0 |
| `encoded-ready` | 201,700 | 161,953 | 201,700 | 98,916 | 45,268 | 98,980 | 100,848,928 | 7,884,800 | 108,733,728 | 2,529,536 | 50.5 |
| `response-allocated` | 201,796 | 161,584 | 201,796 | 98,920 | 45,296 | 98,984 | 100,858,688 | 276,324,352 | 377,183,040 | 268,435,456 | 458.2 |
| `response-ready` | 463,940 | 425,144 | 463,940 | 361,064 | 46,712 | 361,128 | 100,857,984 | 276,324,352 | 377,182,336 | 268,435,456 | 5,597.8 |
| `native-ready` | 463,940 | 424,973 | 463,940 | 361,064 | 46,508 | 361,128 | 100,860,976 | 276,324,352 | 377,185,328 | 268,435,456 | 5,603.7 |
| `fallback-start` | 463,940 | 424,927 | 463,940 | 361,064 | 46,508 | 361,128 | 100,858,304 | 276,324,352 | 377,182,656 | 268,435,456 | 5,608.7 |
| `fallback-measure-strip` | 463,940 | 424,149 | 463,940 | 361,064 | 45,300 | 361,128 | 100,857,184 | 276,324,352 | 377,181,536 | 1,048,576 | 5,623.1 |
| `fallback-measured` | 463,940 | 424,144 | 463,940 | 361,064 | 45,300 | 361,128 | 100,857,184 | 276,324,352 | 377,181,536 | 0 | 5,750.9 |
| `fallback-allocated` | 463,944 | 424,148 | 463,944 | 361,068 | 45,300 | 361,132 | 100,857,184 | 410,546,176 | 511,403,360 | 134,217,728 | 5,756.7 |
| `fallback-map-strip` | 464,456 | 424,660 | 464,456 | 361,580 | 45,300 | 361,644 | 100,857,184 | 410,546,176 | 511,403,360 | 1,048,576 | 5,768.2 |
| `fallback-mapped` | 595,016 | 555,217 | 595,016 | 492,140 | 45,300 | 492,204 | 100,857,184 | 410,546,176 | 511,403,360 | 134,217,728 | 7,449.6 |
| `fallback-ready` | 595,016 | 555,217 | 595,016 | 492,140 | 45,300 | 492,204 | 100,857,184 | 410,546,176 | 511,403,360 | 134,217,728 | 7,458.0 |
| `ready` | 595,016 | 555,217 | 595,016 | 492,140 | 45,300 | 492,204 | 100,857,632 | 410,546,176 | 511,403,808 | 0 | 7,465.8 |
| `painted` | 1,031,020 | 992,224 | 1,031,020 | 926,676 | 46,840 | 928,080 | 101,336,960 | 853,749,760 | 955,086,720 | 0 | 7,932.8 |
| `cycle-end` | 1,031,020 | 990,609 | 1,031,020 | 926,676 | 45,424 | 926,864 | 101,336,912 | 853,749,760 | 955,086,672 | 0 | 8,192.8 |

| Observation | RSS KiB | PSS KiB | VmHWM KiB | Arena used bytes | Mapped bytes | Load to paint ms | Overlap load / fallback ms |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Mapped | 199,224 | 159,477 | 199,224 | 100,847,456 | 3,686,400 | — | — |
| Cycle 1 settled | 1,031,020 | 990,609 | 1,031,020 | 101,336,912 | 853,749,760 | 7,932.8 | — |
| Cycle 2 settled | 1,033,452 | 993,991 | 1,337,656 | 101,329,104 | 853,749,760 | 8,025.7 | — |
| Cycle 3 settled | 1,033,452 | 993,999 | 1,337,680 | 101,329,184 | 853,749,760 | 7,831.8 | — |
| Cycle 4 settled | 1,033,452 | 961,503 | 1,337,680 | 101,329,552 | 853,749,760 | 9,022.3 | — |
| Cycle 5 settled | 1,033,452 | 973,669 | 1,337,680 | 101,330,080 | 853,749,760 | 7,854.7 | — |
| Final clear | 640,228 | 580,445 | 1,337,680 | 101,329,408 | 451,088,384 | — | — |
| Destroyed | 637,564 | 579,055 | 1,337,680 | 101,116,960 | 451,088,384 | — | — |

### Concurrent

2048 × 2048 per widget. Peak sampled RSS **616,440 KiB**. Peak VmHWM **767,904 KiB**.

| First cycle stage | RSS | PSS | VmHWM | Anonymous | Private clean | Private dirty | Arena used | Mapped | Live allocator bytes | Payload bytes | Elapsed ms |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| `mapped` | 199,652 | 140,390 | 199,652 | 96,736 | 13,668 | 96,800 | 100,863,280 | 3,686,400 | 104,549,680 | 0 | -4.2 |
| `cycle-start` | 199,652 | 140,390 | 199,652 | 96,736 | 13,668 | 96,800 | 100,863,280 | 3,686,400 | 104,549,680 | 0 | 0.0 |
| `encoded-ready` | 199,668 | 140,406 | 199,668 | 96,748 | 13,672 | 96,812 | 103,036,848 | 3,686,400 | 106,723,248 | 632,576 | 17.6 |
| `encoded-ready` | 199,756 | 139,672 | 199,756 | 96,748 | 12,688 | 96,812 | 102,975,936 | 3,686,400 | 106,662,336 | 632,576 | 49.0 |
| `response-allocated` | 199,764 | 139,345 | 199,764 | 96,752 | 12,692 | 96,816 | 102,988,192 | 70,799,360 | 173,787,552 | 67,108,864 | 166.3 |
| `response-allocated` | 199,828 | 139,409 | 199,828 | 96,816 | 12,692 | 96,880 | 102,987,616 | 137,912,320 | 240,899,936 | 67,108,864 | 170.2 |
| `response-ready` | 330,840 | 271,523 | 330,840 | 227,828 | 13,700 | 227,892 | 102,987,040 | 137,912,320 | 240,899,360 | 67,108,864 | 1,548.1 |
| `native-ready` | 330,840 | 271,523 | 330,840 | 227,828 | 13,700 | 227,892 | 102,989,024 | 137,912,320 | 240,901,344 | 67,108,864 | 1,553.1 |
| `fallback-start` | 330,840 | 271,523 | 330,840 | 227,828 | 13,700 | 227,892 | 102,986,672 | 137,912,320 | 240,898,992 | 67,108,864 | 1,556.7 |
| `response-ready` | 330,840 | 271,523 | 330,840 | 227,828 | 13,700 | 227,892 | 102,985,040 | 137,912,320 | 240,897,360 | 67,108,864 | 1,559.7 |
| `fallback-measure-strip` | 330,840 | 271,523 | 330,840 | 227,828 | 13,700 | 227,892 | 102,984,976 | 137,912,320 | 240,897,296 | 1,048,576 | 1,562.6 |
| `native-ready` | 330,840 | 271,523 | 330,840 | 227,828 | 13,700 | 227,892 | 102,984,976 | 137,912,320 | 240,897,296 | 67,108,864 | 1,565.3 |
| `fallback-start` | 330,848 | 271,531 | 330,844 | 227,832 | 13,700 | 227,900 | 102,982,848 | 137,912,320 | 240,895,168 | 67,108,864 | 1,570.2 |
| `fallback-measure-strip` | 330,848 | 271,531 | 330,848 | 227,836 | 13,700 | 227,900 | 102,982,656 | 137,912,320 | 240,894,976 | 1,048,576 | 1,575.8 |
| `fallback-measured` | 330,848 | 271,531 | 330,848 | 227,836 | 13,700 | 227,900 | 102,982,656 | 137,912,320 | 240,894,976 | 0 | 1,595.0 |
| `fallback-allocated` | 330,852 | 271,535 | 330,852 | 227,840 | 13,700 | 227,904 | 102,982,656 | 171,470,848 | 274,453,504 | 33,554,432 | 1,600.6 |
| `fallback-measured` | 331,260 | 271,943 | 331,188 | 228,176 | 13,700 | 228,312 | 102,982,656 | 171,470,848 | 274,453,504 | 0 | 1,609.0 |
| `fallback-map-strip` | 331,368 | 272,051 | 331,368 | 228,356 | 13,700 | 228,420 | 102,982,656 | 205,029,376 | 308,012,032 | 1,048,576 | 1,613.8 |
| `fallback-allocated` | 331,416 | 272,099 | 331,376 | 228,364 | 13,700 | 228,468 | 102,982,656 | 205,029,376 | 308,012,032 | 33,554,432 | 1,617.1 |
| `fallback-map-strip` | 332,704 | 273,387 | 332,660 | 229,648 | 13,700 | 229,756 | 102,982,656 | 205,029,376 | 308,012,032 | 1,048,576 | 1,626.3 |
| `fallback-mapped` | 395,744 | 336,427 | 395,628 | 292,616 | 13,700 | 292,796 | 102,982,656 | 205,029,376 | 308,012,032 | 33,554,432 | 2,019.0 |
| `fallback-ready` | 396,236 | 336,919 | 396,124 | 293,112 | 13,700 | 293,288 | 102,982,656 | 205,029,376 | 308,012,032 | 33,554,432 | 2,025.1 |
| `fallback-mapped` | 396,392 | 337,075 | 396,392 | 293,380 | 13,700 | 293,444 | 102,982,656 | 205,029,376 | 308,012,032 | 33,554,432 | 2,030.7 |
| `fallback-ready` | 396,392 | 337,075 | 396,392 | 293,380 | 13,700 | 293,444 | 102,982,736 | 205,029,376 | 308,012,112 | 33,554,432 | 2,036.0 |
| `ready` | 396,392 | 337,075 | 396,392 | 293,380 | 13,700 | 293,444 | 102,982,864 | 205,029,376 | 308,012,240 | 0 | 2,040.1 |
| `ready` | 396,392 | 337,075 | 396,392 | 293,380 | 13,700 | 293,444 | 101,932,720 | 205,029,376 | 306,962,096 | 0 | 2,045.0 |
| `painted` | 616,424 | 556,659 | 616,424 | 511,944 | 13,828 | 512,452 | 101,253,264 | 428,744,704 | 529,997,968 | 0 | 2,323.9 |
| `cleared` | 419,800 | 360,035 | 614,624 | 315,320 | 13,828 | 315,828 | 101,317,312 | 227,401,728 | 328,719,040 | 0 | 2,357.2 |
| `cycle-end` | 419,800 | 360,035 | 614,624 | 315,320 | 13,828 | 315,828 | 101,317,264 | 227,401,728 | 328,718,992 | 0 | 2,613.3 |

| Observation | RSS KiB | PSS KiB | VmHWM KiB | Arena used bytes | Mapped bytes | Load to paint ms | Overlap load / fallback ms |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Mapped | 199,652 | 140,390 | 199,652 | 100,863,280 | 3,686,400 | — | — |
| Cycle 1 settled | 419,800 | 360,035 | 614,624 | 101,317,264 | 227,401,728 | 2,323.9 | 1,991.1 / 454.9 |
| Cycle 2 settled | 419,800 | 360,035 | 658,692 | 101,251,520 | 227,401,728 | 2,261.8 | 2,005.6 / 461.9 |
| Cycle 3 settled | 419,800 | 387,287 | 658,692 | 101,251,840 | 227,401,728 | 2,272.0 | 2,005.8 / 436.5 |
| Cycle 4 settled | 419,800 | 387,319 | 767,904 | 101,317,760 | 227,401,728 | 2,338.9 | 2,081.4 / 481.8 |
| Cycle 5 settled | 321,500 | 288,931 | 767,904 | 102,225,264 | 126,726,144 | 2,278.5 | 2,045.9 / 468.2 |
| Final clear | 321,500 | 288,931 | 767,904 | 102,225,264 | 126,726,144 | — | — |
| Destroyed | 318,836 | 287,599 | 767,904 | 102,132,400 | 126,726,144 | — | — |

### Attribution and retention

- The first 4096 repeat cycle gained **262,144 KiB RSS** between response allocation and reception. Creating the native GDK texture and starting the fallback left RSS and glibc mapped bytes unchanged. These stages share the response backing store. The nominal source buffer is 256 MiB.
- The first fallback pass sampled a **1,048,576-byte** linear strip. The second pass populated **128 MiB** of SDR output and increased first-cycle RSS by 131,072 KiB between the start of fallback and `ready`. Fallback preparation from start to ready took about 1.89 s in that cycle. This includes both passes and texture construction.
- First repeat paint increased RSS from **595,264 to 1,031,268 KiB** and glibc mapped bytes by **443,203,584 bytes**. The concurrent first paint increased RSS from **396,392 to 616,424 KiB** after both loads were ready. The size and timing, together with the renderer stacks, identify GTK/Mesa rendering allocations as the principal additional consumer cost. The process measurements cannot separate GPU allocations or identify every intermediate resource inside the driver.
- The first repeat clear released about 384 MiB of glibc mapped allocations, consistent with release of both pixel stores. Settled RSS plateaued at 640,456 KiB after the second cycle. Mapped bytes stayed at 451,088,384 through destruction. Replacement kept current pixels resident at each settled boundary and converged to approximately the same memory after its final clear. The high water of about 1.34 million KiB was above sampled paint RSS, so some additional transient residency occurred between samples.
- Both concurrent load and fallback intervals overlapped in **all five cycles**. The first four settled at 419,800 KiB and cycle five settled at 321,500 KiB. This and successful slot reuse across all cycles show that retained allocations can be released during subsequent GTK activity. The five-cycle observations show a plateau or release, with no evidence of growing live widget allocations. They do not identify the reachability or lifetime of every retained renderer allocation.

### Allocation stacks

Heaptrack recorded three real 2048 × 2048 repeat cycles. Its peak heap was
393.31 MB. It attributed about 67.11 MB to the decoded-response store in
`ImageLoader.read_response_async` and 33.55 MB to the SDR output in
`create_sdr_fallback`. The merged report showed 289.51 MB for the Mesa
Gallium allocation group, including stacks through GTK and
`gsk_renderer_render`. Merged stack peaks are directional attribution
and should not be added together. GIO callbacks appeared on the response
and fallback stacks as asynchronous dispatch. The sampled native texture
handoff preserved the original pixel store.

The filtered `download_strip` stacks recorded 1,536 calls each through
`g_malloc` and `g_malloc0`, including GBytes slices and GDK object allocation.
The live strip payload was 1 MiB. Conversion and allocation frequency are
CPU-cost candidates. Of 205.29 MB still allocated at process exit in
Heaptrack, 202.67 MB reached the Mesa allocation group. This includes renderer
and process initialization paths. The settled RSS and allocator series
support a retention plateau across the measured cycles. Internal driver
frame names are limited by the available symbols. Heaptrack runtime and RSS
include profiler overhead.

### Original benchmark and qualification

The original maximum HDR benchmark, including explicit `gsk_renderer_render_texture`, ran as part of the fresh strict gate. It measured **3,009.2 ms** and **1,002,036 KiB** consumer peak RSS using the same encoded TIFF identity. The historical 2,967.8 ms and 1,001,964 KiB are close to the new measurement. This milestone achieved no measured memory or speed improvement.

| Check | Result |
| --- | --- |
| Opt-in target and normal build | Passed. The native 128 × 128 smoke test exercised load, fallback, paint, clear and destruction. |
| Evidence parser and documentation | Passed. All 1,120 detected declarations were documented. |
| Foundation and strict release | 21/21 mandatory Meson groups passed in each gate. Strict retained 119 cases, 138 independent numerical selections, 138 mapped installed presentations and all 37 families. |
| ABI, installed consumers and sandbox | Passed the release contracts. The profiler is opt-in and has no symbol in the production export list. |
| Debian packages | Built successfully. The package listings and dependency metadata contain neither the profiler executable nor a profiler dependency. |

Raw evidence is in `build/memory-smoke-final/`, `build/memory-priority1-complete/`, `build/memory-heaptrack-complete/`, `build/priority1-foundation-evidence/`, and `build/priority1-release-evidence/`. The package log is `build/priority1-debian.log`. These results describe consumer memory under WSLg. Physical HDR remains outside this measurement.

### Evidence-based follow-up

| Production location | Measured cost | Expected benefit and complexity | Fidelity, lifecycle and security considerations |
| --- | --- | --- | --- |
| `src/gtk/image-view.vala`, `ImageView.snapshot`, and the GSK GL rendering path | About 426 MiB additional first-paint RSS at 4096 and renderer-backed retention after clear | Profile the same workloads on another GPU and renderer to isolate upload staging and cache residency. Removing a demonstrated redundant renderer copy could address the largest component. Complexity is high until the individual driver allocations are identified. | Preserve GTK rendering and full-resolution native and fallback precision. Keep any backing storage alive until GTK releases it. Avoid a private renderer, forced allocator trimming or cache changes based only on RSS. |
| `src/gtk/texture-color.c`, `download_strip` and `create_sdr_fallback` | About 1.89 s fallback in the first 4096 cycle, two conversion passes and 1 MiB live strip buffers | Benchmark reusing bounded conversion scratch and reducing conversion and allocation churn. This targets CPU time and temporary allocations. Complexity is moderate. | Preserve the global peak calculation, pixel precision, alpha, color state and cancellation checkpoints. Keep scratch bounded separately for each admitted preparation. |
| `src/core/image-loader.vala`, `read_response_async` | 256 MiB mandatory source storage, with 5.23 s between first-cycle allocation and validated reception in the debug profiling build | Separate worker decode, pipe reception and float validation before considering a focused validation improvement. The observed native texture handoff already shares storage. Complexity is moderate to high. | Preserve exact byte, geometry, finite sample and straight-alpha validation. Keep the original IPC and worker isolation. |
