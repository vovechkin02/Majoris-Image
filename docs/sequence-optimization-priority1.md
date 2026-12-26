# Sequence Optimization Priority 1 — JPEG XL indexed viewing

## Scope

Based on `6c53d10018cbd18283af60c77f1b11a0a8511fb9`, whose measured long JPEG XL
animation took approximately 0.7 seconds for each 40 ms frame. The optimization
targets repeated JPEG XL selection only; the first load and standard worker
requests retain decoding of every displayed frame. It introduces no public API, installed
dependency, persistent decoder, decoded-frame cache, speculative request,
color policy, or resource-limit change.

## Implementation and validation boundary

The widget already retains immutable GLib.Bytes for an accepted animation.
The initial worker traverses all displayed frames and establishes the count
and accepts the sequence only after successful displayed-frame decoding and
validation of the selected presentation. When selecting a frame of that very
same retained source, the host passes the accepted count via the private
`--validated-jxl-index INDEX COUNT` worker option. The private argument is not
a public API or a general-purpose validator for arbitrary bytes; invoking it
directly requires successful validation of the identical source first.
Ordinary `--image-index` and default requests continue decoding every frame,
including subsequent displayed-frame compressed data. Every replacement source
must pass this same ordinary decode before it can be used for optimized selection.
This is the existing libjxl acceptance boundary, not a check of arbitrary
trailing container bytes or unrelated metadata.

libjxl's `JxlDecoderSkipFrames` suppresses output of earlier displayed frames
while retaining any required reconstruction dependencies. At the chosen
coalesced frame the worker stops, reuses the known frame count and executes
the existing color and output handling. The target must be produced; a
missing output, non-animation, non-JXL input, out-of-range index or count
is rejected. An in-range supplied count is trusted, not independently counted
again: misuse of the private option on different or unvalidated bytes can accept
a truncated tail or incorrect count. Only the host's paired immutable source
and accepted count authorize this option; direct callers must use the ordinary
request unless they have independently satisfied that precondition. The normal response header is unchanged. The host still checks
returned format, count, animation and looping metadata before publication.
Cancellation, admission, sandboxing and deadlines remain unchanged.
Validation reuse is scoped to the lifetime of the retained immutable bytes;
file paths, filenames, and content hashes are not used as validation tokens.

## Regression and target qualification

The existing indexed-worker test adds tiny and 128-frame independent
animations, cropped dependent frames, lossy independent and dependent frames,
zero-duration internal reference frames, custom ICC profiles (including 16-bit
straight alpha), 16-bit PQ with straight alpha, first/middle/last/backward
selection, malformed tails on ordinary requests, and private argument bounds. Compare complete metadata and RGBA
payloads against ordinary requests; compare analytical pixels and the
frozen animation references independently. The mapped interaction test
checks selection, replacement with a truncated source, reload and clear.
The existing selection cancellation/deadline integration registration also
exercises a command-sensitive sandbox test worker. It requires ordinary initial
loads, count-bearing JPEG XL selections in both directions (including index
zero), a fresh ordinary load for replacement with a different count, ordinary
TIFF page selection, and ordinary reloading after clear. Incorrect command
routing fails even when the requested pixels would otherwise be correct.
The sequence profiler evidence regression additionally checks the private
worker command. No new mandatory test registration is required.

Run the existing Debian 13 release build, all mandatory tests, foundation,
strict and installed-only gates from [testing](TESTING.md), along with
Debian package and mapped Wayland/Xvfb verification. Follow the matched
measurement commands in [Final Correctness Priority 2](final-correctness-priority2.md)
and add `--candidate-validated-jxl` to the candidate/baseline invocation.
For the JPEG XL workload, the first worker sample is always a complete load
in both variants; only the next three candidate samples use the validated
selection request. The report identifies each request mode. Other workloads
remain identical. For each variant the mapped widget naturally uses its own
production selection behavior. Measure all four manual selections, playback
hold/paint/advance, CPU and memory; do not equate native subset decode time
with actual displayed frame cadence.

## Original local evidence (not production qualification)

The workspace lacked Meson, Vala, GTK and the complete codec development
environment. The actual baseline and candidate JPEG XL reader C sources were
compiled with GCC using libjxl 0.11.1 headers and the installed libjxl 0.11
runtime. A temporary JPEG XL-only harness extracted the production allocation,
layout, color-tagging, argument parsing and response routines. Non-JXL
dispatch, input transport and ICC conversion were not linked to the full
production worker (the ICC callbacks return unsupported in this harness).
It is not a substitute for the full build or the mandatory GTK tests.

