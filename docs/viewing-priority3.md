# Viewing Priority 3 — large-raster rendering performance

Baseline: GitHub HEAD `fefb1d21c65f03bbcd2da19d9f1a2d89fde313c2`
(0.1.39, Viewing Priorities 1 and 2). The preceding native qualification
reported consumer peak RSS of 1,383,580 KiB for the maximum SDR raster and
1,249,896/1,249,516 KiB for large PQ/HLG PNGs under Xvfb. See
[qualification](qualification.md) for the baseline evidence. These are whole
process high-water marks, not proof of leaking image buffers or GPU memory.

## Implementation

- Map consecutive identical linear RGB samples in a row once. Copy the prior
  mapped RGB codes; calculate every alpha code independently. The image-wide
  peak, mastering hint, gamut compression, transfer, rounding, stride and
  row-level cancellation semantics are unchanged. No cache allocation,
  lookup table, approximated transfer, parallelism or additional buffer.
- Extend the existing opt-in Vala consumer and Python evidence runner with
  the same maximum SDR QOI (8192 x 8192) and pinned 24 MP PQ/HLG PNGs
  (6000 x 4000) as the release qualification. Existing float TIFF and
  single, replacement, concurrent and queued scenarios remain available.
  Large integer workloads run one view at a time to avoid changing policy.
- Record preparation, actual mapped frame-clock paint, a separate
  synchronized viewport-only readback, clear and destruction, along with
  existing RSS/PSS, anonymous/private pages and allocator counters. The
  runner verifies source and strip sizes, stage order, bounded admission,
  readback and pinned PNG hashes; it retains the raw event stream.
  The paint-only diagnostic runs a fresh mapped consumer without an offscreen
  renderer pass; its report explicitly records that readback was not performed.
  Default runs still require viewport pixel validation. The SDR fixture must be
  red, the float fixture must retain positive green and lower blue, and the
  PQ/HLG fixtures must show opaque neutral bands with increasing brightness
  (native HDR may clip highlights in an 8-bit readback).
- Nothing changes the public ABI, full-resolution source, HDR selection,
  fallback storage, sandbox, codec support or allocation ceilings. There is
  no renderer-specific production code.

## Initial local verification (retained history)

GCC -O2 with warnings treated as errors and a separate UBSan build passed
the tone-map unit test, including the independent exact reference, randomized
finite samples, padded rows, repeated RGB with differing alpha, signed zero,
gamut and cancellation. Two interleaved scalar comparisons of the baseline
and candidate used 2048 x 2048 float RGBA, fixed peak and hint of 4, random
alpha, four alternating rounds with the median of the last three per binary.
Every output RGBA16 code was identical.

| Apply-only workload | Baseline (s), run 2 | Candidate (s), run 2 |
| --- | ---: | ---: |
| Flat bands (three RGB values, alternating by row) | 0.247073 | 0.011326 |
| Horizontal red ramp (0.125 to 4, green 0.5, blue 0.25) | 0.298032 | 0.299177 |
| Random RGB (-0.25 to 4) | 0.332342 | 0.322904 |

The first comparison gave 0.245057/0.010664, 0.277057/0.289468 and
0.352726/0.323264 seconds respectively. This shows a large benefit on
flat regions, variable results on gradients and no observed output changes.
It is a microbenchmark, not end-to-end renderer evidence and not a measured
memory reduction. The measurements do not justify more complex caching.

The consecutive-color optimization was additionally compared using two
locally available ordinary photographs (scikit-learn's `china.jpg` and
`flower.jpg`, not bundled). Both were resized to 2048 x 1366 with bilinear
sampling, converted from sRGB to linear RGB, multiplied by four, and given
opaque alpha. The baseline and candidate were compiled with GCC -O2.
Six rounds alternated execution order, with the first round excluded and
the median of the remaining five reported. All RGBA16 codes agreed in
each round.

| Workload | Baseline (ms) | Candidate (ms) |
| --- | ---: | ---: |
| china.jpg | 170.264 | 111.189 |
| flower.jpg | 131.296 | 106.073 |

