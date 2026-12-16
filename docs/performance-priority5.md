# Optimization Priority 5 — Direct JPEG RGBA scanlines

## Scope

Majoris Image 0.1.39, after the supplied Priority 4 orientation overlay.
GitHub main was still at `86e5b4726f3a3207fb0b155f19ddfeed08661fff` when
checked. The JPEG function on that revision was inspected and matches the
Priority 4 input function. Apply Priority 4 before this incremental patch.
No version, fixture, API, ABI, wire protocol, resource limit, ICC policy,
Ultra HDR routing, or orientation change is included.

For RGB and grayscale, select libjpeg-turbo's `JCS_EXT_RGBA` (not RGBX,
whose fourth byte is undefined). Decode each scanline into its final
validated RGBA8 row. Check the four-component output contract before
allocation. The CMYK/YCCK path retains its existing temporary scanline,
Adobe inversion, rounding and ICC channel handling. Existing warnings,
truncation, trailing JPEG, MPF and precision checks remain in place.
Debian's existing libjpeg-dev is supplied by libjpeg-turbo; the alpha
extension is now required. Non-turbo libjpeg builds are not qualified.

At width 4096 the RGB temporary scanline payload (12 KiB) and manual
expansion of 16,777,216 pixels are removed. The final image allocation
is unchanged; no full-image memory reduction is claimed.

## Local verification

Extracted the exact baseline and candidate JPEG routines, geometry and EXIF
helpers, linked the actual Priority 4 orientation implementation and local
libjpeg-turbo 2.1.5. GCC -O2 -Wall -Wextra -Werror. A temporary harness
stubbed ICC conversion (records channel count and preserves its input),
and raw-only geometry. Thus comparisons cover pre-ICC bytes, not actual
ICC transformation or complete worker dispatch. 66 cases matched status,
output bytes and diagnostic text, 805,440,196 output bytes including
geometry. Six existing JPEG fixtures plus 48 generated RGB, grayscale and
CMYK sequential/progressive cases (1x1, 17x13, 64x33, 4096x4096, with and
without a synthetic ICC marker), and 12 truncated/concatenated variants.
Generated images used constant sample values. Six existing fixtures also
passed UBSan. Python regression source compiled; patch forward/reverse
checks passed. The permanent existing raster test adds opaque-alpha and
malformed-stream checks for six JPEG fixtures. No new mandatory test group.

## Local timing

Seven alternating runs per build and case, GCC -O2, 4096x4096 sequential
constant-color JPEG, isolated harness process elapsed time including file
read, decoding, orientation and output to /dev/null. Raw data in
performance-priority5-local.tsv. Median milliseconds:

| Case | Baseline | Candidate |
| --- | ---: | ---: |
| RGB | 65.86 | 33.77 |
| Grayscale | 64.51 | 38.16 |
| CMYK | 119.80 | 148.98 |

RGB and grayscale improve substantially. CMYK shows a local 24.4% timing
regression despite retaining its conversion arithmetic and scratch path.
This is an unresolved performance qualification issue, not a numerical
failure. Investigate on the actual target with matched compiler flags;
if reproduced, isolate the unchanged CMYK loop from the new RGB path or
revert the offending optimization narrowly. Do not change CMYK color math,
add new abstractions, or weaken qualification. No target performance or
whole-pipeline improvement is claimed.

## Target closure

Full worker, GTK, Vala, Meson and Little CMS development environment was
not available locally. On Debian 13, confirm the libjpeg-turbo alpha
extension, compile debug/release, run all 22 mandatory groups and the
existing strict qualification (119 canonical cases, 138 numerical and
138 installed presentations), ABI/GIR, sandbox, cancellation, packaging
and autopkgtest. Compare baseline and candidate complete worker responses
byte-for-byte on the same JPEG fixtures, including ICC RGB/gray/CMYK,
Adobe/non-Adobe CMYK/YCCK, progressive, EXIF, malformed and Ultra HDR.
Repeat representative large JPEG timings and allocation traces with
identical target flags, CPU affinity and alternating order. Preserve raw
results and resolve any material CMYK regression before closing Priority 5.

## Debian 13 target qualification

The incremental patch applied to the qualified Priority 4 commit
`f7ee601d3fc0eaf82a92dc68ca3e61fe14a12939`. The commit containing this
report identifies the final candidate tree. The Priority 4 orientation
source, including its 32 × 32 traversal, retained blob
`cd80781ceb5c29254636719f6f651ec79cccf674`.
The final worker source is blob `ebc0c41368379b2535d55ee305836f22cd5b5fec`.