Four alternating matched rounds used the existing native meter, the 128-frame
320 × 240 lossless independent animation and exact analytical pixel and
metadata validation. Median elapsed time, including the harness's process
startup and pipe I/O:

| Request | Baseline full (ms) | Candidate (ms) |
| --- | ---: | ---: |
| Initial index 0 (full) | 832.3 | 837.8 |
| Index 64 | 792.2 | 13.5 |
| Index 127 | 803.9 | 14.3 |
| Backward to index 0 | 802.6 | 13.5 |

The candidate repeat-selection medians improve by roughly 56–59 times in
this subset. Initial decode is unchanged in intent and comparable locally.
Repeat-selection median CPU time fell from 792–804 ms to 13–14 ms; median
child RSS fell from 7,738–8,068 KiB to 5,376–5,504 KiB. This is not a GTK
playback, HDR scanout, full-codec, sandbox or target resource claim.

The native subset passed tiny, dependent, 16-bit PQ/alpha, long and frozen
JPEG XL comparisons, ordinary malformed-tail rejection and private argument
bounds. The documentation checker passed all 1,335 declarations, the
documentation regression passed 8 tests, the qualification-tool regression
passed 23 tests, and the sequence profiler regression passed 12 tests.
The unrelated HDR memory-profile regression ran 12 tests with 11 passing
and one blocked by the unavailable tifffile module. Full target compilation,
mandatory suite, installation, package and matched production playback
qualification remain outstanding.

## Closure evidence

The closure changes only existing tests, test-only fixture generation and
documentation; all 42 production files under `src/` remain byte-identical to
the preceding Priority 1 archive. The test generator uses the existing
Little CMS dependency, not an additional runtime library.

The nine generated JPEG XL modes passed complete header and pixel comparison
between ordinary and optimized requests, including lossy dependent frames,
internal reference frames, custom ICC and 16-bit alpha. The local harness
linked the actual production `jxl-reader.c` and `color-profile.c` to libjxl
0.11 and Little CMS 2.16. Frozen pixel references also passed. The command-
sensitive worker compiled with warnings treated as errors and its exact
routing helper accepted nine correct commands and rejected nine incorrect
commands. This is a direct helper test, not execution through GTK or the
mandatory sandbox.

Four alternating rounds of the existing native meter compared both subsets
with the actual ICC conversion linked. The raw report is
[sequence-optimization-priority1-subset.json](sequence-optimization-priority1-subset.json).
It identifies the subset binaries and exact long fixture and includes elapsed
time, CPU time and child RSS. All measured worker responses matched the
analytical pixel and metadata oracle.

| Request | Baseline subset (ms) | Candidate subset (ms) |
| --- | ---: | ---: |
| Initial index 0 (ordinary) | 859.0 | 827.5 |
| Index 64 | 847.9 | 15.1 |
| Index 127 | 865.3 | 15.1 |
| Backward to index 0 | 863.8 | 14.0 |

These measurements confirm the existing optimization; the closure does not
introduce another production performance change. Repeat-selection median CPU
time was 845.9–863.5 ms before and 13.8–14.9 ms after; median child RSS was
7,722–8,064 KiB before and 5,376–5,504 KiB after. Do not interpret these as
mapped-view frame cadence or production-worker qualification.

All 1,338 source declarations passed documentation checks, as did 8
documentation, 23 qualification-tool and 12 sequence-profiler regressions.
The unrelated HDR-memory profiler passed 11 of 12 tests; its fixture test
remains blocked by unavailable tifffile. Meson, Vala and GTK development
dependencies are unavailable here, and the bubblewrap namespace probe failed
with an operation-not-permitted error. The complete target build, all 29
mandatory tests (including the mapped command-routing test), strict and
installed qualification, Debian packaging and actual Wayland/Xvfb playback
measurements must still be executed on the existing supported target
environment. Do not relax sandboxing or mark skipped tests as passed.

## Native qualification

The supplied closure was built on Debian 13.5 under WSL2 using GCC/G++ 14.2.0,
Vala 0.56.18, Meson 1.7.0, Ninja 1.12.1, GTK 4.18.6, GLib 2.84.4,
libjxl 0.11.2 and Little CMS 2.16. The installed codec SDKs retained the
documented pins and patches, including libheif 1.23.6 and libultrahdr 2.0.2.
Both revisions used separate native Linux worktrees or source directories
and Meson `release` builds. The exact baseline is
`6c53d10018cbd18283af60c77f1b11a0a8511fb9`.