These are photographic inputs synthetically upcast for scalar testing, not
native HDR capture or end-to-end GTK measurements. The input file SHA-256
values are respectively
`8378025ad2519d649d02e32bd98990db4ab572357d9f09841c2fbfbb4fefad29` and
`a77f6ec41e353afdf8bdff2ea981b2955535d8d83294f8cfa49cf4e423dd5638`.

The initial declaration documentation check passed (1254/1254); the 56 core Python
regressions passed and the frozen 100-case corpus covers all 37 format
families. Ten of eleven profiler regressions passed locally, including
nonzero stage-delta attribution, strict paint-only evidence and corrupted
pinned fixture rejection; the real float TIFF generator test could not run
because tifffile is absent. The GTK/Vala
toolchain is absent on this execution host. No fresh native GUI, installed
consumer, target RSS, package or physical HDR qualification is claimed.

## Native measurement procedure

Build the same debugoptimized configuration for the baseline and candidate.
Copy only the updated `tests/performance/profile-hdr.vala` and
`tests/performance/profile_memory.py` into a disposable checkout of the
baseline so both revisions have identical probes. Use the same GTK, worker,
display, renderer, viewport geometry and system conditions. For each checkout:

```sh
meson compile -C build profile-hdr-memory majoris-image-decode
for workload in sdr pq hlg; do
    for scenario in repeat replace; do
        xvfb-run -a python3 -B tests/performance/profile_memory.py \
            --build-dir build --evidence-dir "build/p3-$workload-$scenario" \
            --workload "$workload" --scenario "$scenario" --cycles 3
        xvfb-run -a python3 -B tests/performance/profile_memory.py \
            --build-dir build --evidence-dir "build/p3-$workload-$scenario-paint" \
            --workload "$workload" --scenario "$scenario" --cycles 3 --paint-only
    done
done
xvfb-run -a python3 -B tests/performance/profile_memory.py \
    --build-dir build --evidence-dir build/p3-float --scenario all --cycles 3
xvfb-run -a python3 -B tests/performance/profile_memory.py \
    --build-dir build --evidence-dir build/p3-float-paint --scenario all --cycles 3 --paint-only
```

Run alternating fresh processes, using a new evidence directory for each
run. Repeat on the actual target Wayland session without Xvfb, keeping the
renderer fixed for each comparison. Preserve the logs, JSON, environment
metadata and fixture hashes. Compare stage samples, latency and RSS/PSS,
including after clear and destruction. The additional viewport readback
may allocate renderer resources. The report now separates READY-to-painted
(`paint_hwm_delta_kib`) and painted-to-readback
(`readback_hwm_delta_kib`) high-water-mark increments. The latter field
replaces the previous READY-to-readback calculation; do not compare its old
and new values as equivalent. `readback_duration_us` measures the
painted-to-readback interval; `readback_elapsed_us` remains cycle-relative.
In paint-only runs, all readback-specific fields are null, not zero.
Compare the two modes in fresh processes to examine readback effects on
retained renderer resources. Paint can occur during preparation; these
boundaries do not by themselves attribute allocations to a particular
library or distinguish GPU memory. High-water marks are cumulative across
cycles. Use the existing optional heaptrack/massif switch when attribution
needs more evidence; do not compare instrumented latency with ordinary runs.

Run all 27 mandatory Meson tests, the foundation and strict release gates
and package build unchanged. Verify that ordinary and large HDR images retain
the same numerical and rendered pixels. Pursue additional production
changes only when the target traces identify a material, safely avoidable
allocation or rendering cost. Do not lower resolution, truncate native
precision, change HDR defaults or loosen memory/sandbox bounds to improve
measurements. The subsequent target measurements address repeated/resident
RSS and identify whether actual compositor HDR qualification is available.

## Debian 13 native performance verification

The candidate and exact preceding revision were built on Debian 13.5 with
GCC 14.2, Vala 0.56.18, Meson 1.7.0, GTK 4.18.6 and GLib 2.84.4. Both used
debugoptimized builds, the same two profiler files, a 640 × 480 viewport,
scale 1, and GskGLRenderer. The independently built workers had identical
`.text` sections. The profiler is non-installed, and its instrumentation
symbol is absent from the production shared library.