Ordinary RGB and grayscale feed the final RGBA8 row directly to
libjpeg-turbo's `JCS_EXT_RGBA` decoder. It supplies opaque alpha.
The component contract is checked before allocating the destination.
The specialized CMYK/YCCK reader uses one four-component scratch
scanline. It reads the Adobe flag after each successful scanline, as in
the baseline. The unprofiled path retains the same inversion and
rounded multiplication. The ICC path stores the four original device
samples with the same Adobe inversion and passes them to the existing
Little CMS transform.

The production-worker differential suite covered 91 cases with actual
libjpeg-turbo 2.1.5 and Little CMS 2.16. It matched all 64 successful
complete protocol responses, totaling 817,957,212 bytes, and the
statuses and diagnostics for all 27 rejections. The comparisons
included native RGB and YCbCr, gray, CMYK, YCCK, Adobe marker
variations, progressive and sequential encoding, 4:4:4/4:2:2/4:2:0,
single-pixel, narrow and limit cases, all eight EXIF orientations, real RGB/gray/
CMYK/YCCK ICC profiles, the canonical Ultra HDR gain map, and
malformed, truncated, concatenated, MPF, and over-budget inputs.
Checks used complete response bytes and exact exit status and
diagnostics. Both the combined GCC ASan/UBSan worker with leak
detection and the standalone LeakSanitizer worker passed the same
suite. Clang 19.1.7 compiled the worker translation unit with warnings
treated as errors. The declaration audit passed 1,156/1,156.

### CMYK investigation

The historical 24.4% CMYK slowdown did not reproduce during seven
interleaved `-O2` observations on the Debian target. The screening
linked the production ICC implementation. Its timer covered decoding
through orientation. File loading and checksum generation took place
outside the measured interval. These medians include the supplied
overlay before the final branch split and an early measurement of the
separated CMYK path:

| 4096 × 4096 workload | Priority 4 ms | Supplied overlay ms | Separated path ms |
| --- | ---: | ---: | ---: |
| RGB | 51.38 | 32.37 | 32.25 |
| Grayscale | 50.41 | 36.88 | 36.46 |
| Adobe CMYK | 88.27 | 88.35 | 84.72 |
| Adobe YCCK | 118.80 | 118.82 | 114.27 |
| CMYK with ICC | 3,271.29 | 3,240.42 | 3,199.53 |

The final implementation dispatches once between direct RGBA and
CMYK/YCCK. Within a CMYK scanline, the existing conversion arithmetic
is used only when the worker needs RGB output. With embedded ICC, the
reader forwards device samples and avoids calculating RGB values that
the transform would overwrite. JPEG lifecycle, warnings, EXIF and
dispatch retain their existing paths.

The GCC `-O2` disassembly showed separate read call sites for CMYK
and direct RGBA even in the supplied overlay. That matches the target
observation that sharing the source loop did not itself reproduce the
historical slowdown under this compiler and SDK.

### Build and release results

The clean Debian debug and release builds each passed all 22 mandatory
groups and matched the strict test inventory. The full strict gate
passed all 119 canonical cases across 37 format families, 138 independent
numerical comparisons, and 138 installed GTK presentations. The actual
sandbox, cancellation, concurrency, worker budgets, and lifecycle tests
passed. The optimized Meson installation and the separately installed
Debian binaries each passed all 138 GTK presentations plus the C,
Vala and GIR/typelib consumers. Package version 0.1.39 and the existing
codec SDK were retained.

The final debug installation passed all 138 GTK presentations on an
unchanged retry. Its first attempt timed out in a RAW fixture's GTK
frame-clock assertion while other builds and tests were active. The
QEMU `installed-api` test passed with the final Debian packages.
Package dependency fields, exact public symbols, SONAME and the
installed library's needed libraries matched Priority 4.

### Timing and allocation method

Debian 13.5 on WSL2 was running Linux
`6.18.58.1-microsoft-standard-WSL2` on an AMD Ryzen 7 7700X.
Matched isolated executables used GCC 14.2.0 with `-O0`, `-O2` and
`-O3`, `-std=gnu11 -Wall -Wextra -Werror -ffunction-sections
-fdata-sections`, and logical CPU 15.
Seven fresh processes per variant and configuration used alternating
order. The test driver measured only the JPEG routine and counted
worker-owned scanline allocations at the actual allocation call site.
RSS is the isolated process high-water mark.