| Gate | Observed result |
| --- | --- |
| Documentation | 1,338/1,338 declarations |
| Source regressions | 56 core Python and 12 HDR profiler tests passed |
| Fixtures | 100 frozen base cases, 119 strict cases, 37 format families, 1,856 generated fixture comparisons |
| Compilation | Release candidate and baseline built, including candidate fixture generators and sequence meter |
| Mandatory native suite | 29/29, zero failures, skips, unexpected passes or timeouts |
| JPEG XL equivalence and routing | All nine generated modes and frozen comparisons passed, with the mapped command-sensitive regression in the real sandbox |
| Foundation | Installed C, Vala and PyGObject consumers, GIR, typelib, exact exports, dependencies and SONAME passed |
| Strict release | 119 cases, 138 independent comparisons, 138 installed presentations, twelve pinned RAW files and maximum SDR/HDR and concurrent HDR checks passed |
| Debian | Three binary packages built with all 29 tests passing, installed, and passed the installed-api script and installed-only strict gate |

The bare system Python failed the standalone strict comparison at `png-sdr16`.
The existing qualification virtual environment reproduced all required exact
comparisons with the same frozen corpus and acceptance tolerances. Git LFS
integrity checking passed. The release build retained baseline Vala-generated
diagnostics, including renumbered temporaries, with no new warning category.
The mapped tests used Bubblewrap namespace isolation. Production source
required no further corrections during qualification.

### Matched production measurements

The two builds ran four alternating rounds of all nine workloads on each
display using GSK OpenGL (`GSK_RENDERER=opengl`) with Mesa 25.0.7. Each pair
used the same generated input bytes, worker meter and numerical oracle.
The first direct worker request used ordinary decoding on both revisions.
The candidate's remaining JPEG XL requests used the accepted count and
validated immutable bytes. The mapped consumer exercised the actual
ImageView load, indexed selection and automatic playback path.

| Actual Wayland JPEG XL metric | Baseline | Candidate |
| --- | ---: | ---: |
| First worker decode (ms) | 721.0 | 720.6 |
| Middle worker selection (ms) | 711.7 | 21.2 |
| Last worker selection (ms) | 707.3 | 20.7 |
| Backward worker selection (ms) | 710.3 | 20.7 |
| GTK ready, first / middle / last / backward (ms) | 727.9 / 714.9 / 719.6 / 720.3 | 724.4 / 29.2 / 30.5 / 29.0 |
| Worker CPU, first / middle / last / backward (ms) | 718.2 / 709.1 / 705.0 / 709.3 | 718.8 / 20.4 / 19.5 / 19.4 |
| Maximum of position-specific worker RSS medians (KiB) | 25,544 | 24,790 |
| GTK consumer peak RSS median (KiB) | 209,686 | 208,912 |
| Median automatic publication interval (ms) | 724.5 | 40.8 |
| Mapped paint observations | 128/128 | 128/128 |

Automatic timing includes the intended 40 ms frame hold. The Wayland
worker improved about 33.5–34.4× on repeat selection, and mapped playback
approached the intended interval. Initial validation and color handling
continued to pass the numerical oracles.

| Xvfb JPEG XL metric | Baseline | Candidate |
| --- | ---: | ---: |
| First worker decode (ms) | 709.2 | 707.9 |
| Middle / last / backward worker selection (ms) | 708.9 / 711.2 / 704.5 | 20.9 / 20.9 / 20.8 |
| GTK ready, first / middle / last / backward (ms) | 722.3 / 713.9 / 714.6 / 716.8 | 718.9 / 28.1 / 28.0 / 27.1 |
| Worker CPU, first / middle / last / backward (ms) | 707.3 / 707.5 / 709.3 / 703.2 | 706.7 / 20.0 / 19.6 / 19.5 |
| Maximum of position-specific worker RSS medians (KiB) | 25,532 | 24,838 |
| GTK consumer peak RSS median (KiB) | 151,932 | 152,050 |
| Median automatic publication interval (ms) | 724.2 | 40.8 |
| Mapped paint observations | 128/128 | 128/128 |

Xvfb reproduced the repeat-selection improvement at approximately 33.9–34.0×.
All eight other workloads passed on both displays with comparable timing and
memory. The largest increase in their median manual GTK ready time was
3.4 ms for the final page of the 1,024-page TIFF on Xvfb. The JPEG XL command
is selected only for accepted JPEG XL animations. No material regression was
observed in the unrelated workloads.

Both raw JSON reports, all nine workload summaries, and native, foundation,
strict, and installed package evidence are retained under `build-priority1/`.
The historical subset report is separate. The installed API autopkgtest
script was run directly in the Debian WSL2 environment. Physical HDR scanout
remains unverified. The compositor does not advertise the required Wayland
color-management capability.
