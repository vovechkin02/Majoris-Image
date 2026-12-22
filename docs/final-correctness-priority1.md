# Final Correctness Priority 1 — lifecycle and decoder response

Baseline: commit `89a7a2b789006c338d7740a7b95114acc7cd99dd` (0.1.39).
This is a focused viewing-only correction, distinct from the earlier Viewing
Priority 1 memory work. The source version and public ABI remain unchanged.

## Implementation

- Treat playback restarted during synchronous playing-property notification
  as a newer action. Cancel the interrupted manual selection without starting
  a decoder. An animation timer and the private selection entry point both
  refuse to overwrite an active selection. A private GTK-context generation
  records selection intent before cancellation callbacks and playing
  notifications, including accepted same-frame selections that do not decode.
  The interrupted request cannot overwrite a newer selection even if no
  asynchronous request remains. Check caller cancellation after notifications
  before returning from a same-frame request. Normal play, pause, and manual
  selection retain their existing behavior.
- Match initial load's atomic first-cause policy for caller cancellation and
  deadline expiry. Snapshot classification before emitting playback property
  changes. Failed or canceled selections do not replace the ready presentation.
  Native verification found that Vala 0.56 creates an implicit `GTask` with
  the caller's cancellation token. Its finish operation could replace an
  already recorded timeout with `IOError.CANCELLED`. The existing stalled-load
  regression reproduced the same error during a synchronous FAILED-state
  notification. The public load and selection entry points now use explicit
  GLib tasks with automatic finish-time cancellation checking disabled.
  The Vala implementation retains responsibility for the caller token, the
  deadline, and every cancellation check.
- Validate integer alpha when the worker declares an opaque source. For RGBA8
  the alpha byte must be 255; for RGBA16 both alpha bytes must be 255 regardless
  of byte order. Scan the existing pixel-aligned 1 MiB receive chunks, only for
  opaque integer responses. There is no extra payload allocation, second
  whole-image pass, new protocol field, or change to alpha-bearing images.
  Cancellation remains checked between chunks.

## Regressions

- Mapped GIF: a host restarts playback from a playing notification during
  manual selection; the interrupted request reports cancellation, no competing
  manual selection starts, and automatic playback advances correctly. The
  regression verifies that the notification starts no competing decoder and
  allows a legitimate automatic request to be pending by the time the async
  cancellation callback runs. Also select the
  current frame from the pause notification and verify that the older request
  is canceled without replacing the ready presentation. Cancel a same-frame
  request from the notification and require cancellation and unchanged ready
  pixels. Restore a real manual transition between different GIF frames,
  including texture replacement, before the timing assertions.
- Mandatory isolated selection test: a two-page fake TIFF stalls on page 1;
  a cross-thread caller cancellation returns cancellation, while deadline
  expiry followed by late caller cancellation returns timeout. The last
  ready metadata and texture survive both, and a subsequent load reuses
  preparation capacity. The real 20-second deadline and sandbox are preserved.
  The existing stalled-load deadline regression now also cancels the caller
  from the FAILED notification and requires the original timeout and failed state.
- Synthetic RGBA8 and RGBA16 responses exceed one receive chunk. Reject
  nonopaque alpha in the final pixel when alpha is undeclared, including
  each individual RGBA16 alpha byte. Accept opaque controls and transparent
  alpha-declared controls. The earlier trailing-response tests retain valid
  opaque prefixes so they continue to test trailing-data rejection.

## Debian 13 native qualification

The qualification ran on the native Linux filesystem of Debian 13.5 under
WSL2. The clean debugoptimized build used GCC/G++ 14.2.0, Vala 0.56.18,
Meson 1.7.0, Ninja 1.12.1, GTK 4.18.6, GLib 2.84.4, GObject Introspection
1.84.0, Bubblewrap 0.12.0 and Python 3.13.5. Codec versions included KTX
4.4.2, astcenc 5.2, detex 0.1.2, pinned bcdec, LibRaw 0.21.4, libheif 1.23.6
and libultrahdr 2.0.2. The independent reference environment used Pillow
12.3.0, NumPy 2.2.4, tifffile 2025.3.30 and OpenCV 4.14.0.

The initially missing specialist SDKs were installed as native Debian
packages. The libheif 1.23.6 ISO gain-map API and Ultra HDR CMake probe
compatibility patches in [packaging](packaging.md) were required to build
libultrahdr 2.0.2 with HEIF support against a single libheif library. The
existing single-task compatibility patches were retained. The HEIF-enabled
library generated and decoded the test gain map to 32 × 32 finite, opaque
linear half-float pixels with RGB values of 2.0. All source color and
gain-map fidelity assertions passed with this SDK.
The installed local package revisions were `libheif1`
1.23.6-2~deb13u1+majoris1 and `libuhdr2` 2.0.2+majoris2.