Separate release worker runs measured process startup, input, dispatch,
decoding and output to `/dev/null` over seven alternating pairs. The
widget runs used the existing Priority 1 sampling and paint probes,
with a temporary JPEG input check. Each of the two alternating widget
pairs contained three load-and-clear cycles. Consumer load-to-paint
includes the sandboxed worker, response handling and the GTK frame.
The response window measures the interval between response allocation
and response readiness. Worker RSS and GTK consumer RSS are distinct.

In the final `-O2` isolated measurements, 4096 × 4096 RGB improved from
54.53 to 34.23 ms, grayscale from 53.98 to 38.07 ms, Adobe CMYK from
91.84 to 87.35 ms and Adobe YCCK from 122.88 to 119.09 ms. All screened
large CMYK cases improved at all three compiler levels. RGB and gray
each went from one `3 × width` byte scratch scanline to zero, a
12 KiB payload reduction at width 4096. CMYK and YCCK retained their
one `4 × width` byte scanline. Output and codec-internal buffers
follow their existing ownership rules.

The isolated RGB ICC median rose by up to 2.0 ms with overlapping
ranges. The 1 × 31 grayscale debug median rose by roughly 3
microseconds, also within overlapping ranges. Progressive YCCK
showed a 0.07 ms median increase at `-O3`, with overlapping ranges.
The full tables retain these observations.

The complete release worker measured 93.81 → 79.57 ms for large RGB,
92.25 → 84.55 ms for grayscale, 156.68 → 155.09 ms for CMYK, and
200.46 → 198.53 ms for YCCK. The worker measurements below use the
repeat run with an external 30-second deadline. That avoids Python's
timeout-polling granularity observed in the initial worker timings.

The GTK runs used GTK 4.18.6 with `GskGLRenderer` on
`GdkWaylandDisplay`, at scale 1 and a 640 × 480 viewport. All six
load-to-paint timing ranges overlapped, with median changes between
0.4% slower and 1.4% faster. Peak and settled consumer RSS were
comparable. These observations support the isolated and complete
worker improvements. End-to-end paint timings remain within run
variation.

The recorded target data includes [735 isolated observations](performance-priority5-target.tsv)
and [156 worker and GTK observations](performance-priority5-pipeline.tsv).
Every matched isolated checksum passed. The raw build evidence retains
the input SHA-256 identities, individual profiler samples and original
worker timing run.

### Isolated decode timings

