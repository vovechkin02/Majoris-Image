# Sequence Measurement Priority 2

## Scope

The qualified event-driven measurement in
[Priority 1](sequence-measurement-priority1.md) established near-40 ms median
publication intervals for all seven animated workloads. A median does not
establish the cadence of expensive late frames or the worst publication
interval. Report these from the existing raw observations before considering
any decoder or playback optimization.

The existing probe starts at frame index count minus eight and records 32
ordered publications across wraparound. Each generated animation has a 40 ms
hold. Production playback, worker routing, the native probe, the test
registration, the publication deadline, pixel checks, painting evidence and
resource accounting are unchanged. No new dependencies are required.

## Reporting contract

Each case has an additive `playback_summary` object, keyed by the existing
baseline and candidate labels when mapped animation observations are present.
A worker-only variant has no playback summary; independent TIFF page cases
have an empty summary object. All previous report fields and raw observations
are retained.

| Field | Meaning |
| --- | --- |
| `overall` | Intervals pooled across all rounds, 32 samples per round |
| `late_frames` | Intervals arriving at the last seven frame indices before wrap, seven samples per round |
| `rounds` | The same overall and late-frame statistics separately for each round, in original order |
| `median_of_round_medians_ms` | The historical Priority 1 comparison statistic |

Each interval summary provides `sample_count`, `median_ms`, `p95_ms` and
`max_ms`. The first interval is measured from playback start; subsequent
intervals subtract consecutive publication timestamps. The p95 uses the
nearest rank (ceiling of 0.95 times the sample count); the maximum is the
largest observed interval. No rounding is applied before calculation.
The wrap to frame zero is included in overall statistics, not the late-frame
subset. At 128 frames, the late-frame subset arrives at indices 121–127;
the same definition applies to the 64-frame patterned APNG case.

These are publication intervals including the configured hold, not isolated
decode times or paint latency. A maximum describes only the sampled window.
Four rounds yield 128 overall and 28 late-frame observations per variant,
not a measurement of every frame in the sequence. The historical manual
ready/paint and worker metrics remain available for diagnosis.

## Reassess retained native measurements

Run from the repository root on the machine retaining Priority 1's raw JSON:

```sh
python3 -B tests/performance/profile_sequences.py \
  --summarize-report build-measurement/playback-comparison-wayland.json \
  --output build-p2-qualification/playback-tail-wayland.json
python3 -B tests/performance/profile_sequences.py \
  --summarize-report build-measurement/playback-comparison-xvfb.json \
  --output build-p2-qualification/playback-tail-xvfb.json
```

Use new output paths. This mode does not launch workers, generate fixtures
or run GTK. It checks that each case contains the declared binary variants
and the expected mapped views for every round, along with integer publication
identifiers, publication ordering, the hold and the existing deadline.
Invalid report structures are rejected without producing a summary. It is
a summary of previously validated evidence,
not independent requalification of original pixels or paint observations.
If the raw files are unavailable, repeat the matched four-round procedure in
the Priority 1 report using the qualified event-driven candidate and original
polling baseline. New profiles automatically include the same summaries.

Review all seven animated cases on both displays, comparing the candidate's
overall and late-frame p95 and maximum alongside the existing worker and
mapped readiness results. Investigate reproducible late-frame costs before
proposing any narrowly scoped runtime change. Do not infer a new performance
gain or regression from a median alone.

## Verification status

The analytical regression uses seven 70 ms final-frame intervals followed by
25 intervals of 40 ms. The overall median stays at 40 ms despite the slow tail.
A second round contains one 90 ms wrap interval and otherwise 40 ms intervals.
Across both rounds, the overall median, p95 and maximum are 40, 70 and 90 ms;
the late-frame median, p95 and maximum are 55, 70 and 70 ms. Tests also cover
nearest-rank behavior, incomplete and reordered playback, worker-only and
page cases, and retained-report output protection. The closure regression also
rejects missing and unexpected variants or mapped views, floating-point and
Boolean publication identifiers, and malformed report structures. A fresh
four-round profile with mocked observations tests the same summary path used
for retained reports.

The closure source checks passed: 1,355 documented declarations, 21 sequence
profiler tests (including the locally compiled native meter), eight
documentation tests, 23 qualification tooling tests, 25 fixture regression
tests, 100 bundled fixtures and 1,856 analytical sequence presentations.

## Debian 13 qualification