| Check | Result |
| --- | --- |
| Declaration documentation | 1,290/1,290 passed |
| Core Python regressions | 56/56 passed |
| Frozen fixtures | 100 cases, 37/37 families and all reference hashes passed |
| Memory profiler regressions | 12/12 passed |
| Native GTK/Vala build | Passed |
| Mandatory Meson tests | 28 passed, zero failed, skipped, unexpected passes or timed out |
| Foundation qualification | Installed C, Vala and PyGObject consumers, GIR/typelib, exact exports, public signatures, SONAME and dependency metadata passed |
| Strict format qualification | 119 fixture cases, 138 independent numerical comparisons, 138 installed presentations, twelve camera RAW files, maximum SDR/HDR, concurrent admission and extended codec/sequence checks passed |
| Actual Wayland session | Five targeted SDR, HDR fallback and viewing interaction tests passed |
| Debian binary packages | `dpkg-checkbuilddeps` and `dpkg-buildpackage -us -uc -b` passed, including all 28 tests. The runtime, development and introspection packages were installed and the multiarch installed-only strict API and presentation gate passed. |

The release gate used the existing pinned LFS corpus, and `git lfs fsck`
passed. The initial local 80-reference opacity and synthetic generator
checks are retained from the earlier source-only verification. The native
suite now exercises the actual sandbox, receiver and GTK selection paths.
The public API, 44 allowed exports (42 required and two compiler support
symbols), and SONAME `libmajoris-image.so.0` were verified against the
existing contract. Vala's generated C and nested GIR namespace warnings
remain visible. The compiler also reports private Vala callback entry
points as unused because their callers are in the handwritten C task bridge.
There were no warnings from the handwritten production task bridge.

The Debian build produced `libmajoris-image-0`, `libmajoris-image-dev`, and
`gir1.2-majorisimage-0.1`, all version 0.1.39 for amd64. The runtime package
contains the expected shared library and private decoder. The development
package contains the linker symlink, header, pkg-config metadata, VAPI,
Vala dependency list, and GIR XML. The introspection package contains the
typelib and declares the GTK and GLib typelibs. Package dependencies and the
installed SONAME were verified. The build's existing `dh_shlibdeps` warning
about the decoder's direct libzstd link remains visible. Private regression
executables and profiling tools are absent from the production packages.

The actual WSLg compositor advertised no Wayland color-management interface.
Physical HDR scanout and manual physical-display input qualification remain
unverified. Automated viewport readback and HDR fallback passed.

## Matched performance verification

Baseline `89a7a2b789006c338d7740a7b95114acc7cd99dd` and the final candidate
used identical debugoptimized builds, codec versions, GTK 4.18.6, GLib
2.84.4, the same profiling sources, identical fixture hashes, and a
640 × 480 viewport at scale 1. Xvfb used the OpenGL GSK renderer. Two
alternating rounds reversed baseline/candidate order, with three cycles
per fresh process. All 32 raster profiles passed the pixel and memory
evidence checks. Each row below gives baseline / candidate medians over
six cycles, in milliseconds.

| Workload | Preparation | Response receive | Load to ready | Ready to paint | Readback |
| --- | ---: | ---: | ---: | ---: | ---: |
| SDR repeat | 5117.3 / 5136.7 | 4918.2 / 4934.2 | 5128.6 / 5148.6 | 677.8 / 683.4 | 11.3 / 10.7 |
| SDR replace | 5122.0 / 5147.8 | 4917.9 / 4938.1 | 5134.0 / 5160.8 | 716.5 / 669.2 | 10.6 / 10.7 |
| PQ repeat | 4381.7 / 4396.2 | 3507.2 / 3519.2 | 4393.5 / 4407.1 | 476.6 / 468.0 | 11.4 / 11.4 |
| PQ replace | 4401.3 / 4403.3 | 3509.4 / 3518.7 | 4422.8 / 4423.3 | 437.9 / 474.4 | 12.0 / 11.3 |
| HLG repeat | 4177.4 / 4197.0 | 3507.9 / 3518.9 | 4187.8 / 4208.6 | 462.7 / 481.3 | 12.1 / 11.5 |
| HLG replace | 4187.0 / 4196.2 | 3507.6 / 3516.4 | 4208.1 / 4217.3 | 490.3 / 462.3 | 11.1 / 11.8 |
| Float repeat | 6325.2 / 6335.7 | 4939.5 / 4936.7 | 6333.4 / 6343.6 | 316.4 / 319.2 | 10.8 / 11.0 |
| Float replace | 6342.2 / 6336.4 | 4940.4 / 4936.7 | 6363.1 / 6358.5 | 327.0 / 337.9 | 11.0 / 10.8 |