| GCC | Workload | Median before / after (ms) | Range before / after (ms) | Reduction | Median peak RSS before / after (KiB) |
| --- | --- | ---: | ---: | ---: | ---: |
| -O0 | rgb-large | 104.388 / 34.204 | 102.881–106.140 / 33.510–34.310 | +67.2% | 68,376 / 68,400 |
| -O0 | gray-large | 103.688 / 38.153 | 102.673–104.754 / 37.999–39.143 | +63.2% | 68,248 / 68,280 |
| -O0 | cmyk-large | 152.879 / 133.464 | 148.954–163.062 / 132.785–134.970 | +12.7% | 68,908 / 68,932 |
| -O0 | ycck-large | 182.243 / 164.734 | 179.071–190.726 / 163.909–166.857 | +9.6% | 72,216 / 72,248 |
| -O0 | ycck-progressive | 18.487 / 17.397 | 17.760–19.314 / 16.826–17.856 | +5.9% | 12,900 / 12,932 |
| -O0 | rgb-progressive | 11.377 / 6.935 | 11.030–12.185 / 6.687–7.795 | +39.0% | 10,796 / 10,780 |
| -O0 | rgb-small | 0.042 / 0.037 | 0.037–0.050 / 0.035–0.050 | +12.3% | 2,452 / 2,460 |
| -O0 | rgb-one | 0.041 / 0.040 | 0.035–0.063 / 0.036–0.045 | +3.4% | 2,428 / 2,480 |
| -O0 | gray-narrow | 0.036 / 0.039 | 0.031–0.048 / 0.031–0.059 | -9.2% | 2,452 / 2,472 |
| -O0 | rgb-icc | 143.792 / 141.660 | 142.106–149.013 / 139.124–149.004 | +1.5% | 23,664 / 23,664 |
| -O0 | gray-icc | 113.472 / 110.182 | 112.255–118.455 / 108.667–114.526 | +2.9% | 25,560 / 25,556 |
| -O0 | cmyk-icc | 227.187 / 223.379 | 226.728–233.378 / 220.270–225.929 | +1.7% | 24,828 / 24,820 |
| -O0 | cmyk-nonadobe | 12.756 / 10.894 | 12.216–13.823 / 10.679–11.309 | +14.6% | 6,924 / 6,960 |
| -O0 | cmyk-icc-large | 3602.207 / 3533.085 | 3592.849–3655.980 / 3521.560–3655.884 | +1.9% | 338,348 / 338,312 |
| -O0 | ycck-icc | 241.106 / 231.776 | 235.312–264.552 / 225.976–235.964 | +3.9% | 29,700 / 29,696 |
| -O2 | rgb-large | 54.532 / 34.226 | 53.078–56.196 / 33.194–40.141 | +37.2% | 68,372 / 68,388 |
| -O2 | gray-large | 53.977 / 38.071 | 52.804–63.083 / 37.881–39.135 | +29.5% | 68,244 / 68,260 |
| -O2 | cmyk-large | 91.844 / 87.348 | 90.357–97.467 / 86.120–88.333 | +4.9% | 68,884 / 68,908 |
| -O2 | ycck-large | 122.885 / 119.090 | 121.836–126.565 / 116.534–130.750 | +3.1% | 72,256 / 72,220 |
| -O2 | ycck-progressive | 14.469 / 14.319 | 13.965–14.864 / 13.877–14.739 | +1.0% | 12,960 / 12,952 |
| -O2 | rgb-progressive | 8.323 / 7.000 | 7.908–8.840 / 6.714–7.220 | +15.9% | 10,764 / 10,788 |
| -O2 | rgb-small | 0.045 / 0.040 | 0.039–0.077 / 0.037–0.047 | +12.7% | 2,456 / 2,468 |
| -O2 | rgb-one | 0.036 / 0.037 | 0.034–0.039 / 0.034–0.121 | -2.2% | 2,456 / 2,456 |
| -O2 | gray-narrow | 0.038 / 0.037 | 0.032–0.045 / 0.034–0.042 | +2.5% | 2,456 / 2,464 |
| -O2 | rgb-icc | 126.510 / 128.382 | 124.616–131.267 / 123.882–135.311 | -1.5% | 23,664 / 23,632 |
| -O2 | gray-icc | 102.933 / 101.473 | 101.435–109.661 / 99.022–110.564 | +1.4% | 25,536 / 25,552 |
| -O2 | cmyk-icc | 213.379 / 210.541 | 204.773–218.712 / 203.229–213.964 | +1.3% | 24,800 / 24,836 |
| -O2 | cmyk-nonadobe | 9.337 / 7.670 | 9.077–9.758 / 7.448–8.426 | +17.9% | 6,908 / 6,956 |
| -O2 | cmyk-icc-large | 3373.101 / 3322.114 | 3342.423–3398.088 / 3298.567–3384.885 | +1.5% | 338,296 / 338,292 |
| -O2 | ycck-icc | 211.761 / 207.119 | 208.013–217.496 / 206.165–219.863 | +2.2% | 29,684 / 29,684 |
| -O3 | rgb-large | 48.756 / 34.525 | 46.618–54.355 / 34.067–36.366 | +29.2% | 68,396 / 68,380 |
| -O3 | gray-large | 47.233 / 38.487 | 45.891–57.228 / 37.741–44.854 | +18.5% | 68,264 / 68,264 |
| -O3 | cmyk-large | 81.380 / 79.144 | 80.866–88.775 / 78.510–83.994 | +2.7% | 68,908 / 68,884 |
| -O3 | ycck-large | 117.665 / 109.295 | 113.020–121.923 / 108.642–120.277 | +7.1% | 72,232 / 72,252 |
| -O3 | ycck-progressive | 13.835 / 13.901 | 13.349–14.436 / 13.324–14.738 | -0.5% | 12,968 / 12,972 |
| -O3 | rgb-progressive | 7.625 / 6.649 | 7.576–8.572 / 6.561–7.254 | +12.8% | 10,780 / 10,824 |
| -O3 | rgb-small | 0.040 / 0.038 | 0.039–0.042 / 0.036–0.046 | +5.3% | 2,496 / 2,436 |
| -O3 | rgb-one | 0.038 / 0.038 | 0.037–0.045 / 0.036–0.040 | +0.7% | 2,484 / 2,484 |
| -O3 | gray-narrow | 0.036 / 0.036 | 0.033–0.039 / 0.035–0.042 | -0.4% | 2,436 / 2,484 |
| -O3 | rgb-icc | 125.710 / 127.706 | 123.993–135.943 / 123.675–171.986 | -1.6% | 23,664 / 23,632 |
| -O3 | gray-icc | 101.618 / 100.152 | 100.759–107.551 / 97.973–110.977 | +1.4% | 25,592 / 25,552 |
| -O3 | cmyk-icc | 205.129 / 203.778 | 203.163–213.101 / 201.182–239.653 | +0.7% | 24,836 / 24,824 |
| -O3 | cmyk-nonadobe | 8.165 / 7.388 | 7.584–8.427 / 7.075–7.721 | +9.5% | 6,940 / 6,984 |
| -O3 | cmyk-icc-large | 3342.671 / 3287.927 | 3307.926–3393.838 / 3275.290–3329.708 | +1.6% | 338,304 / 338,304 |
| -O3 | ycck-icc | 215.103 / 211.273 | 208.793–237.225 / 206.063–225.555 | +1.8% | 29,696 / 29,708 |