The candidate was extracted from the 758-entry closure ZIP with SHA-256
`16cd6f76456ac7bef19ad424095f2b14c9273078824dbdbec3bc20057fbf8a82`.
The source baseline was Priority 1 commit
`ac880e77ff3ccf8338e9c976bf1d7d7e544d76b0`. All 42 production files
matched its Git blobs byte for byte. The 24 LFS pointers matched the
baseline, and each corresponding asset was verified against its pinned
hash and size before hydration in the native build tree.

The release build used Debian 13.5 on WSL2 kernel 6.18.58.1, GCC/G++
14.2.0, Vala 0.56.18, Meson 1.7.0, Ninja 1.12.1, GTK 4.18.6 and GLib
2.84.4. The pinned stack included giflib 5.2.2, libavif 1.2.1, libjxl
0.11.2, libheif 1.23.6 and libultrahdr 2.0.2. Tests used GSK OpenGL
and Mesa 25.0.7 on WSLg 1.0.79 with Weston and Xvfb 21.1.16.
The namespace probe passed. The fixture environment used Python 3.13.5,
Pillow 12.3.0, NumPy 2.2.4 and tifffile 2025.3.30.

The release build and all three native tools compiled with the existing
warning categories. The decoder, shared library and event-driven mapped
probe were byte-identical to their retained Priority 1 builds. The
library retained 44 exported symbols and SONAME `libmajoris-image.so.0`.
The decoder SHA-256 was
`887a2766bc16f5181a0cd8c2cce635c4622941988ec0e6911c59c6efd068a945`.
The shared-library hash was
`35297cce9fa358150abf85fedcd5c3697181359deb65678b4fef96b557634747`.
The event-driven probe hash was
`adedce17d73b1f38e4f665d4f8843038baafe9a6e2db5adbf034528e12fbd12b`.
The retained polling probe was built at
`8cd8bf9742d1b23a7a0fe8ad8b0b1ea9cad7b630` and had hash
`aef0d9caf8a8efb4d3e131f0436486c37707fa23d09665fb619b8d3eb4a5420f`.

| Gate | Observed result |
| --- | --- |
| Declaration documentation | 1,355/1,355 documented |
| Standalone regressions | 8/8 documentation, 23/23 qualification, 25/25 fixture |
| Fixture verification | 100 bundled and 119 strict cases, including the twelve pinned RAW files |
| Analytical sequence verification | 1,856 exact presentations across seven Pillow-readable workloads |
| Wayland mandatory tests | 29/29 passed |
| Xvfb integration | 9/9 passed |
| Profiler regression with native meter | 21/21 passed |
| Foundation | C, Vala, PyGObject, GIR, typelib, exports and SONAME passed |
| Strict | 119 cases across 37 families, 138 independent comparisons and 138 staged-install presentations passed |

The native suites recorded zero failures, skips, timeouts or unexpected
passes. Debian binary construction, installed-only qualification and
machine-isolated autopkgtest remain historical. Physical HDR scanout remains
unverified. Qualification needed no implementation changes beyond the
supplied reporting code and regression tests.

### Retained playback results

The Wayland and Xvfb reports from Priority 1 were reprocessed without
launching the probes again. Both inputs retained all their original
observations and fields, including the two independent TIFF workloads.
The audit independently recomputed nearest-rank p95 from integer
microsecond timestamps, with the first interval measured from zero.
The first seven intervals arrive at the final seven frame indices. The
eighth interval wraps to frame zero and is included only in the overall
statistics. Every animation contributed 32 overall and seven late
samples per round, or 128 and 28 per variant across four rounds. All 128
paint observations per animation and variant were retained. The TIFF
workloads retained worker and mapped page measurements with empty
animation summaries.

Each cell below gives median / p95 / maximum in milliseconds. The
historical median of round medians, per-round statistics, worker elapsed
and CPU time, manual readiness, paint timing, and both levels of RSS
are included in the full comparison tables.

#### WAYLAND