The maximum SDR QOI is 8192 × 8192; the PQ and HLG PNGs are 6000 × 4000;
the floating-point TIFF is 4096 × 4096. Median load-to-ready increases
were at most 0.53%, with response receive increases under 0.42% on the
integer workloads. The floating-point workload acts as a control for
the integer opacity scan. The ready-to-paint times varied across cycles;
the largest relative increase (PQ replace) had overlapping observed ranges.
No material unexplained regression was observed and the validation remained
enabled throughout the measurements.

The memory results are baseline / candidate medians in KiB of two process
reports per row. Peak RSS is the maximum observed kernel HWM per process;
peak PSS is the maximum of the sampled PSS counters per process. The raw
reports also retain PSS after clearing, stage deltas and allocator counters.

| Workload | Peak RSS | Peak sampled PSS | Cleared RSS | Destroyed RSS | Destroyed PSS |
| --- | ---: | ---: | ---: | ---: | ---: |
| SDR repeat | 1,901,224 / 1,900,804 | 1,264,806 / 1,264,696 | 1,029,144 / 1,029,026 | 1,029,144 / 1,029,026 | 1,002,658 / 1,002,548 |
| SDR replace | 1,900,014 / 1,900,516 | 1,263,992 / 1,264,360 | 1,028,326 / 1,028,678 | 1,028,326 / 1,028,678 | 1,001,844 / 1,002,212 |
| PQ repeat | 1,596,346 / 1,594,990 | 1,136,692 / 1,135,384 | 694,464 / 693,100 | 474,586 / 473,222 | 448,056 / 446,746 |
| PQ replace | 1,595,136 / 1,595,158 | 1,135,850 / 1,135,355 | 787,320 / 786,854 | 787,320 / 786,854 | 760,842 / 760,347 |
| HLG repeat | 1,595,276 / 1,595,456 | 1,135,852 / 1,136,028 | 693,582 / 693,734 | 160,074 / 160,226 | 133,580 / 133,762 |
| HLG replace | 1,595,188 / 1,595,286 | 1,135,934 / 1,135,936 | 787,438 / 787,432 | 787,438 / 473,802 | 760,926 / 447,298 |
| Float repeat | 1,293,936 / 1,294,100 | 963,833 / 963,956 | 597,370 / 597,420 | 597,370 / 597,420 | 570,611 / 570,732 |
| Float replace | 1,292,986 / 1,294,138 | 962,713 / 964,930 | 596,202 / 598,416 | 596,202 / 598,416 | 569,489 / 571,706 |

Heaptrack paint-only measurements on the maximum SDR raster identified
the same 977.92 MB peak allocation group in Mesa Gallium in both builds,
with call stacks through GTK's GSK renderer. Both also recorded a single
268.44 MB native source allocation at `ImageLoader`'s response allocation.
The separate traces exercised actual mapped painting without viewport
readback. Peak whole-process RSS was 1,327,540 / 1,327,564 KiB. The retained
RSS variation after destruction, particularly for HLG, is consistent with
renderer allocation lifetime variability. The evidence supports no new
Majoris-owned source allocation or material increase in peak memory.

### Animation and cancellation

The identical temporary GIF and stalled indexed-response probes used the
same mapped viewport and fake worker on both revisions. Twelve samples per
revision produced the following baseline / candidate medians in milliseconds.

| Measurement | Baseline / candidate |
| --- | ---: |
| Manual GIF selection to ready | 18.141 / 18.291 |
| Manual selection ready to paint | 11.359 / 11.115 |
| Automatic GIF advance, including frame hold | 81.448 / 81.294 |
| Automatic advance ready to paint | 2.846 / 2.808 |
| Caller cancellation to indexed completion | 0.594 / 0.584 |

All probes confirmed frame replacement, preserved ready content on cancellation,
and zero occupied preparation slots after the canceled request.

### Actual Wayland performance

Eight additional reports ran repeated clear cycles on the real WSLg Wayland
session using the same GSK OpenGL renderer, viewport, scale and fixtures.
The three-cycle medians and peak RSS observations are baseline / candidate.

| Workload | Ready (ms) | Peak RSS (KiB) |
| --- | ---: | ---: |
| SDR | 5121.8 / 5134.4 | 1,948,368 / 1,951,048 |
| PQ | 4418.1 / 4420.2 | 1,645,112 / 1,645,700 |
| HLG | 4198.2 / 4213.8 | 1,645,496 / 1,645,464 |
| Float | 6353.0 / 6361.1 | 1,343,508 / 1,343,500 |

### Retained evidence

The native build directory `build-final-p1/` contains `foundation-evidence/`,
`strict-evidence/`, `package-installed-evidence/`, and `performance-evidence/`.
The source checks, compiler logs, mandatory test logs, package inspection,
SDK evidence and real Wayland protocol inventory are retained in the build
qualification evidence. The performance evidence includes the raw JSON and
event logs, fixture hashes, median TSVs, matched probe source and scripts,
and raw Heaptrack traces and allocation reports.