### Complete worker and ImageView timings

| Scope | Workload | Median before / after (ms) | Range before / after (ms) | Reduction | Median peak RSS before / after (KiB) | Median settled RSS before / after (KiB) | Median response window before / after (ms) |
| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: |
| worker | ycck-large | 200.463 / 198.527 | 196.674–207.556 / 197.319–207.378 | +1.0% | 150,952 / 150,904 | — | — |
| worker | rgb-large | 93.814 / 79.569 | 92.150–98.531 / 78.358–82.225 | +15.2% | 150,816 / 150,812 | — | — |
| worker | rgb-icc | 176.787 / 168.284 | 169.865–183.657 / 165.911–170.439 | +4.8% | 106,196 / 106,224 | — | — |
| worker | gray-large | 92.245 / 84.549 | 90.915–100.835 / 82.586–88.215 | +8.3% | 150,728 / 150,744 | — | — |
| worker | cmyk-large | 156.676 / 155.087 | 153.883–165.613 / 153.625–159.729 | +1.0% | 150,888 / 150,852 | — | — |
| worker | cmyk-icc | 255.910 / 255.966 | 248.153–266.543 / 248.340–260.919 | -0.0% | 107,052 / 107,120 | — | — |
| gtk | ycck-large | 1828.120 / 1829.246 | 1812.043–1895.609 / 1817.099–1928.582 | -0.1% | 641,112 / 640,746 | 422,868 / 422,496 | 1230.0 / 1226.9 |
| gtk | rgb-large | 1673.137 / 1660.653 | 1643.157–1727.245 / 1637.247–1720.614 | +0.7% | 637,034 / 636,838 | 418,854 / 418,612 | 1229.6 / 1231.1 |
| gtk | rgb-icc | 552.188 / 544.424 | 529.902–694.107 / 529.582–717.980 | +1.4% | 325,924 / 325,606 | 287,516 / 287,572 | 312.2 / 313.4 |
| gtk | gray-large | 1647.563 / 1654.242 | 1641.433–1745.407 / 1636.345–1717.601 | -0.4% | 637,232 / 637,110 | 419,052 / 418,884 | 1228.9 / 1227.5 |
| gtk | cmyk-large | 1728.640 / 1727.088 | 1710.491–1796.064 / 1716.785–1798.928 | +0.1% | 636,822 / 637,084 | 418,642 / 418,840 | 1229.6 / 1230.2 |
| gtk | cmyk-icc | 636.727 / 630.601 | 624.454–784.131 / 620.779–788.500 | +1.0% | 325,766 / 325,414 | 287,604 / 287,380 | 312.6 / 312.2 |

## Completion

Priority 5 passed the Debian 13 acceptance criteria. Byte-exact
production comparisons include real ICC transforms and the existing
Ultra HDR dispatch. The scanline allocation is gone for ordinary RGB
and grayscale, and the reported material CMYK regression did not
reproduce. The covered CMYK and YCCK performance results, including
the small progressive timing movement, are retained above. Source
review found the change limited to the existing private JPEG decoder
and its raster regression coverage. Fixtures, tolerances, package
requirements and the Priority 1–4 implementations and reports were
preserved.

Raw qualification, sanitizer, worker-comparison and profiler logs
remain under `build/priority5/`. Installed Debian and VM evidence
are in `build/priority5-debian-installed/` and
`build/priority5-autopkgtest/`. Physical HDR display qualification
remains a separate hardware check.