| Workload | Probe | Overall median / p95 / max (ms) | Late median / p95 / max (ms) | Median of round medians (ms) |
| --- | --- | ---: | ---: | ---: |
| apng-independent | Polling | 41.30 / 41.65 / 41.83 | 41.23 / 41.51 / 41.58 | 41.31 |
| apng-independent | Event-driven | 40.63 / 41.12 / 41.33 | 40.74 / 41.03 / 41.04 | 40.61 |
| apng-dependent | Polling | 41.32 / 41.72 / 41.92 | 41.08 / 41.43 / 41.49 | 41.34 |
| apng-dependent | Event-driven | 40.64 / 41.10 / 41.23 | 40.56 / 41.05 / 41.10 | 40.65 |
| gif | Polling | 41.35 / 41.83 / 42.03 | 41.40 / 41.86 / 41.87 | 41.35 |
| gif | Event-driven | 40.66 / 41.13 / 41.28 | 40.64 / 41.04 / 41.04 | 40.70 |
| webp | Polling | 41.24 / 41.74 / 50.88 | 40.58 / 42.38 / 50.88 | 41.25 |
| webp | Event-driven | 40.64 / 41.08 / 41.12 | 40.68 / 41.06 / 41.12 | 40.63 |
| apng-patterned | Polling | 105.03 / 106.63 / 109.48 | 104.89 / 108.69 / 109.48 | 104.94 |
| apng-patterned | Event-driven | 40.66 / 41.08 / 41.18 | 40.60 / 40.99 / 41.06 | 40.64 |
| avif | Polling | 41.29 / 76.84 / 78.80 | 75.96 / 78.13 / 78.80 | 41.27 |
| avif | Event-driven | 40.76 / 67.68 / 68.80 | 66.75 / 68.39 / 68.80 | 40.77 |
| jxl | Polling | 40.77 / 41.37 / 41.59 | 40.55 / 41.25 / 41.25 | 40.78 |
| jxl | Event-driven | 40.66 / 41.07 / 41.16 | 40.66 / 41.09 / 41.09 | 40.64 |

#### XVFB

| Workload | Probe | Overall median / p95 / max (ms) | Late median / p95 / max (ms) | Median of round medians (ms) |
| --- | --- | ---: | ---: | ---: |
| apng-independent | Polling | 41.41 / 41.80 / 41.96 | 41.45 / 41.81 / 41.83 | 41.39 |
| apng-independent | Event-driven | 40.55 / 41.06 / 41.15 | 40.56 / 41.06 / 41.09 | 40.56 |
| apng-dependent | Polling | 41.40 / 41.87 / 42.07 | 41.00 / 41.40 / 41.47 | 41.41 |
| apng-dependent | Event-driven | 40.61 / 41.11 / 41.17 | 40.66 / 41.11 / 41.14 | 40.59 |
| gif | Polling | 41.49 / 41.90 / 42.03 | 41.45 / 41.77 / 41.87 | 41.50 |
| gif | Event-driven | 40.64 / 41.08 / 41.20 | 40.67 / 41.05 / 41.10 | 40.64 |
| webp | Polling | 41.35 / 41.85 / 42.01 | 40.69 / 41.33 / 41.36 | 41.33 |
| webp | Event-driven | 40.64 / 41.12 / 41.17 | 40.75 / 41.12 / 41.12 | 40.64 |
| apng-patterned | Polling | 104.09 / 105.36 / 105.77 | 103.51 / 104.97 / 105.69 | 104.05 |
| apng-patterned | Event-driven | 40.68 / 41.10 / 41.18 | 40.64 / 41.10 / 41.12 | 40.66 |
| avif | Polling | 41.23 / 76.43 / 77.83 | 74.34 / 77.79 / 77.83 | 41.26 |
| avif | Event-driven | 40.75 / 67.34 / 68.78 | 66.15 / 68.01 / 68.78 | 40.76 |
| jxl | Polling | 40.80 / 41.48 / 41.60 | 40.87 / 41.44 / 41.51 | 40.76 |
| jxl | Event-driven | 40.69 / 41.08 / 41.12 | 40.76 / 41.07 / 41.10 | 40.68 |

AVIF consistently exceeded the configured 40 ms hold at late frames.
The event-driven pooled median was 40.76 ms on Wayland and 40.75 ms on
Xvfb. Late-frame medians were 66.75 and 66.15 ms, and late p95 values
were 68.39 and 68.01 ms. The event-driven late median exceeded 65 ms in
every round on both displays. Final-frame manual readiness was 68.3 ms
on Wayland and 67.9 ms on Xvfb. These observations identify where the
sampled latency appears. The combined publication interval alone does
not isolate the decoder, worker transport or host contribution.

Raw inputs remain unchanged under `build-p2-qualification/raw-priority1/`.
The additive `playback-tail-wayland.json` and `playback-tail-xvfb.json`,
full `comparative-performance.md` and the build, ABI, audit and test
records are in `build-p2-qualification/`. The maximum describes the
observed playback window. The reporting change leaves production
performance unchanged.