The first run exposed a decrease in Linux's reported VmHWM after clearing a
texture (1,292,028 to 1,290,340 KiB). The evidence runner now preserves each
raw kernel reading as `kernel_hwm_kib` and uses the largest observed reading
through the current sample for stage deltas. A regression checks both the raw
decrease and the derived maximum. Invalid, missing and nonpositive counters,
stage ordering and payload checks still fail closed. The initial log remains
available. The full retry passed with fresh evidence directories.

### Matched Xvfb observations

Each row shows baseline/candidate values from fresh consumer processes with
three cycles. Latencies are medians in milliseconds. Peak HWM is the maximum
observed process high-water reading in KiB. Retained RSS is sampled after
clearing and destroying the view. Paint-only runs omit viewport readback.

| Workload / scenario / mode | READY ms | READY to paint ms | Readback ms | Peak HWM KiB | Destroyed RSS KiB |
| --- | ---: | ---: | ---: | ---: | ---: |
| SDR repeat / readback | 5202 / 5171 | 801 / 711 | 10.1 / 9.8 | 1901744 / 1902404 | 1029848 / 1031104 |
| SDR repeat / paint | 5167 / 5211 | 700 / 728 | — | 1899920 / 1900444 | 1028620 / 1028704 |
| SDR replace / readback | 5198 / 5198 | 703 / 704 | 9.9 / 9.8 | 1901876 / 1902788 | 1029884 / 1031240 |
| SDR replace / paint | 5205 / 5208 | 715 / 756 | — | 1900100 / 1900840 | 1028232 / 1028500 |
| PQ repeat / readback | 4992 / 4420 | 546 / 513 | 11.1 / 11.0 | 1596720 / 1596724 | 788736 / 788920 |
| PQ repeat / paint | 4978 / 4407 | 516 / 501 | — | 1591476 / 1591620 | 781248 / 781600 |
| PQ replace / readback | 4995 / 4469 | 549 / 510 | 10.9 / 11.2 | 1596448 / 1596980 | 788856 / 788976 |
| PQ replace / paint | 4992 / 4430 | 512 / 489 | — | 1592200 / 1591944 | 781560 / 781504 |
| HLG repeat / readback | 4864 / 4233 | 515 / 512 | 10.8 / 10.9 | 1598388 / 1597260 | 790512 / 789128 |
| HLG repeat / paint | 4873 / 4221 | 539 / 510 | — | 1591476 / 1591940 | 781204 / 154304 |
| HLG replace / readback | 4896 / 4228 | 527 / 516 | 10.7 / 10.3 | 1596852 / 1596680 | 788768 / 788808 |
| HLG replace / paint | 4879 / 4265 | 526 / 513 | — | 1591700 / 1591784 | 781500 / 154612 |
| Float repeat / readback | 6403 / 6458 | 397 / 376 | 10.0 / 10.8 | 1294676 / 1294796 | 597664 / 597864 |
| Float repeat / paint | 6405 / 6406 | 421 / 370 | — | 1290024 / 1289812 | 592784 / 592488 |
| Float replace / readback | 6386 / 6451 | 361 / 401 | 9.7 / 10.1 | 1294908 / 1294712 | 597988 / 597656 |
| Float replace / paint | 6440 / 6449 | 391 / 345 | — | 1290020 / 1289948 | 592476 / 592828 |
| Float concurrent / readback | 1839 / 1786 | 78 / 155 | 9.2 / 8.9 | 721380 / 719948 | 374264 / 373576 |
| Float concurrent / paint | 1866 / 1859 | 86 / 78 | — | 720148 / 609728 | 372256 / 371520 |
| Float queued / readback | 1050 / 1086 | 60 / 62 | 8.6 / 9.9 | 410508 / 410064 | 410508 / 410064 |
| Float queued / paint | 1081 / 1053 | 66 / 58 | — | 423928 / 396092 | 383096 / 396092 |

The PQ/HLG READY medians improved by approximately 11–13%, with almost
identical large-raster peaks. The SDR control and float ramp READY medians
were essentially unchanged. The lower HLG paint-only retained RSS and some
concurrent/queued peaks vary with renderer resource release and timing. The
readback cases do not establish a general reduction in retained memory.

The first repeat-cycle deltas and peak sampled PSS support the attribution:

| Workload | Peak sampled PSS KiB | READY to paint HWM increase KiB | Paint to readback HWM increase KiB | Destroyed PSS KiB |
| --- | ---: | ---: | ---: | ---: |
| SDR | 1255641 / 1256909 | 904120 / 904132 | 1224 / 2440 | 993493 / 994761 |
| PQ | 1127371 / 1127590 | 655432 / 655444 | 2912 / 2536 | 752363 / 752582 |
| HLG | 1129166 / 1127699 | 655536 / 655716 | 3792 / 3004 | 754158 / 752691 |
| Float | 954383 / 954642 | 468040 / 468020 | 4868 / 4872 | 561159 / 561418 |

Paint-only SDR still retained approximately 1 GiB after destruction. A separate
candidate paint-only heaptrack run (one cycle, excluded from timing comparisons)
reported 1.25 GB peak tracked heap, of which 977.92 MB was attributed to Mesa
Gallium allocation call sites reached through GTK and `gsk_renderer_render`.
Two large rendering-stack allocations accounted for 357.91 MB and 268.44 MB.
The library's 268.44 MB response allocation was the full-resolution RGBA8
payload. The post-paint clear reduced RSS by approximately 262 MiB in the
ordinary SDR runs. The dominant additional memory is therefore in the
renderer allocation and upload path even without viewport readback. The trace
does not identify physical GPU memory or establish a library-owned leak.
No renderer-specific workaround or further production allocation change is
justified by these observations.

### Native Wayland observations

The actual WSLg desktop advertised `rdp-0`, 3840 × 2160 at 60 Hz, and no
Wayland color-management interface. All eight representative fresh-process
readback sessions used GskGLRenderer with GdkWaylandDisplay, scale 1. The
candidate viewing-interaction integration test also passed on this session.

| Workload | READY ms baseline/candidate | Paint ms | Readback ms | Peak HWM KiB | Destroyed RSS KiB |
| --- | ---: | ---: | ---: | ---: | ---: |
| SDR | 5189 / 5186 | 757 / 795 | 11.6 / 11.5 | 1951048 / 1949108 | 1074496 / 1075064 |
| PQ | 5018 / 4433 | 516 / 508 | 12.0 / 11.7 | 1643448 / 1646432 | 831480 / 831352 |
| HLG | 4880 / 4247 | 512 / 528 | 11.1 / 11.7 | 1646768 / 1646496 | 831724 / 831588 |
| Float | 6414 / 6459 | 411 / 400 | 11.2 / 10.8 | 1344184 / 1344260 | 642864 / 642756 |

SDR red and the HDR fallback pixel progression checks passed. Physical HDR
and actual native HDR scanout cannot be qualified on this compositor, even
if Windows HDR is enabled. The simulated native HDR destination checks in
the mandatory native suite continue to pass.

The raw logs, full per-cycle JSON, compiler and environment metadata,
fixture hashes and `matched-summary.csv` are under `build-priority3/` in the
working tree. Xvfb evidence directories begin `evidence-retry-`, Wayland
directories begin `evidence-wayland-`; the heaptrack trace and summary are
retained separately. Forty Xvfb and eight Wayland scenario reports passed.

### Release qualification and scope closure

The clean native build and profiler compiled successfully. Declaration
documentation coverage is 1,255/1,255, core Python regressions 56/56,
profiler regressions 12/12, and mandatory Meson tests 27/27 with zero failures,
skips, unexpected passes or timeouts. All 100 frozen cases and 37 format
families were verified. The foundation and strict release gates passed,
including 119 qualified cases, 138 independent numerical comparisons, 138
installed presentations, maximum-size SDR/HDR viewport verification, twelve
external camera RAW fixtures and concurrent HDR preparation. Debian binary
package construction passed with all 27 tests. Runtime, development and
introspection contents and dependency metadata were inspected.

The sole production source change is the exact consecutive-color reuse in
the existing tone mapper. The remainder consists of test-only instrumentation,
validation, regressions and documentation. No new production dependency,
public interface, decoder, renderer-specific behavior or resource policy was
introduced. The native automated Priority 3 investigation is complete.
Actual physical HDR output remains blocked by the compositor capability.
